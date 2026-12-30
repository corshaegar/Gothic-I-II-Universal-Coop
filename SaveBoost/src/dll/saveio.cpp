// SaveBoost - in-memory save files, background writer and atomic savegame directory replacement.
//
// While a session is active, every zFILE that the engine Create()s inside the target slot directory is
// switched to an in-memory implementation by giving the object its own virtual function table. All
// Write/Seek/Pos calls then become memcpy operations instead of hundreds of thousands of CRT calls.
// When the engine closes the file, the data is written in one piece into "<slot>.sbtmp"; at the end of
// the save this directory replaces the slot directory (old save kept until the new one is complete).
#include "saveio.h"
#include "engine.h"
#include "hook.h"
#include "util.h"
#include <stdio.h>
#include <deque>
#include <functional>
#include <algorithm>

Redirect g_redir;
IoStats g_io;

// ====================================================================== ChunkBuf
bool g_outOfMemory = false;

void ChunkBuf::Write(uint32_t pos, const void* data, uint32_t n) {
    const uint8_t* d = (const uint8_t*)data;
    while (n) {
        uint32_t ci = pos >> kShift, off = pos & (kChunk - 1);
        while (chunks_.size() <= ci) {
            uint8_t* c = (uint8_t*)VirtualAlloc(nullptr, kChunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!c) {
                g_outOfMemory = true;
                failed_ = true;
                return;
            }
            chunks_.push_back(c);
        }
        uint32_t k = std::min(n, kChunk - off);
        memcpy(chunks_[ci] + off, d, k);
        pos += k;
        d += k;
        n -= k;
        if (pos > size_) size_ = pos;
    }
}

void ChunkBuf::Clear() {
    for (uint8_t* c : chunks_) VirtualFree(c, 0, MEM_RELEASE);
    chunks_.clear();
    size_ = 0;
    failed_ = false;
}

void ChunkBuf::MoveFrom(ChunkBuf& o) {
    Clear();
    chunks_.swap(o.chunks_);
    size_ = o.size_;
    failed_ = o.failed_;
    o.size_ = 0;
    o.failed_ = false;
}

std::vector<std::pair<const void*, size_t>> ChunkBuf::Parts() const {
    std::vector<std::pair<const void*, size_t>> r;
    for (size_t i = 0; i < chunks_.size(); i++) {
        uint64_t start = (uint64_t)i << kShift;
        if (start >= size_) break;
        r.push_back({ chunks_[i], (size_t)std::min<uint64_t>(kChunk, size_ - start) });
    }
    return r;
}

// ====================================================================== background writer
struct Job {
    virtual ~Job() {}
    virtual void Run() = 0;
};
struct FnJob : Job {
    std::function<void()> fn;
    void Run() override { fn(); }
};

static CRITICAL_SECTION g_wcs;
static std::deque<std::unique_ptr<Job>> g_jobs;
static HANDLE g_wEvent = nullptr, g_wIdle = nullptr, g_wThread = nullptr;
static long g_pending = 0;
static bool g_writerAvailable = false;

static DWORD WINAPI WriterMain(void*) {
    for (;;) {
        WaitForSingleObject(g_wEvent, INFINITE);
        for (;;) {
            std::unique_ptr<Job> j;
            EnterCriticalSection(&g_wcs);
            if (!g_jobs.empty()) {
                j = std::move(g_jobs.front());
                g_jobs.pop_front();
            }
            LeaveCriticalSection(&g_wcs);
            if (!j) break;
            j->Run();
            j.reset();
            EnterCriticalSection(&g_wcs);
            if (--g_pending == 0) SetEvent(g_wIdle);
            LeaveCriticalSection(&g_wcs);
        }
    }
}

static void PostJob(std::unique_ptr<Job> j) {
    if (!g_writerAvailable) { // no writer thread (clone process): run now
        j->Run();
        return;
    }
    EnterCriticalSection(&g_wcs);
    if (++g_pending == 1) ResetEvent(g_wIdle);
    g_jobs.push_back(std::move(j));
    LeaveCriticalSection(&g_wcs);
    SetEvent(g_wEvent);
}

static void RunOrPost(bool async, std::function<void()> fn) {
    if (!async) {
        fn();
        return;
    }
    auto j = std::make_unique<FnJob>();
    j->fn = std::move(fn);
    PostJob(std::move(j));
}

bool WriterIdle() { return !g_writerAvailable || g_pending == 0; }

bool WriterWaitIdle(DWORD timeoutMs) {
    if (!g_writerAvailable) return true;
    return WaitForSingleObject(g_wIdle, timeoutMs) == WAIT_OBJECT_0;
}

void SaveIoChildReset() {
    // The clone has no writer thread; everything runs synchronously there.
    g_writerAvailable = false;
}

// ====================================================================== session file operations
static void EnsureParentDir(const std::string& path) {
    size_t p = path.find_last_of('\\');
    if (p == std::string::npos) return;
    std::string dir = path.substr(0, p);
    if (DirExists(dir)) return;
    EnsureParentDir(dir);
    CreateDirectoryA(dir.c_str(), nullptr);
}

static bool MoveRetry(const std::string& from, const std::string& to) {
    for (int i = 0; i < 40; i++) {
        if (MoveFileExA(from.c_str(), to.c_str(), 0)) return true;
        DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) {
            Log("move %s -> %s failed (error %lu)", from.c_str(), to.c_str(), e);
            return false;
        }
        Sleep(50);
    }
    Log("move %s -> %s failed (still in use)", from.c_str(), to.c_str());
    return false;
}

