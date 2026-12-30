// SaveBoost - GD3D11's WorldConverter::IndexVertices rewritten (part 21 in loadfast.cpp). GD3D11 puts the vertices of
// a triangle list into a std::map<ExVertexStruct, int> whose order compares x, y, z, u, v in turn - the first that
// differs by more than 0.001 decides - so "equal" is not exact and which vertex is found depends on the tree's shape.
// Here the same red-black tree (MSVC's _Find_lower_bound, _Insert_node and rotations: the same comparisons, the same
// shape, the same answers) in one block instead of a heap node per vertex, searched once per vertex instead of twice,
// and the triangles sorted at once instead of a std::set. Header only: a test program compares it with std::map.
#pragma once
#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <vector>

namespace gdindex {

// ExVertexStruct: position +0, normal +0xC, texture coordinates +0x18, lightmap coordinates +0x20, color +0x28
const uint32_t kStride = 0x2C;

struct alignas(32) Node {
    float k[5];    // x, y, z, u, v of its vertex
    uint32_t c[2]; // children: [0] left, [1] right (0: the head)
    uint32_t p;    // parent
};

struct Work {
    std::vector<Node> tree;      // [0]: the head (MSVC's sentinel: the child of every leaf; its parent is the root)
    std::vector<uint8_t> black;  // the nodes' colours (the head black)
    std::vector<uint32_t> first; // node i: place of its vertex in the list
    std::vector<uint16_t> idx;   // the list's indices
    std::vector<uint64_t> tri;   // the triangles (first << 32 | second << 16 | third), sorted, each once
    std::vector<uint32_t> pos;   // counting sort: start of each first index
    std::vector<uint32_t> rest;  // counting sort: second << 16 | third, by first index
    uint32_t nodes = 0, tris = 0;
    float eps = 0.001f;
    void Free() {
        std::vector<Node>().swap(tree);
        std::vector<uint8_t>().swap(black);
        std::vector<uint32_t>().swap(first);
        std::vector<uint16_t>().swap(idx);
        std::vector<uint64_t>().swap(tri);
        std::vector<uint32_t>().swap(pos);
        std::vector<uint32_t>().swap(rest);
    }
};

// the triangles of the list (nt index triples), sorted by (first, second, third) and each once, into w.tri; the
// order of a std::set<std::tuple<ushort, ushort, ushort>>. Counted by the first index, each group then sorted.
inline void SortTriangles(Work& w, const uint16_t* idx, uint32_t nt, uint32_t values) {
    const uint32_t nb = std::min<uint32_t>(values, 65536); // first indices are below this
    if (w.pos.size() < (size_t)nb + 1) w.pos.resize((size_t)nb + 1);
    if (w.rest.size() < nt) w.rest.resize(nt);
    if (w.tri.size() < nt) w.tri.resize(nt);
    uint32_t* pos = w.pos.data();
    uint32_t* rest = w.rest.data();
    uint64_t* tri = w.tri.data();
    memset(pos, 0, ((size_t)nb + 1) * sizeof(uint32_t));
    for (uint32_t k = 0; k < nt; k++) pos[idx[3 * k] + 1]++;
    for (uint32_t b = 0; b < nb; b++) pos[b + 1] += pos[b];
    for (uint32_t k = 0; k < nt; k++) rest[pos[idx[3 * k]]++] = (uint32_t)idx[3 * k + 1] << 16 | idx[3 * k + 2];
    uint32_t out = 0, from = 0;
    for (uint32_t b = 0; b < nb; b++) { // pos[b] is now the end of group b
        uint32_t* g = rest + from;
        const uint32_t len = pos[b] - from;
        from = pos[b];
        if (len > 24) {
            std::sort(g, g + len);
        } else {
            for (uint32_t i = 1; i < len; i++) {
                const uint32_t x = g[i];
                uint32_t j = i;
                for (; j > 0 && g[j - 1] > x; j--) g[j] = g[j - 1];
                g[j] = x;
            }
        }
        for (uint32_t i = 0; i < len; i++)
            if (i == 0 || g[i] != g[i - 1]) tri[out++] = (uint64_t)b << 32 | g[i];
    }
    w.tris = out;
}

// GD3D11's vertex order (+0xFBC90, inline in +0xFD940): |a - b| in float, more than the tolerance decides; NaN goes on
inline uint32_t Less(const float* a, const float* b, float eps) {
    for (int f = 0; f < 5; f++) {
        const float d = fabsf(a[f] - b[f]);
        if (d > eps) return a[f] < b[f] ? 1u : 0u;
    }
    return 0;
}

// MSVC's _Tree_val::_Lrotate (s = 0: the right child comes up) / _Rrotate (s = 1: the left one)
inline void Rotate(Node* t, uint32_t w, int s) {
    const int o = 1 - s; // the side the child comes from
    const uint32_t x = t[w].c[o];
    t[w].c[o] = t[x].c[s];
    if (t[x].c[s]) t[t[x].c[s]].p = w;
    t[x].p = t[w].p;
    if (w == t[0].p)
        t[0].p = x;
    else if (w == t[t[w].p].c[s])
        t[t[w].p].c[s] = x;
    else
        t[t[w].p].c[o] = x;
    t[x].c[s] = w;
    t[w].p = x;
}

// MSVC's _Tree_val::_Insert_node (+0x2A470 in GD3D11): z under 'parent' on side 'dir' (0 left, 1 right; parent 0: the
// first node), then the red-black fixup
inline void Insert(Node* t, uint8_t* black, uint32_t parent, uint32_t dir, uint32_t z) {
    t[z].p = parent;
    if (!parent) {
        t[0].p = t[0].c[0] = t[0].c[1] = z;
        black[z] = 1;
        return;
    }
    t[parent].c[dir] = z;
    if (parent == t[0].c[dir]) t[0].c[dir] = z; // the leftmost / rightmost node
    for (uint32_t x = z; !black[t[x].p];) {
        const uint32_t xp = t[x].p, xpp = t[xp].p;
        const int s = xp == t[xpp].c[0] ? 0 : 1; // the parent's side
        const uint32_t y = t[xpp].c[1 - s];
        if (!black[y]) {
            black[xp] = 1;
            black[y] = 1;
            black[xpp] = 0;
            x = xpp;
        } else {
            if (x == t[xp].c[1 - s]) {
                x = xp;
                Rotate(t, x, s);
            }
            black[t[x].p] = 1;
            black[t[t[x].p].p] = 0;
            Rotate(t, t[t[x].p].p, 1 - s);
        }
    }
    black[t[0].p] = 1;
}

// n vertices (n a multiple of 3): indices into w.idx (unsigned short: the node's value, a new vertex the next
// number), a node's first vertex into w.first, the triangles (each once, in order) into w.tri
inline void Index(Work& w, const uint8_t* in, uint32_t n) {
    if (w.tree.size() < (size_t)n + 1) w.tree.resize((size_t)n + 1);
    if (w.black.size() < (size_t)n + 1) w.black.resize((size_t)n + 1);
    if (w.first.size() < (size_t)n + 1) w.first.resize((size_t)n + 1);
    if (w.idx.size() < n) w.idx.resize(n);
    Node* t = w.tree.data();
    uint8_t* black = w.black.data();
    uint32_t* first = w.first.data();
    uint16_t* idx = w.idx.data();
    const float eps = w.eps;
    t[0] = Node{ { 0, 0, 0, 0, 0 }, { 0, 0 }, 0 };
    black[0] = 1;
    uint32_t count = 0;
    for (uint32_t i = 0; i < n; i++) {
        const float* v = (const float*)(in + (size_t)i * kStride);
        const float key[5] = { v[0], v[1], v[2], v[6], v[7] };
        // _Find_lower_bound: from the root, right while the node comes before the key; the last other one is the bound
        uint32_t parent = t[0].p, bound = 0, dir = 1;
        for (uint32_t x = t[0].p; x;) {
            parent = x;
            dir = Less(t[x].k, key, eps);
            bound = dir ? bound : x;
            x = t[x].c[dir];
        }
        if (bound && !Less(key, t[bound].k, eps)) { // found: its value
            idx[i] = (uint16_t)(bound - 1);
            continue;
        }
        const uint32_t z = ++count; // its value: z - 1
        memcpy(t[z].k, key, sizeof key);
        t[z].c[0] = t[z].c[1] = 0;
        black[z] = 0;
        first[z] = i;
        Insert(t, black, parent, dir, z);
        idx[i] = (uint16_t)(z - 1);
    }
    w.nodes = count;
    SortTriangles(w, idx, n / 3, count);
}

// the capacity MSVC's push_back leaves after n elements from empty (half again, at least one more)
inline uint32_t Growth(uint32_t n) {
    uint32_t cap = 0;
    while (cap < n) cap = std::max(cap + cap / 2, cap + 1);
    return cap;
}

} // namespace gdindex
