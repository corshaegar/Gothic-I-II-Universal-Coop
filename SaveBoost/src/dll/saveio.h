// SaveBoost - in-memory save files, background writer and atomic savegame directory replacement.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string>
#include <vector>
#include <memory>
#include <atomic>
#include "util.h"

// Growable byte buffer made of 1 MB blocks (avoids large contiguous allocations in the 32-bit game).
class ChunkBuf {
public:
    ChunkBuf() = default;
    ChunkBuf(const ChunkBuf&) = delete;
    ChunkBuf& operator=(const ChunkBuf&) = delete;
    ~ChunkBuf() { Clear(); }
    void Write(uint32_t pos, const void* data, uint32_t n);
    uint32_t Size() const { return size_; }
    bool Failed() const { return failed_; } // a block could not be allocated: the data is incomplete
    void Clear();
    void MoveFrom(ChunkBuf& o);
    std::vector<std::pair<const void*, size_t>> Parts() const;
private:
    static const uint32_t kShift = 20, kChunk = 1u << kShift;
    std::vector<uint8_t*> chunks_;
    uint32_t size_ = 0;
    bool failed_ = false;
};

// What happens to a save file when the engine closes it.
enum class Disp {
    Async,    // option 2: written by the background thread into the temporary slot directory
    Sync,     // written immediately into the temporary slot directory (clone process, fallback)
    Capture,  // kept in memory (option 1: thumbnail made before cloning)
    Discard,  // dropped (option 1: parent process after cloning; the clone writes the real file)
    InPlace,  // written in one piece into its own path when the engine closes it (a level change writes "current")
    Check,    // the engine writes its real file as usual; every call is also done in memory and compared
};

struct CapturedFile {
    std::string rel;
    ChunkBuf data;
};

// One savegame being written. Files of the slot directory are redirected into "<slot>.sbtmp",
// which replaces the slot directory in one step when everything is complete ("commit").
struct Session {
    int slot = -1;
    int mode = 0;
    std::string savesDir, slotDir, slotDirNorm, tmpDir, oldDir, okFile, currentDir;
    std::atomic<long> failed{ 0 };
    std::atomic<uint64_t> bytes{ 0 };
    std::atomic<int> files{ 0 };
    std::atomic<int> redirected{ 0 };    // engine files that were switched to memory
    bool copiedCurrent = false;          // CopyFromCurrent was handled for this session
    bool madeSlotDir = false;            // the slot was never used before, SessionCreateSlotDir made its directory
    uint64_t copyTime = 0;               // FILETIME when CopyFromCurrent was called
    bool keepOld = false;                // keep every file of the old savegame that is not rewritten (like vanilla)
    bool haveSnapshot = false;           // slotBefore was taken
    std::vector<FileStamp> slotBefore;   // the slot directory when the save started
    std::vector<std::pair<std::string, uint64_t>> written; // redirected files (lower case) and when they were closed
    bool nothingSaved = false;           // the engine wrote nothing: another module skipped the save
    std::vector<std::unique_ptr<CapturedFile>> captured;
    int64_t tStart = 0;                  // ticks when Write_Savegame started
    double stallMs = 0;                  // main thread blocked (set before commit is queued)
    double copyMs = 0, writeMs = 0;      // background work
    // Disp::Check (main thread): files followed, calls compared, calls with another result, bytes different at the
    // end, files the check could not follow to the end (another zFILE function, not closed)
    uint32_t chkFiles = 0, chkOps = 0, chkOpDiff = 0, chkByteDiff = 0, chkLost = 0;
    uint64_t chkBytes = 0;
};
typedef std::shared_ptr<Session> SessionPtr;

// Active redirection of save files (main thread only).
struct Redirect {
    SessionPtr session;
    Disp disp = Disp::Async;
    DWORD tid = 0;
};
extern Redirect g_redir;

// ---------------------------------------------------------------- setup
bool SaveIoInit();             // patches the zFILE_VDFS vtable, starts the writer thread
void SaveIoChildReset();       // inside the clone: forget the writer thread