// Non-atomic fallback: copy all files of 'tmp' over the slot directory. Idempotent, so an interrupted
// run can simply be repeated by the recovery.
static bool CopyReplace(const std::string& tmp, const std::string& slot) {
    bool ok = true;
    if (!DirExists(slot)) ok &= CreateDirectoryA(slot.c_str(), nullptr) != 0;
    std::vector<std::string> keep = ListFiles(tmp);
    for (const std::string& f : ListFiles(slot)) {
        bool inNew = false;
        for (auto& k : keep) if (!_stricmp(k.c_str(), f.c_str())) inNew = true;
        if (!inNew) {
            std::string p = slot + "\\" + f;
            SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(p.c_str());
        }
    }
    for (auto& f : keep) {
        std::string s = tmp + "\\" + f, d = slot + "\\" + f;
        SetFileAttributesA(d.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (!CopyFileA(s.c_str(), d.c_str(), FALSE)) {
            Log("copy %s failed (error %lu)", d.c_str(), GetLastError());
            ok = false;
        }
    }
    if (ok) DeleteTree(tmp);
    return ok;
}

static void TouchFile(const std::string& p) {
    HANDLE h = CreateFileA(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

static void RecoverSlot(const std::string& slot) {
    std::string tmp = slot + ".sbtmp", old = slot + ".sbold", ok = slot + ".sbok";
    bool hasTmp = DirExists(tmp), hasOld = DirExists(old), hasOk = FileExistsA(ok);
    if (!hasTmp && !hasOld && !hasOk) return;
    Log("recovery %s: tmp=%d old=%d complete=%d slot=%d", slot.c_str(), hasTmp, hasOld, hasOk, DirExists(slot));
    if (hasTmp && hasOk) {
        // the new savegame is complete: finish replacing the slot directory
        if (DirExists(slot)) {
            if (hasOld) DeleteTree(slot);
            else if (MoveRetry(slot, old)) hasOld = true;
        }
        if (DirExists(slot) ? !CopyReplace(tmp, slot) : !MoveRetry(tmp, slot)) {
            Log("recovery %s: could not complete, will retry later", slot.c_str());
            return;
        }
        if (hasOld) DeleteTree(old);
        DeleteFileA(ok.c_str());
        return;
    }
    if (hasTmp) DeleteTree(tmp); // incomplete: the previous savegame stays
    DeleteFileA(ok.c_str());
    if (hasOld) {
        if (DirExists(slot)) DeleteTree(old);
        else MoveRetry(old, slot);
    }
}

void RecoverSaves(const std::string& savesDir) {
    std::vector<std::string> bases;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((savesDir + "\\*.sb*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string n = fd.cFileName;
        for (const char* suf : { ".sbtmp", ".sbold", ".sbok" }) {
            size_t ls = strlen(suf);
            if (n.size() > ls && !_stricmp(n.c_str() + n.size() - ls, suf)) {
                std::string b = n.substr(0, n.size() - ls);
                if (std::find(bases.begin(), bases.end(), b) == bases.end()) bases.push_back(b);
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    for (auto& b : bases) RecoverSlot(savesDir + "\\" + b);
}

void RecoverSlotDir(const std::string& slotDir) { RecoverSlot(slotDir); }

std::string SavesDirAbs() {
    // zCOption::ChangeDir only changes the engine's virtual directory (the process directory stays the
    // game root); zFILE::s_physPathString then holds the physical path of the savegame directory.
    // The directory does not change while the game runs, so it is determined only once.
    static std::string cached;
    if (!cached.empty()) return cached;
    eng::OptChangeDir(2);
    std::string p = eng::ZStd((const eng::zSTRING*)eng::V_zFILE_physPath);
    if (p.empty()) return p;
    cached = StripSlash(FullPathA(p));
    Log("savegame directory: %s", cached.c_str());
    return cached;
}

SessionPtr NewSession(int slot, int mode) {
    auto s = std::make_shared<Session>();
    s->slot = slot;
    s->mode = mode;
    s->savesDir = SavesDirAbs();
    s->slotDir = s->savesDir + "\\" + StripSlash(eng::SlotDirName(slot));
    s->currentDir = s->savesDir + "\\" + StripSlash(eng::SlotDirName(eng::SlotCurrent()));
    s->slotDirNorm = NormPath(s->slotDir);
    s->tmpDir = s->slotDir + ".sbtmp";
    s->oldDir = s->slotDir + ".sbold";
    s->okFile = s->slotDir + ".sbok";
    s->tStart = NowTicks();
    if (s->slotDir.find('~') != std::string::npos) Log("note: short path name in %s", s->slotDir.c_str());
    return s;
}

void SessionPrepare(const SessionPtr& s, bool async) {
    RunOrPost(async, [s]() {
        RecoverSlot(s->slotDir); // leftovers of an earlier interrupted save of this slot
        if (DirExists(s->tmpDir)) DeleteTree(s->tmpDir);
        if (!CreateDirectoryA(s->tmpDir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
            Log("cannot create %s (error %lu)", s->tmpDir.c_str(), GetLastError());
            s->failed = 1;
        }
    });
}

void SessionSnapshotSlot(const SessionPtr& s) {
    s->slotBefore = ListFileStamps(s->slotDir);
    s->haveSnapshot = true;
}

// The game's own CopyFromCurrent creates the slot directory. While the game goes on saving, scripts write files of their
// own right into it (LeGo's SCRPTSAVE.SAV in Archolos, Legend of Ahssun and others) - in a slot that was never used
// before they would find no directory and show an error. CarryOver takes such files into the new savegame.
void SessionCreateSlotDir(const SessionPtr& s) {
    if (DirExists(s->slotDir)) return;
    WriterWaitIdle(5000); // SessionPrepare may be repairing this slot
    if (DirExists(s->slotDir)) return;
    if (CreateDirectoryA(s->slotDir.c_str(), nullptr))
        s->madeSlotDir = true;
    else
        Log("cannot create %s (error %lu)", s->slotDir.c_str(), GetLastError());
}

void SessionCopyCurrent(const SessionPtr& s, bool async) {
    s->copiedCurrent = true;
    s->copyTime = FileTimeNow();
    RunOrPost(async, [s]() {
        int64_t t = NowTicks();
        uint64_t bytes = 0;
        int files = 0;
        CreateDirectoryA(s->currentDir.c_str(), nullptr); // like Dir_Copy, which creates the source directory
        if (!CopyDirFiles(s->currentDir, s->tmpDir, &bytes, &files)) s->failed = 1;
        s->copyMs += MsSince(t);
        Log("  copy current: %d files, %.2f MB, %.1f ms", files, bytes / 1048576.0, MsSince(t));
    });
}

static void DoWrite(const SessionPtr& s, const std::string& rel, const ChunkBuf& buf) {
    int64_t t = NowTicks();
    std::string path = s->tmpDir + "\\" + rel;
    if (rel.find('\\') != std::string::npos) EnsureParentDir(path);
    if (!WriteWholeFile(path, buf.Parts())) s->failed = 1;
    s->files++;
    s->bytes += buf.Size();
    s->writeMs += MsSince(t);
}

// Disp::InPlace: the file goes to the path the engine gave it when the engine closes it - the moment the game's own
// file would be complete. No directory is created (the game's own file could not be created either).
static void DoWriteInPlace(const SessionPtr& s, const std::string& full, const ChunkBuf& buf) {
    if (buf.Failed()) {
        Log("WARNING: %s could not be built in memory (no memory left) - not written", full.c_str());
        s->failed = 1;
        return;
    }
    int64_t t = NowTicks();
    if (!WriteWholeFile(full, buf.Parts())) s->failed = 1;
    s->files++;
    s->bytes += buf.Size();
    s->writeMs += MsSince(t);
}

uint32_t CompareBufWithFile(const ChunkBuf& buf, const std::string& path, uint32_t* firstDiff, int64_t* fileSize) {
    *firstDiff = 0xFFFFFFFFu;
    *fileSize = -1;
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0xFFFFFFFFu;
    LARGE_INTEGER size = {};
    GetFileSizeEx(h, &size);
    *fileSize = size.QuadPart;
    std::vector<uint8_t> block(1u << 20); // ChunkBuf parts are at most 1 MB
    uint32_t diff = 0, pos = 0;
    for (auto& p : buf.Parts()) {
        const uint8_t* mem = (const uint8_t*)p.first;
        const DWORD want = (DWORD)p.second;
        DWORD got = 0;
        if (!ReadFile(h, block.data(), want, &got, nullptr)) got = 0;
        for (DWORD i = 0; i < got; i++)
            if (mem[i] != block[i]) {
                if (*firstDiff == 0xFFFFFFFFu) *firstDiff = pos + i;
                diff++;
            }
        if (got < want) { // the file is shorter
            if (*firstDiff == 0xFFFFFFFFu) *firstDiff = pos + got;
            diff += want - got;
        }
        pos += want;
    }
    CloseHandle(h);
    if (*fileSize > (int64_t)pos) { // the file is longer
        if (*firstDiff == 0xFFFFFFFFu) *firstDiff = pos;
        diff += (uint32_t)(*fileSize - pos);
    }
    return diff;
}

struct WriteJob : Job {
    SessionPtr s;
    std::string rel;
    ChunkBuf buf;
    void Run() override { DoWrite(s, rel, buf); }
};

void SessionWriteCaptured(const SessionPtr& s) {
    for (auto& c : s->captured) DoWrite(s, c->rel, c->data);
    s->captured.clear();
}

void SessionAbort(const SessionPtr& s) {
    if (DirExists(s->tmpDir)) DeleteTree(s->tmpDir);
    DeleteFileA(s->okFile.c_str());
    if (s->madeSlotDir) RemoveDirectoryA(s->slotDir.c_str()); // only if nothing is in it
}

static std::string LowerName(std::string n) {
    for (char& c : n) c = (char)tolower((unsigned char)c);
    return n;
}

// Before the new savegame replaces the slot directory: what of the slot directory belongs into it?
//  - Without the copy of "current" (keepOld, or the engine did not copy): every file that was not rewritten,
//    as vanilla keeps them.
//  - Otherwise files that were written directly into the slot directory while saving (other mods with their own
//    file functions, not redirected): new or changed since the save started. If the new savegame has a file of
//    the same name, the one written last wins - as with vanilla, where everything lands in the same directory.
// Old files nobody wrote are left out: they belong to the earlier savegame (for example the state of a world the
// current game never visited).
static void CarryOver(const SessionPtr& s) {
    if (!DirExists(s->slotDir)) return;
    bool keepAll = s->keepOld || !s->copiedCurrent;
    if (!keepAll && !s->haveSnapshot) return;
    for (const FileStamp& f : ListFileStamps(s->slotDir)) {
        std::string lname = LowerName(f.name);
        std::string src = s->slotDir + "\\" + f.name, dst = s->tmpDir + "\\" + f.name;
        bool changed = true;
        for (const FileStamp& b : s->slotBefore)
            if (LowerName(b.name) == lname) {
                changed = b.size != f.size || b.mtime != f.mtime;
                break;
            }
        if (!s->haveSnapshot) changed = false;
        if (!FileExistsA(dst)) {
            if (keepAll || changed) {
                if (!CopyFileA(src.c_str(), dst.c_str(), TRUE)) {
                    Log("WARNING save slot %d: could not keep %s (error %lu)", s->slot, f.name.c_str(), GetLastError());
                    s->failed = 1;
                } else if (changed) {
                    Log("  %s: written directly into the slot directory while saving - kept", f.name.c_str());
                }
            }
            continue;
        }
        if (!changed) continue;
        // in both: written directly into the slot directory, and part of the new savegame
        uint64_t newTime = s->copyTime; // the new savegame's copy is from "current" ...
        bool engineFile = false;
        for (auto& w : s->written)
            if (w.first == lname) { // ... or the engine wrote it (redirected)
                newTime = w.second;
                engineFile = true;
            }
        bool directIsNewer = engineFile ? f.mtime > newTime : f.mtime >= newTime;
        if (directIsNewer) {
            if (CopyFileA(src.c_str(), dst.c_str(), FALSE))
                Log("  %s: written directly into the slot directory after the %s - that version is kept",
                    f.name.c_str(), engineFile ? "engine wrote it" : "copy of current");
            else
                Log("WARNING save slot %d: could not take %s (error %lu)", s->slot, f.name.c_str(), GetLastError());
        } else {
            Log("  note: %s was also written directly into the slot directory, earlier - the newer copy is kept",
                f.name.c_str());
        }
    }
}

static bool DoCommit(const SessionPtr& s) {
    if (s->failed || g_outOfMemory) {
        Log("save slot %d: errors occurred, keeping the previous savegame", s->slot);
        SessionAbort(s);
        return false;
    }
    if (s->redirected == 0) {
        if (!s->copiedCurrent) {
            // the engine did not save at all (another module skipped the save): the slot stays as it is
            Log("save slot %d: nothing was written - the savegame stays unchanged", s->slot);
            s->nothingSaved = true;
            SessionAbort(s);
            return true;
        }
        // Safety net: the engine wrote its files somewhere else (directly into the slot directory).
        // Add what we prepared (copies of "current") without replacing anything, like vanilla would.
        Log("WARNING save slot %d: no engine file was redirected - merging into %s", s->slot, s->slotDir.c_str());
        CreateDirectoryA(s->slotDir.c_str(), nullptr);
        for (auto& f : ListFiles(s->tmpDir))
            CopyFileA((s->tmpDir + "\\" + f).c_str(), (s->slotDir + "\\" + f).c_str(), TRUE);
        DeleteTree(s->tmpDir);
        return true;
    }
    CarryOver(s);
    TouchFile(s->okFile); // from here on the new savegame counts as complete
    bool hadOld = DirExists(s->slotDir);
    bool ok;
    if (hadOld && !MoveRetry(s->slotDir, s->oldDir)) {
        ok = CopyReplace(s->tmpDir, s->slotDir);
        hadOld = false;
    } else if (!MoveRetry(s->tmpDir, s->slotDir)) {
        if (hadOld) MoveRetry(s->oldDir, s->slotDir);
        hadOld = false;
        ok = CopyReplace(s->tmpDir, s->slotDir);
    } else {
        ok = true;
    }
    if (!ok) {
        Log("save slot %d: could not replace the slot directory - will be completed by the recovery", s->slot);
        return false;
    }
    DeleteFileA(s->okFile.c_str());
    if (hadOld) DeleteTree(s->oldDir);
    return true;
}

bool SessionCommit(const SessionPtr& s, bool async, CommitCallback onDone) {
    bool result = true;
    RunOrPost(async, [s, onDone, &result, async]() {
        bool ok = DoCommit(s);
        if (!async) result = ok;
        if (onDone) onDone(s, ok);
    });
    return result;
}

// ====================================================================== in-memory zFILE
struct MemFile {
    void* obj = nullptr;
    SessionPtr session;
    Disp disp = Disp::Async;
    std::string full, rel;
    ChunkBuf buf;
    uint32_t pos = 0;
};

static std::vector<MemFile*> g_mem;
static void* g_origVtbl[eng::ZFILE_VTBL_ENTRIES]; // unmodified zFILE_VDFS functions
static void* g_memVtbl[eng::ZFILE_VTBL_ENTRIES];  // table given to in-memory files

static MemFile* FindMem(void* obj) {
    for (MemFile* m : g_mem)
        if (m->obj == obj) return m;
    return nullptr;
}

static void DetachMem(MemFile* m) {
    *(void**)m->obj = (void*)eng::A_zFILE_VDFS_vtbl;
    g_mem.erase(std::find(g_mem.begin(), g_mem.end(), m));
}

static void FinishMem(MemFile* m) {
    DetachMem(m);
    SessionPtr s = m->session;
    s->written.emplace_back(LowerName(m->rel), FileTimeNow());
    switch (m->disp) {
    case Disp::Async: {
        auto j = std::make_unique<WriteJob>();
        j->s = s;
        j->rel = m->rel;
        j->buf.MoveFrom(m->buf);
        PostJob(std::move(j));
        break;
    }
    case Disp::Sync:
        DoWrite(s, m->rel, m->buf);
        break;
    case Disp::Capture: {
        auto c = std::make_unique<CapturedFile>();
        c->rel = m->rel;
        c->data.MoveFrom(m->buf);
        s->captured.push_back(std::move(c));
        break;
    }
    case Disp::Discard:
        break;
    case Disp::InPlace:
        DoWriteInPlace(s, m->full, m->buf);
        break;
    case Disp::Check: // the game's own file is still open: it cannot be compared
        s->chkLost++;
        break;
    }
    delete m;
}

void SessionFinishOpenFiles(const SessionPtr& s) {
    std::vector<MemFile*> open;
    for (MemFile* m : g_mem)
        if (m->session == s) open.push_back(m);
    for (MemFile* m : open) {
        Log("note: %s was not closed by the engine - completing it", m->rel.c_str());
        FinishMem(m);
    }
}

// What the in-memory file does for a write, a text write and a seek (also used by the check below).
static long MemWriteBuf(MemFile* m, const void* data, long n) {
    if (n <= 0 || !data) return 0;
    m->buf.Write(m->pos, data, (uint32_t)n);
    m->pos += (uint32_t)n;
    return n;
}
static int MemWriteStr(MemFile* m, const char* text) {
    if (!text) return 0;
    uint32_t n = (uint32_t)strlen(text);
    if (n) {
        m->buf.Write(m->pos, text, n);
        m->pos += n;
    }
    return 0;
}
static int MemSeek(MemFile* m, long pos) {
    m->pos = pos < 0 ? 0 : (uint32_t)pos;
    return 0;
}

// --- engine-facing functions of in-memory files (thiscall emulated with fastcall + unused edx)
static void* __fastcall mem_Dtor(void* self, void*, unsigned flags) {
    if (MemFile* m = FindMem(self)) FinishMem(m);
    return ((void*(__thiscall*)(void*, unsigned))g_origVtbl[0])(self, flags);
}
static bool __fastcall mem_IsOpened(void* self, void*) { return FindMem(self) != nullptr; }
static int __fastcall mem_Create(void* self, void*) {
    if (MemFile* m = FindMem(self)) {
        m->buf.Clear();
        m->pos = 0;
    }
    return 0;
}
static int __fastcall mem_Close(void* self, void*) {
    if (MemFile* m = FindMem(self)) FinishMem(m);
    return 0;
}
static long __fastcall mem_Size(void* self, void*) {
    MemFile* m = FindMem(self);
    return m ? (long)m->buf.Size() : 0;
}
static long __fastcall mem_Pos(void* self, void*) {
    MemFile* m = FindMem(self);
    return m ? (long)m->pos : 0;
}
static int __fastcall mem_Seek(void* self, void*, long pos) {
    if (MemFile* m = FindMem(self)) MemSeek(m, pos);
    return 0;
}
static bool __fastcall mem_Eof(void*, void*) { return false; }
static long __fastcall mem_WriteBuf(void* self, void*, const void* data, long n) {
    MemFile* m = FindMem(self);
    return m ? MemWriteBuf(m, data, n) : 0;
}
static int __fastcall mem_WriteStr(void* self, void*, const char* text) {
    MemFile* m = FindMem(self);
    return m ? MemWriteStr(m, text) : 0;
}
static long __fastcall mem_Flush(void*, void*) { return 0; }

// Any other zFILE function on an in-memory file: write the data to a real file first, then run the
// original function. Keeps the engine working even if it uses the file in an unexpected way.
static void __cdecl MemDemote(void* obj, int index) {
    MemFile* m = FindMem(obj);
    if (!m) return;
    SessionPtr s = m->session;
    Log("WARNING: zFILE function +0x%X used on in-memory file %s - switching it to a real file", index * 4, m->rel.c_str());
    std::string target;
    if (m->buf.Failed()) s->failed = 1; // what was written so far is incomplete
    if (m->disp == Disp::Async || m->disp == Disp::Sync) {
        if (m->disp == Disp::Async) WriterWaitIdle(120000);
        target = s->tmpDir + "\\" + m->rel;
        EnsureParentDir(target);
    } else if (m->disp == Disp::InPlace) {
        target = m->full; // the game's own file, as if it had been written there from the start
    } else {
        char tmp[MAX_PATH];
        GetTempPathA(MAX_PATH, tmp);
        static int counter = 0;
        char name[64];
        sprintf_s(name, "SaveBoost_%lu_%d.tmp", GetCurrentProcessId(), ++counter);
        target = std::string(tmp) + name;
        s->failed = 1;
    }
    typedef void* (__cdecl* fopen_t)(const char*, const char*);
    typedef size_t (__cdecl* fwrite_t)(const void*, size_t, size_t, void*);
    typedef int (__cdecl* fseek_t)(void*, long, int);
    void* f = ((fopen_t)eng::A_crt_fopen)(target.c_str(), "w+b");
    if (!f) {
        Log("cannot open %s", target.c_str());
        s->failed = 1;
        f = ((fopen_t)eng::A_crt_fopen)("NUL", "w+b");
    }
    if (f) {
        for (auto& p : m->buf.Parts()) ((fwrite_t)eng::A_crt_fwrite)(p.first, 1, p.second, f);
        ((fseek_t)eng::A_crt_fseek)(f, (long)m->pos, SEEK_SET);
    }
    eng::SetField<void*>(obj, eng::F_handle, f);
    eng::SetField<uint8_t>(obj, eng::F_writeMode, 1);
    DetachMem(m);
    delete m;
}

// A table entry that calls fn(object, index) first and then the original function (nullptr: no memory for code).
static void* MakeThunk(int index, void (__cdecl* fn)(void*, int)) {
    uint8_t* p = AllocCode(32);
    if (!p) return nullptr;
    int i = 0;
    p[i++] = 0x51;                                  // push ecx          (keep 'this')
    p[i++] = 0x6A; p[i++] = (uint8_t)index;         // push index
    p[i++] = 0x51;                                  // push ecx
    p[i++] = 0xE8;                                  // call fn
    *(int32_t*)(p + i) = (int32_t)((uintptr_t)fn - (uintptr_t)(p + i + 4));
    i += 4;
    p[i++] = 0x83; p[i++] = 0xC4; p[i++] = 0x08;    // add esp, 8
    p[i++] = 0x59;                                  // pop ecx
    p[i++] = 0xFF; p[i++] = 0x25;                   // jmp [original function]
    *(uint32_t*)(p + i) = (uint32_t)(uintptr_t)&g_origVtbl[index];
    i += 4;
    FlushInstructionCache(GetCurrentProcess(), p, i);
    return p;
}
static void* MakeDemoteThunk(int index) {
    void* p = MakeThunk(index, &MemDemote);
    return p ? p : g_origVtbl[index];
}

// Table entries the in-memory file (and the check below) leaves original: names, paths, and functions that only call
// other virtual functions of the object.
static const int kKeepOriginal[] = { 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x28, 0x2C, 0x30, 0x34, 0x38,
                                     0x3C, 0x40, 0x44, 0x48, 0x4C, 0x9C, 0xA0, 0xBC, 0xE0 };

// ====================================================================== check: the game's own file next to memory
// Disp::Check (the check mode of a level change): the engine creates and writes its real file with the original
// functions, and every call the in-memory file above answers itself is done with its code (MemWriteBuf, MemWriteStr,
// MemSeek, ...) on a memory copy as well. The results are compared, and when the engine closes the file its content
// is compared with the memory copy. The engine gets only the original functions' results. While an original function
// runs, the object has the ordinary table (calls it makes on itself are not followed twice).
typedef long (__thiscall* tf_long_t)(void*);
typedef int  (__thiscall* tf_int_t)(void*);
typedef int  (__thiscall* tf_seek_t)(void*, long);
typedef long (__thiscall* tf_wbuf_t)(void*, const void*, long);
typedef int  (__thiscall* tf_wstr_t)(void*, const char*);
static void* g_teeVtbl[eng::ZFILE_VTBL_ENTRIES];
static bool g_teeReady = false;

static void TeeOp(MemFile* m, const char* what, long game, long mem) {
    Session& s = *m->session;
    s.chkOps++;
    if (game != mem && ++s.chkOpDiff <= 5)
        Log("  check %s: %s - the game's file %ld, in memory %ld (memory position %u)", m->rel.c_str(), what, game, mem,
            m->pos);
}
template <typename F> static auto TeeOrig(void* self, MemFile* m, F call) -> decltype(call()) {
    *(void**)self = (void*)eng::A_zFILE_VDFS_vtbl;
    auto r = call();
    if (m) *(void**)self = g_teeVtbl;
    return r;
}
static void TeeCompare(MemFile* m) { // the game's file is closed
    Session& s = *m->session;
    s.chkBytes += m->buf.Size();
    if (m->buf.Failed()) {
        s.chkByteDiff++;
        Log("  check %s: the memory copy is incomplete (no memory left)", m->rel.c_str());
        return;
    }
    uint32_t first = 0;
    int64_t size = 0;
    const uint32_t d = CompareBufWithFile(m->buf, m->full, &first, &size);
    if (d == 0xFFFFFFFFu) {
        s.chkByteDiff++;
        Log("  check %s: the game's file cannot be read (error %lu)", m->rel.c_str(), GetLastError());
    } else if (d) {
        s.chkByteDiff += d;
        Log("  check %s: in memory %u bytes, the game's file %lld bytes - %u bytes different, the first at offset %u",
            m->rel.c_str(), m->buf.Size(), size, d, first);
    }
}
static void __cdecl TeeDrop(void* obj, int index) { // any other function: not followed any further
    MemFile* m = FindMem(obj);
    if (!m) return;
    m->session->chkLost++;
    Log("  check %s: zFILE function +0x%X used - not compared from here on", m->rel.c_str(), index * 4);
    DetachMem(m);
    delete m;
}
static void* __fastcall tee_Dtor(void* self, void*, unsigned flags) {
    MemFile* m = FindMem(self);
    if (m) DetachMem(m); // the original destructor closes the game's file
    void* r = ((void*(__thiscall*)(void*, unsigned))g_origVtbl[0])(self, flags);
    if (m) {
        TeeCompare(m);
        delete m;
    }
    return r;
}
static int __fastcall tee_IsOpened(void* self, void*) {
    MemFile* m = FindMem(self);
    const int r = TeeOrig(self, m, [&] { return ((tf_int_t)g_origVtbl[0x7C / 4])(self); });
    if (m) TeeOp(m, "IsOpened", (uint8_t)r != 0, 1);
    return r;
}
static int __fastcall tee_Create(void* self, void*) { // created again
    MemFile* m = FindMem(self);
    const int r = TeeOrig(self, m, [&] { return ((tf_int_t)g_origVtbl[eng::VT_F_Create / 4])(self); });
    if (m) {
        m->buf.Clear();
        m->pos = 0;
        TeeOp(m, "Create", r, 0);
    }
    return r;
}
static int __fastcall tee_Close(void* self, void*) {
    MemFile* m = FindMem(self);
    if (m) DetachMem(m); // closed: an ordinary object again
    const int r = ((tf_int_t)g_origVtbl[eng::VT_F_Close / 4])(self);
    if (m) {
        TeeOp(m, "Close", r, 0);
        TeeCompare(m);
        delete m;
    }
    return r;
}
static long __fastcall tee_Size(void* self, void*) {
    MemFile* m = FindMem(self);
    const long r = TeeOrig(self, m, [&] { return ((tf_long_t)g_origVtbl[eng::VT_F_Size / 4])(self); });
    if (m) TeeOp(m, "Size", r, (long)m->buf.Size());
    return r;
}
static long __fastcall tee_Pos(void* self, void*) {
    MemFile* m = FindMem(self);
    const long r = TeeOrig(self, m, [&] { return ((tf_long_t)g_origVtbl[eng::VT_F_Pos / 4])(self); });
    if (m) TeeOp(m, "Pos", r, (long)m->pos);
    return r;
}
static int __fastcall tee_Seek(void* self, void*, long pos) {
    MemFile* m = FindMem(self);
    const int r = TeeOrig(self, m, [&] { return ((tf_seek_t)g_origVtbl[eng::VT_F_Seek / 4])(self, pos); });
    if (m) TeeOp(m, "Seek", r, MemSeek(m, pos));
    return r;
}
static int __fastcall tee_Eof(void* self, void*) {
    MemFile* m = FindMem(self);
    const int r = TeeOrig(self, m, [&] { return ((tf_int_t)g_origVtbl[0xB0 / 4])(self); });
    if (m) TeeOp(m, "Eof", (uint8_t)r != 0, 0);
    return r;
}
static long __fastcall tee_WriteBuf(void* self, void*, const void* data, long n) {
    MemFile* m = FindMem(self);
    const long r = TeeOrig(self, m, [&] { return ((tf_wbuf_t)g_origVtbl[eng::VT_F_WriteBuf / 4])(self, data, n); });
    if (m) TeeOp(m, "Write", r, MemWriteBuf(m, data, n));
    return r;
}
static int __fastcall tee_WriteStr(void* self, void*, const char* text) {
    MemFile* m = FindMem(self);
    const int r = TeeOrig(self, m, [&] { return ((tf_wstr_t)g_origVtbl[eng::VT_F_WriteStr / 4])(self, text); });
    if (m) TeeOp(m, "Write(text)", r, MemWriteStr(m, text));
    return r;
}
static long __fastcall tee_Flush(void* self, void*) {
    MemFile* m = FindMem(self);
    const long r = TeeOrig(self, m, [&] { return ((tf_long_t)g_origVtbl[0xE4 / 4])(self); });
    if (m) TeeOp(m, "Flush", r, 0);
    return r;
}
static bool TeeInit() {
    for (int i = 0; i < eng::ZFILE_VTBL_ENTRIES; i++) {
        g_teeVtbl[i] = MakeThunk(i, &TeeDrop);
        if (!g_teeVtbl[i]) return false;
    }
    for (int off : kKeepOriginal) g_teeVtbl[off / 4] = g_origVtbl[off / 4];
    g_teeVtbl[0x00 / 4] = (void*)&tee_Dtor;
    g_teeVtbl[0x7C / 4] = (void*)&tee_IsOpened;
    g_teeVtbl[0x84 / 4] = (void*)&tee_Create;
    g_teeVtbl[0x98 / 4] = (void*)&tee_Close;
    g_teeVtbl[0xA4 / 4] = (void*)&tee_Size;
    g_teeVtbl[0xA8 / 4] = (void*)&tee_Pos;
    g_teeVtbl[0xAC / 4] = (void*)&tee_Seek;
    g_teeVtbl[0xB0 / 4] = (void*)&tee_Eof;
    g_teeVtbl[0xB8 / 4] = (void*)&tee_WriteBuf;
    g_teeVtbl[0xC0 / 4] = (void*)&tee_WriteStr;
    g_teeVtbl[0xE4 / 4] = (void*)&tee_Flush;
    return true;
}

// --- hooks in the shared zFILE_VDFS table
static int (__thiscall* o_Create)(void*);
static bool (__thiscall* o_DirCreate)(void*);
static long (__thiscall* o_WriteBuf)(void*, const void*, long);
static int (__thiscall* o_WriteStr)(void*, const char*);
static int (__thiscall* o_Seek)(void*, long);
static long (__thiscall* o_Pos)(void*);

// Disp::Check: the game's own file is created as usual and followed in memory (see the check above).
static int TeeCreate(void* self, const SessionPtr& s, const std::string& full) {
    const int r = o_Create(self);
    if (r != 0) return r; // not created: nothing to follow
    if (!g_teeReady) {
        s->chkLost++;
        return r;
    }
    MemFile* m = new MemFile;
    m->obj = self;
    m->session = s;
    m->disp = Disp::Check;
    m->full = full;
    m->rel = full.substr(s->slotDir.size() + 1);
    *(void**)self = g_teeVtbl;
    g_mem.push_back(m);
    s->redirected++;
    s->chkFiles++;
    return r;
}

static int __fastcall h_Create(void* self, void*) {
    if (g_redir.session && GetCurrentThreadId() == g_redir.tid) {
        const SessionPtr& s = g_redir.session;
        std::string full = FullPathA(eng::FileFullPath(self));
        std::string norm = NormPath(full);
        if (IsUnder(norm, s->slotDirNorm)) {
            if (g_redir.disp == Disp::Check) return TeeCreate(self, s, full);
            MemFile* m = new MemFile;
            m->obj = self;
            m->session = s;
            m->disp = g_redir.disp;
            m->full = full;
            m->rel = full.substr(s->slotDir.size() + 1);
            eng::SetField<uint8_t>(self, eng::F_writeMode, 1);
            *(void**)self = g_memVtbl;
            g_mem.push_back(m);
            s->redirected++;
            return 0;
        }
        Log("note: file created during save outside the slot directory: %s", full.c_str());
    }
    if (g_io.active) g_io.creates++;
    return o_Create(self);
}

static bool __fastcall h_DirCreate(void* self, void*) {
    if (g_redir.session && g_redir.disp == Disp::Discard && GetCurrentThreadId() == g_redir.tid) {
        std::string n = NormPath(FullPathA(eng::FileFullPath(self)));
        if (n == g_redir.session->slotDirNorm) return true; // the clone creates the directory
    }
    return o_DirCreate(self);
}

static long __fastcall h_WriteBuf(void* self, void*, const void* d, long n) {
    if (g_io.active) {
        g_io.writeCalls++;
        g_io.writeBytes += n > 0 ? n : 0;
    }
    return o_WriteBuf(self, d, n);
}
static int __fastcall h_WriteStr(void* self, void*, const char* s) {
    if (g_io.active) {
        g_io.writeCalls++;
        g_io.writeBytes += s ? strlen(s) : 0;
    }
    return o_WriteStr(self, s);
}
static int __fastcall h_Seek(void* self, void*, long p) {
    if (g_io.active) g_io.seekCalls++;
    return o_Seek(self, p);
}
static long __fastcall h_Pos(void* self, void*) {
    if (g_io.active) g_io.posCalls++;
    return o_Pos(self);
}

// ====================================================================== reading files from memory while loading
// While a savegame or a level loads (main thread only), every file the engine opens for reading - the savegame's
// files, and the meshes, models, animations, textures and worlds it loads from the VDF archives - is read
// completely once. The engine then reads it in very small pieces (archivers: one byte per call; meshes and
// animations: a few bytes per call, with Pos and Seek in between), each time through the VDFS library and its
// lock; these reads are served from memory instead. Read, Pos and Size set the object's fields as zFILE_VDFS does
// (last result, end-of-file flag). Seek inside the file sets them as zFILE_VDFS::Seek does with vdf_fseek (the
// new position as the result, the end-of-file flag off) without moving the real file; any other seek (outside the
// file: an error the game reports) and every seek of a check run also moves the real file, exactly as before. Any
// other function turns the file back into the real one at the same position.
struct MemRead {
    void* obj = nullptr;
    uint8_t* data = nullptr;
    uint32_t size = 0, pos = 0;
    bool heap = false; // small files: from the process heap, large ones: VirtualAlloc
    // the last read as the game asked for it (start, bytes asked, where it ended): done again on the real file before
    // the real file takes over (see RdSyncReal)
    uint32_t lastStart = 0, lastLen = 0, lastEnd = 0;
};
static std::vector<MemRead*> g_rd;
static void* g_rdVtbl[eng::ZFILE_VTBL_ENTRIES];
static bool g_rdReady = false;
static int g_rdDepth = 0;
static DWORD g_rdTid = 0;
static bool g_rdVerify = false;
static ReadMemStats g_rdStats;
static std::string g_rdDirNorm;
static bool g_rdAll = true, g_rdFastSeek = true; // test switches (environment SB_RDALL, SB_RDSEEK: 0 = off)

typedef long (__thiscall* zf_long_t)(void*);
typedef int (__thiscall* zf_seek_t)(void*, long);
typedef long (__thiscall* zf_read_t)(void*, void*, long);
static long OrigSize(void* f) { return ((zf_long_t)g_origVtbl[eng::VT_F_Size / 4])(f); }
static long OrigPos(void* f) { return ((zf_long_t)g_origVtbl[eng::VT_F_Pos / 4])(f); }
static int OrigSeek(void* f, long p) { return ((zf_seek_t)g_origVtbl[eng::VT_F_Seek / 4])(f, p); }
static long OrigRead(void* f, void* d, long n) { return ((zf_read_t)g_origVtbl[eng::VT_F_ReadBuf / 4])(f, d, n); }

static MemRead* g_rdLast = nullptr; // the file read last (millions of one-byte reads in a row)
static MemRead* FindRd(void* obj) {
    if (g_rdLast && g_rdLast->obj == obj) return g_rdLast;
    for (MemRead* m : g_rd)
        if (m->obj == obj) return g_rdLast = m;
    return nullptr;
}
static const uint32_t kRdHeapMax = 1u << 20; // up to 1 MB from the process heap
static void RdFree(uint8_t* data, bool heap) {
    if (!data) return;
    if (heap) HeapFree(GetProcessHeap(), 0, data);
    else VirtualFree(data, 0, MEM_RELEASE);
}
static void DropRd(MemRead* m) { // the object uses the real file again
    if (g_rdLast == m) g_rdLast = nullptr;
    *(void**)m->obj = (void*)eng::A_zFILE_VDFS_vtbl;
    g_rd.erase(std::find(g_rd.begin(), g_rd.end(), m));
    RdFree(m->data, m->heap);
    delete m;
}

static void TryMemRead(void* f) {
    long size = OrigSize(f);
    if (size <= 0 || size > 256L * 1024 * 1024) return;
    long res0 = eng::Field<long>(f, eng::F_vdfResult); // as Open left them
    uint8_t eof0 = eng::Field<uint8_t>(f, eng::F_vdfEof);
    const bool heap = (uint32_t)size <= kRdHeapMax;
    uint8_t* data = heap ? (uint8_t*)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)size)
                         : (uint8_t*)VirtualAlloc(nullptr, (SIZE_T)size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!data) return;
    long got = OrigRead(f, data, size);
    OrigSeek(f, 0);
    eng::SetField<long>(f, eng::F_vdfResult, res0);
    eng::SetField<uint8_t>(f, eng::F_vdfEof, eof0);
    if (got != size) {
        RdFree(data, heap);
        return;
    }
    MemRead* m = new MemRead;
    m->obj = f;
    m->data = data;
    m->size = (uint32_t)size;
    m->heap = heap;
    *(void**)f = g_rdVtbl;
    g_rd.push_back(m);
    g_rdStats.files++;
    g_rdStats.bytes += (uint64_t)size;
}

bool ReadMemIsFile(const void* f) { return f && *(void* const*)f == (const void*)g_rdVtbl; }

static int (__thiscall* o_Open)(void*, bool);
static int __fastcall h_Open(void* self, void*, bool write) {
    int r = o_Open(self, write);
    if (r != 0 || write || g_rdDepth <= 0 || GetCurrentThreadId() != g_rdTid) return r;
    if (!*(bool*)eng::A_vdfsInitialized || eng::Field<long>(self, eng::F_vdfHandle) < 0) return r;
    if (FindRd(self)) return r;
    if (!g_rdAll && !IsUnder(NormPath(FullPathA(eng::FileFullPath(self))), g_rdDirNorm)) return r;
    TryMemRead(self);
    return r;
}

static void Mismatch(const char* what, long a, long b) {
    if (++g_rdStats.mismatches <= 5) Log("READ CHECK MISMATCH: %s - memory %ld, file %ld", what, a, b);
}

// Before the real file takes over, it is put where the game's own reads would have left it: the last read is done
// again on it (same place, same size), then - if the game moved on with a seek since - that seek. This matters when
// the game seeks outside the file (some meshes and animations end with a broken chunk, e.g. New Balance's
// INNOS_NW_MISC_01.MDL): vdf_fseek fails, and vdfs32g's next reads go on from the system's file position, which is
// where the last real read ended. The two fields stay as the game's calls left them.
static void RdSyncReal(void* self, MemRead* m) {
    const long res = eng::Field<long>(self, eng::F_vdfResult);
    const uint8_t eof = eng::Field<uint8_t>(self, eng::F_vdfEof);
    if (m->lastLen) {
        OrigSeek(self, (long)m->lastStart);
        std::vector<uint8_t> tmp((size_t)m->lastLen + 1);
        OrigRead(self, tmp.data(), (long)m->lastLen);
    }
    if ((!m->lastLen || m->lastEnd != m->pos) && m->pos < m->size) OrigSeek(self, (long)m->pos);
    eng::SetField<long>(self, eng::F_vdfResult, res);
    eng::SetField<uint8_t>(self, eng::F_vdfEof, eof);
}

static void* __fastcall rd_Dtor(void* self, void*, unsigned flags) {
    if (MemRead* m = FindRd(self)) DropRd(m);
    return ((void*(__thiscall*)(void*, unsigned))g_origVtbl[0])(self, flags);
}
static int __fastcall rd_Close(void* self, void*) {
    if (MemRead* m = FindRd(self)) DropRd(m);
    return ((int(__thiscall*)(void*))g_origVtbl[eng::VT_F_Close / 4])(self);
}
static long __fastcall rd_Size(void* self, void*) {
    MemRead* m = FindRd(self);
    if (!m) return OrigSize(self);
    if (g_rdVerify) {
        long real = OrigSize(self);
        g_rdStats.checked++;
        if (real != (long)m->size) Mismatch("Size", (long)m->size, real);
    }
    eng::SetField<long>(self, eng::F_vdfResult, (long)m->size);
    return (long)m->size;
}
static long __fastcall rd_Pos(void* self, void*) {
    MemRead* m = FindRd(self);
    if (!m) return OrigPos(self);
    if (g_rdVerify) {
        long real = OrigPos(self);
        g_rdStats.checked++;
        if (real != (long)m->pos) Mismatch("Pos", (long)m->pos, real);
    }
    eng::SetField<long>(self, eng::F_vdfResult, (long)m->pos);
    return (long)m->pos;
}
static int __fastcall rd_Seek(void* self, void*, long p) {
    MemRead* m = FindRd(self);
    // inside the file: vdf_fseek sets the position and returns it (it is below the size); zFILE_VDFS::Seek keeps
    // that as the last result, clears the end-of-file flag and returns 0
    const bool inside = m && (uint32_t)p < m->size;
    if (inside && !g_rdVerify && g_rdFastSeek) {
        m->pos = (uint32_t)p;
        eng::SetField<long>(self, eng::F_vdfResult, p);
        eng::SetField<uint8_t>(self, eng::F_vdfEof, 0);
        g_rdStats.seeks++;
        return 0;
    }
    if (m && !inside) { // outside the file: an error the game reports - from now on the real file, as the game left it
        static int n = 0;
        if (n++ < 5)
            Log("  reading from memory: Seek(%ld) outside %s (%u bytes) - the file is read directly again", p,
                FullPathA(eng::FileFullPath(self)).c_str(), m->size);
        RdSyncReal(self, m);
        DropRd(m);
        g_rdStats.seeks++;
        g_rdStats.demoted++;
        return OrigSeek(self, p);
    }
    int r = OrigSeek(self, p); // the real file moves: same fields, same messages as without SaveBoost
    if (m) {
        g_rdStats.seeks++;
        if (inside) { // test runs: the real seek against the one above
            g_rdStats.checked++;
            if (r != 0) Mismatch("Seek return", 0, r);
            else if (eng::Field<long>(self, eng::F_vdfResult) != p)
                Mismatch("Seek result", p, eng::Field<long>(self, eng::F_vdfResult));
            else if (eng::Field<uint8_t>(self, eng::F_vdfEof) != 0)
                Mismatch("end-of-file flag after Seek", 0, eng::Field<uint8_t>(self, eng::F_vdfEof));
        }
        if (eng::Field<long>(self, eng::F_vdfResult) >= 0) m->pos = (uint32_t)p;
        else DropRd(m); // cannot happen inside the file: from now on the real file, where the engine asked for
    }
    return r;
}
static long __fastcall rd_Read(void* self, void*, void* dst, long n) {
    MemRead* m = FindRd(self);
    if (!m || !dst || n < 0) {
        if (m) {
            RdSyncReal(self, m);
            DropRd(m);
            g_rdStats.demoted++;
        }
        return OrigRead(self, dst, n);
    }
    uint32_t cnt = std::min<uint32_t>((uint32_t)n, m->size - m->pos);
    m->lastStart = m->pos;
    m->lastLen = (uint32_t)n;
    m->lastEnd = m->pos + cnt;
    if (g_rdVerify) { // the real file reads the same bytes in step
        uint8_t eofBefore = eng::Field<uint8_t>(self, eng::F_vdfEof);
        std::vector<uint8_t> tmp((size_t)n + 1);
        long real = OrigRead(self, tmp.data(), n);
        uint8_t realEof = eng::Field<uint8_t>(self, eng::F_vdfEof);
        uint8_t ourEof = cnt < (uint32_t)n ? 1 : eofBefore;
        g_rdStats.checked++;
        const uint32_t mis0 = g_rdStats.mismatches;
        if (real != (long)cnt) Mismatch("Read count", (long)cnt, real);
        else if (cnt && memcmp(tmp.data(), m->data + m->pos, cnt) != 0) Mismatch("Read bytes at", (long)m->pos, -1);
        else if (realEof != ourEof) Mismatch("end-of-file flag", ourEof, realEof);
        if (g_rdStats.mismatches != mis0 && g_rdStats.mismatches <= 5)
            Log("  (in %s, %ld bytes asked, memory size %u)", FullPathA(eng::FileFullPath(self)).c_str(), n, m->size);
    }
    if (cnt == 1) *(uint8_t*)dst = m->data[m->pos];
    else memcpy(dst, m->data + m->pos, cnt);
    m->pos += cnt;
    eng::SetField<long>(self, eng::F_vdfResult, (long)cnt);
    if (cnt < (uint32_t)n) eng::SetField<uint8_t>(self, eng::F_vdfEof, 1);
    g_rdStats.reads++;
    return (long)cnt;
}

static void __cdecl RdDemote(void* obj, int index);

// zFILE_VDFS::Read(char*) as the original does it: the buffer starts with a fixed string (""), then one byte after
// the other is read and appended (a 0 byte appends nothing) until '\n' (kept) or the end of the file (sets the
// end-of-file flag); with the flag already set it stops after one byte. Always returns 0; the last-result field
// stays untouched. Read(zSTRING&) uses it through the table and stays original.
static void ReadLineMem(void* self, MemRead* m, char* dst) {
    strcpy(dst, (const char*)eng::A_vdfReadLineInit);
    size_t len = strlen(dst);
    for (;;) {
        m->lastStart = m->pos; // the original reads one byte per call
        m->lastLen = 1;
        if (m->pos >= m->size) {
            m->lastEnd = m->pos;
            eng::SetField<uint8_t>(self, eng::F_vdfEof, 1);
            return;
        }
        m->lastEnd = m->pos + 1;
        char c = (char)m->data[m->pos++];
        if (c) {
            dst[len++] = c;
            dst[len] = 0;
        }
        if (eng::Field<uint8_t>(self, eng::F_vdfEof) || c == '\n') return;
    }
}
static int __fastcall rd_ReadLine(void* self, void*, char* dst) {
    typedef int (__thiscall* rl_t)(void*, char*);
    rl_t orig = (rl_t)g_origVtbl[eng::VT_F_ReadLine / 4];
    MemRead* m = FindRd(self);
    if (!m || !dst) {
        if (m) RdDemote(self, eng::VT_F_ReadLine / 4);
        return orig(self, dst);
    }
    if (g_rdVerify) { // the original reads the same line from the real file first (it is in step)
        uint32_t n = 0;
        while (m->pos + n < m->size && m->data[m->pos + n] != '\n') n++;
        std::vector<char> tmp(strlen((const char*)eng::A_vdfReadLineInit) + n + 65536);
        uint8_t eofBefore = eng::Field<uint8_t>(self, eng::F_vdfEof);
        orig(self, tmp.data());
        uint8_t realEof = eng::Field<uint8_t>(self, eng::F_vdfEof);
        eng::SetField<uint8_t>(self, eng::F_vdfEof, eofBefore);
        ReadLineMem(self, m, dst);
        g_rdStats.checked++;
        if (strcmp(dst, tmp.data()) != 0) Mismatch("line at", (long)m->pos, -1);
        else if (eng::Field<uint8_t>(self, eng::F_vdfEof) != realEof)
            Mismatch("end-of-file flag after a line", eng::Field<uint8_t>(self, eng::F_vdfEof), realEof);
    } else {
        ReadLineMem(self, m, dst);
    }
    g_rdStats.reads++;
    return 0;
}

// any other function: back to the real file at the same position, then the original function
static void __cdecl RdDemote(void* obj, int index) {
    MemRead* m = FindRd(obj);
    if (!m) return;
    RdSyncReal(obj, m);
    if (g_rdStats.demoted++ < 5) Log("  reading from memory: zFILE function +0x%X - the file is read directly again", index * 4);
    DropRd(m);
}
static void* MakeRdThunk(int index) {
    uint8_t* p = AllocCode(32);
    if (!p) return nullptr;
    int i = 0;
    p[i++] = 0x51;                                  // push ecx          (keep 'this')
    p[i++] = 0x6A; p[i++] = (uint8_t)index;         // push index
    p[i++] = 0x51;                                  // push ecx
    p[i++] = 0xE8;                                  // call RdDemote
    *(int32_t*)(p + i) = (int32_t)((uintptr_t)&RdDemote - (uintptr_t)(p + i + 4));
    i += 4;
    p[i++] = 0x83; p[i++] = 0xC4; p[i++] = 0x08;    // add esp, 8
    p[i++] = 0x59;                                  // pop ecx
    p[i++] = 0xFF; p[i++] = 0x25;                   // jmp [original function]
    *(uint32_t*)(p + i) = (uint32_t)(uintptr_t)&g_origVtbl[index];
    i += 4;
    FlushInstructionCache(GetCurrentProcess(), p, i);
    return p;
}

static bool ReadMemInit() {
    for (int i = 0; i < eng::ZFILE_VTBL_ENTRIES; i++) {
        g_rdVtbl[i] = MakeRdThunk(i);
        if (!g_rdVtbl[i]) return false;
    }
    // names, paths, IsOpened, Reset (= virtual Seek(0)), Eof (only reads the flag kept above), Read(zSTRING&)
    // (= virtual Read(char*) into the object's own buffer, then string work) stay original
    for (int off : { 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C, 0x40,
                     0x44, 0x48, 0x4C, 0x7C, 0x9C, 0xB0, 0xC4, 0xE0 })
        g_rdVtbl[off / 4] = g_origVtbl[off / 4];
    g_rdVtbl[eng::VT_F_ReadLine / 4] = (void*)&rd_ReadLine;
    g_rdVtbl[0x00 / 4] = (void*)&rd_Dtor;
    g_rdVtbl[eng::VT_F_Close / 4] = (void*)&rd_Close;
    g_rdVtbl[eng::VT_F_Size / 4] = (void*)&rd_Size;
    g_rdVtbl[eng::VT_F_Pos / 4] = (void*)&rd_Pos;
    g_rdVtbl[eng::VT_F_Seek / 4] = (void*)&rd_Seek;
    g_rdVtbl[eng::VT_F_ReadBuf / 4] = (void*)&rd_Read;
    return PatchPointer("zFILE::Open", eng::A_zFILE_VDFS_vtbl + eng::VT_F_Open, (void*)&h_Open, (void**)&o_Open);
}

void ReadMemBegin(bool verify) {
    if (!g_rdReady || g_rdDepth++ > 0) return;
    g_rdTid = GetCurrentThreadId();
    g_rdVerify = verify;
    g_rdStats = ReadMemStats();
    g_rdDirNorm = NormPath(SavesDirAbs());
    char e[8] = {};
    g_rdAll = !(GetEnvironmentVariableA("SB_RDALL", e, sizeof e) && e[0] == '0');
    e[0] = 0;
    g_rdFastSeek = !(GetEnvironmentVariableA("SB_RDSEEK", e, sizeof e) && e[0] == '0');
    e[0] = 0;
    if (GetEnvironmentVariableA("SB_RDVERIFY", e, sizeof e) && e[0] == '1') g_rdVerify = true;
}
bool ReadMemEnd(ReadMemStats* out) {
    if (g_rdDepth <= 0 || --g_rdDepth > 0) return false;
    g_rdVerify = false;
    if (out) *out = g_rdStats;
    return true;
}

void* ReadMemPeek(void* f, const uint8_t** data, uint32_t* avail) {
    if (!f || *(void* const*)f != (const void*)g_rdVtbl) return nullptr;
    MemRead* m = FindRd(f);
    if (!m) return nullptr;
    *data = m->data + m->pos;
    *avail = m->size - m->pos;
    return m;
}
void ReadMemTake(void* handle, void* f, uint32_t k) {
    MemRead* m = (MemRead*)handle;
    if (!m || m->obj != f || k == 0 || k > m->size - m->pos) return;
    m->pos += k;
    m->lastStart = m->pos - 1; // the last of the one-byte reads
    m->lastLen = 1;
    m->lastEnd = m->pos;
    eng::SetField<long>(f, eng::F_vdfResult, 1); // each of them got its byte: the end-of-file flag stays
}
bool ReadMemVerifying() { return g_rdVerify; }
bool ReadMemMarkGet(void* f, ReadMemMark* mk) {
    MemRead* m = (f && *(void* const*)f == (const void*)g_rdVtbl) ? FindRd(f) : nullptr;
    if (!m) return false;
    mk->pos = m->pos;
    mk->size = m->size;
    mk->lastStart = m->lastStart;
    mk->lastLen = m->lastLen;
    mk->lastEnd = m->lastEnd;
    mk->res = eng::Field<long>(f, eng::F_vdfResult);
    mk->eof = eng::Field<uint8_t>(f, eng::F_vdfEof);
    return true;
}
bool ReadMemMarkSet(void* f, const ReadMemMark& mk) {
    MemRead* m = (f && *(void* const*)f == (const void*)g_rdVtbl) ? FindRd(f) : nullptr;
    if (!m || mk.pos > m->size) return false;
    if (g_rdVerify) OrigSeek(f, (long)mk.pos); // the real file reads in step: it goes back as well
    m->pos = mk.pos;
    m->lastStart = mk.lastStart;
    m->lastLen = mk.lastLen;
    m->lastEnd = mk.lastEnd;
    eng::SetField<long>(f, eng::F_vdfResult, mk.res);
    eng::SetField<uint8_t>(f, eng::F_vdfEof, mk.eof);
    return true;
}

bool SaveIoInit() {
    void** vt = (void**)eng::A_zFILE_VDFS_vtbl;
    if (vt[eng::VT_F_Create / 4] != (void*)eng::A_zFILE_FILE_Create) {
        Log("zFILE_VDFS vtable has unexpected contents (Create = %p)", vt[eng::VT_F_Create / 4]);
        return false;
    }
    for (int i = 0; i < eng::ZFILE_VTBL_ENTRIES; i++) g_origVtbl[i] = vt[i];

    // in-memory table: by default every function turns the file into a real one first
    for (int i = 0; i < eng::ZFILE_VTBL_ENTRIES; i++) g_memVtbl[i] = MakeDemoteThunk(i);
    // functions that only deal with names/paths or forward to other virtual functions stay original
    for (int off : kKeepOriginal) g_memVtbl[off / 4] = g_origVtbl[off / 4];
    g_memVtbl[0x00 / 4] = (void*)&mem_Dtor;
    g_memVtbl[0x7C / 4] = (void*)&mem_IsOpened;
    g_memVtbl[0x84 / 4] = (void*)&mem_Create;
    g_memVtbl[0x98 / 4] = (void*)&mem_Close;
    g_memVtbl[0xA4 / 4] = (void*)&mem_Size;
    g_memVtbl[0xA8 / 4] = (void*)&mem_Pos;
    g_memVtbl[0xAC / 4] = (void*)&mem_Seek;
    g_memVtbl[0xB0 / 4] = (void*)&mem_Eof;
    g_memVtbl[0xB8 / 4] = (void*)&mem_WriteBuf;
    g_memVtbl[0xC0 / 4] = (void*)&mem_WriteStr;
    g_memVtbl[0xE4 / 4] = (void*)&mem_Flush;

    uintptr_t base = eng::A_zFILE_VDFS_vtbl;
    bool ok = PatchPointer("zFILE::Create", base + eng::VT_F_Create, (void*)&h_Create, (void**)&o_Create) &&
              PatchPointer("zFILE::DirCreate", base + eng::VT_F_DirCreate, (void*)&h_DirCreate, (void**)&o_DirCreate) &&
              PatchPointer("zFILE::Write(buf)", base + eng::VT_F_WriteBuf, (void*)&h_WriteBuf, (void**)&o_WriteBuf) &&
              PatchPointer("zFILE::Write(str)", base + eng::VT_F_WriteStr, (void*)&h_WriteStr, (void**)&o_WriteStr) &&
              PatchPointer("zFILE::Seek", base + eng::VT_F_Seek, (void*)&h_Seek, (void**)&o_Seek) &&
              PatchPointer("zFILE::Pos", base + eng::VT_F_Pos, (void*)&h_Pos, (void**)&o_Pos);
    if (!ok) return false;
    g_rdReady = ReadMemInit();
    if (!g_rdReady) Log("reading savegames from memory: not available");
    g_teeReady = TeeInit();
    if (!g_teeReady) Log("check of in-memory files: not available");

    InitializeCriticalSection(&g_wcs);
    g_wEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    g_wIdle = CreateEventA(nullptr, TRUE, TRUE, nullptr);
    g_wThread = CreateThread(nullptr, 0, WriterMain, nullptr, 0, nullptr);
    g_writerAvailable = g_wThread != nullptr;
    if (g_wThread) SetThreadPriority(g_wThread, THREAD_PRIORITY_BELOW_NORMAL);
    return true;
}