// ---------------------------------------------------------------- statistics of real file I/O (vanilla saving)
struct IoStats {
    bool active = false;
    uint64_t writeCalls = 0, writeBytes = 0, seekCalls = 0, posCalls = 0, creates = 0;
};
extern IoStats g_io;

// ---------------------------------------------------------------- sessions
SessionPtr NewSession(int slot, int mode);   // main thread, needs the engine (zoptions, savegame manager)
std::string SavesDirAbs();                   // absolute path of the savegame directory, no trailing slash

// The slot directory before saving (main thread, before the engine writes): files that other mods write into it
// directly while the game saves (with their own file functions, not redirected) are found by the commit.
void SessionSnapshotSlot(const SessionPtr& s);
// Steps of a session; Async posts them to the writer thread, otherwise they run immediately.
void SessionPrepare(const SessionPtr& s, bool async);      // fresh temporary directory
void SessionCreateSlotDir(const SessionPtr& s);            // a slot that was never used before gets its directory (main thread)
void SessionCopyCurrent(const SessionPtr& s, bool async);  // replaces Dir_Copy(current, slot)
void SessionWriteCaptured(const SessionPtr& s);            // writes captured files (sync)
void SessionFinishOpenFiles(const SessionPtr& s);          // files the engine left open are completed (main thread)
// Commit: replaces the slot directory by the temporary one. 'onDone' runs afterwards on the thread that did it.
typedef void (*CommitCallback)(const SessionPtr& s, bool ok);
bool SessionCommit(const SessionPtr& s, bool async, CommitCallback onDone);
void SessionAbort(const SessionPtr& s);                    // removes the temporary directory

// Bytes in which a file differs from a memory copy (a length difference counts as that many bytes); 0xFFFFFFFF: the
// file cannot be read. *firstDiff: the first differing offset (0xFFFFFFFF: none), *fileSize: the file's size.
uint32_t CompareBufWithFile(const ChunkBuf& buf, const std::string& path, uint32_t* firstDiff, int64_t* fileSize);

// Repairs leftovers of an interrupted commit (crash, power loss) in the savegame directory.
void RecoverSaves(const std::string& savesDir);
void RecoverSlotDir(const std::string& slotDir);         // the same for one slot directory

// ---------------------------------------------------------------- background writer
bool WriterIdle();
bool WriterWaitIdle(DWORD timeoutMs);

// ---------------------------------------------------------------- loading: files read from memory
struct ReadMemStats {
    uint32_t files = 0, reads = 0, seeks = 0, demoted = 0, checked = 0, mismatches = 0;
    uint64_t bytes = 0;
};
void ReadMemBegin(bool verify);       // main thread, before a savegame or level loads (nested calls are counted)
bool ReadMemIsFile(const void* f);    // a zFILE_VDFS whose reads are served from memory (its table is SaveBoost's)
bool ReadMemEnd(ReadMemStats* out);   // true for the outermost call: *out tells what was read from memory
// Parts 24/25 (loadfast.cpp, main thread while loading): the lines of an archive taken from a file read from memory.
// ReadMemPeek: the bytes from the file's position on (nullptr: not such a file); ReadMemTake: moves on as k one-byte
// reads of the game would (the fields as the last of them leaves them). ReadMemVerifying: a check run, every read goes
// to the real file as well - nothing may be taken directly then.
void* ReadMemPeek(void* f, const uint8_t** data, uint32_t* avail);
void ReadMemTake(void* handle, void* f, uint32_t k);
bool ReadMemVerifying();
// Where a file read from memory is now, and back there (in a check run the real file as well); false: not such a file.
struct ReadMemMark {
    uint32_t pos = 0, size = 0, lastStart = 0, lastLen = 0, lastEnd = 0;
    long res = 0;
    uint8_t eof = 0;
};
bool ReadMemMarkGet(void* f, ReadMemMark* mk);
bool ReadMemMarkSet(void* f, const ReadMemMark& mk);
