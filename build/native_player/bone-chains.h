#pragma once
#include <cstdint>
#include <cstring>
#ifndef __arm64ec__
#include <emmintrin.h>
#endif

// World and local coordinates of transforms, as the engine works them out (Transform::GetPosition,
// GetRotation, TransformPoint/Direction, InverseTransformPoint/Direction): the same operations in the
// same order, so the same bits. While one character's springs are updated only the spring bones turn;
// everything not below one of them keeps its place, and points asked about one collider share their way
// down from the root with the next. The engine walks the whole way every time; here it is remembered.
namespace bone_chains {
struct V3 { float x, y, z; };
struct V4 { float x, y, z, w; };
#ifdef __arm64ec__
// The engine is emulated there, and `inverse` would not give the estimates of the emulated processor.
inline void forget() {}
inline void turned(const char *) {}
inline bool position(const char *, V3 &) { return false; }
inline bool rotation(const char *, V4 &) { return false; }
inline bool point(const char *, const V3 &, V3 &) { return false; }
inline bool direction(const char *, const V3 &, V3 &) { return false; }
inline bool pointBack(const char *, const V3 &, V3 &) { return false; }
inline bool directionBack(const char *, const V3 &, V3 &) { return false; }
#else
typedef __m128 F;
inline F bits(uint32_t x, uint32_t y, uint32_t z, uint32_t w) { return _mm_castsi128_ps(_mm_set_epi32(int(w), int(z), int(y), int(x))); }
#define BC_SHUFFLE(v, order) _mm_castsi128_ps(_mm_shuffle_epi32(_mm_castps_si128(v), order))
inline F load(const V3 &v) { return _mm_set_ps(0, v.z, v.y, v.x); }
inline V3 three(F v) { alignas(16) float f[4]; _mm_store_ps(f, v); return {f[0], f[1], f[2]}; }

struct Turn { F x, y, z; }; // a quaternion as the engine applies it: v + x*v.x + (y*v.y + z*v.z)
inline Turn turn(F q) {
    const F two_nnp = _mm_set_ps(0, 2, -2, -2), two_npn = _mm_set_ps(0, -2, 2, -2), two_pnn = _mm_set_ps(0, -2, -2, 2);
    const F x = BC_SHUFFLE(q, 0), y = BC_SHUFFLE(q, 0x55), z = BC_SHUFFLE(q, 0xaa), a = BC_SHUFFLE(q, 0x8e), b = BC_SHUFFLE(q, 0xdb), c = BC_SHUFFLE(q, 0x71);
    return {_mm_sub_ps(_mm_mul_ps(_mm_mul_ps(y, two_npn), c), _mm_mul_ps(_mm_mul_ps(z, two_pnn), a)),
            _mm_sub_ps(_mm_mul_ps(_mm_mul_ps(z, two_nnp), b), _mm_mul_ps(_mm_mul_ps(x, two_npn), c)),
            _mm_sub_ps(_mm_mul_ps(_mm_mul_ps(x, two_pnn), a), _mm_mul_ps(_mm_mul_ps(y, two_nnp), b))};
}
inline F apply(const Turn &t, F v) {
    return _mm_add_ps(_mm_add_ps(_mm_mul_ps(t.y, BC_SHUFFLE(v, 0x55)), _mm_mul_ps(t.z, BC_SHUFFLE(v, 0xaa))),
                      _mm_add_ps(_mm_mul_ps(t.x, BC_SHUFFLE(v, 0)), v));
}
inline F conjugate(F q) { return _mm_xor_ps(q, bits(0x80000000, 0x80000000, 0x80000000, 0)); }
// one over the scale; almost nothing counts as nothing
inline F inverse(F s) {
    const F first = _mm_rcp_ps(s), small = _mm_cmplt_ps(_mm_and_ps(s, bits(0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff)), bits(0x3089705f, 0x3089705f, 0x3089705f, 0x3089705f));
    const F second = _mm_mul_ps(_mm_sub_ps(bits(0x40000002, 0x40000002, 0x40000002, 0x40000002), _mm_mul_ps(first, s)), first);
    const F third = _mm_mul_ps(second, _mm_sub_ps(_mm_set1_ps(2), _mm_mul_ps(second, s))), good = _mm_cmpeq_ps(third, third);
    return _mm_andnot_ps(small, _mm_or_ps(_mm_and_ps(good, third), _mm_andnot_ps(good, first)));
}

constexpr int Indexes = 32768, Nodes = 2048; // places in a hierarchy; those looked at during one update
struct Node {
    F place, scale, rotation, less, flips, position, worldRotation;
    Turn out, back;
    F over;             // one over the scale
    Node *up;           // nullptr at the root
    int32_t index;
    uint32_t positionAt, rotationAt; // `moves` for which the world values hold, 0 none
    bool steady, inverted;
};
struct Question { uint64_t xy; uint32_t z, round, stamp; F asked; uint32_t at[Nodes]; F answer[Nodes]; };
struct Space {
    const char *hierarchy;
    const char *local;
    const int32_t *parents;
    uint32_t round, turnQuestion;
    int used;
    uint16_t slot[Indexes]; // only believed where the node agrees, so it never needs clearing
    Node node[Nodes];
    Question points[4], directions[4];
};
struct Turning { const char *hierarchy; uint64_t bits[Indexes / 64]; };
alignas(64) inline Space spaces[3];
alignas(64) inline Turning turning[64];
inline uint32_t rounds = 0, moves = 1, stamps = 0;

inline Turning &turningOf(const char *h) {
    Turning &t = turning[(reinterpret_cast<uint64_t>(h) * UINT64_C(0x9E3779B97F4A7C15)) >> 58];
    if (t.hierarchy != h) { std::memset(&t, 0, sizeof t); t.hierarchy = h; }
    return t;
}
// Everything may have moved: a new update, or the game's own code ran.
inline void forget() { for (Space &s : spaces) s.hierarchy = nullptr; }
inline void begin(Space &s) { s.round = ++rounds; s.used = 0; }
inline Space *space(const char *transform, int32_t &index) {
    const char *h; int32_t i;
    std::memcpy(&h, transform + 0x38, 8);
    std::memcpy(&i, transform + 0x40, 4);
    if (!h || uint32_t(i) >= uint32_t(Indexes)) return nullptr;
    uint64_t busy;
    std::memcpy(&busy, h, 8);
    if (busy) return nullptr; // jobs still write to it: the engine's own function waits for them
    index = i;
    for (Space &s : spaces) if (s.hierarchy == h) return &s;
    static int next = 0;
    Space *free = nullptr;
    for (Space &s : spaces) if (!s.hierarchy) { free = &s; break; }
    if (!free) free = &spaces[next++ % 3];
    free->hierarchy = h;
    std::memcpy(&free->local, h + 0x18, 8);
    std::memcpy(&free->parents, h + 0x20, 8);
    begin(*free);
    return free;
}
inline Node *known(Space &s, int32_t i) {
    const unsigned k = s.slot[i];
    return k < unsigned(s.used) && s.node[k].index == i ? &s.node[k] : nullptr;
}
[[gnu::noinline]] inline Node *read(Space &s, int32_t i) {
    const int32_t parent = s.parents[i];
    Node *up = nullptr;
    if (parent >= 0) {
        if (parent >= Indexes) return nullptr;
        up = known(s, parent);
        if (!up && !(up = read(s, parent))) return nullptr;
    }
    if (s.used == Nodes) return nullptr;
    Node &n = s.node[s.used];
    s.slot[i] = uint16_t(s.used++);
    const float *at = reinterpret_cast<const float *>(s.local + 48 * int64_t(i));
    n.index = i;
    n.up = up;
    n.place = _mm_loadu_ps(at);
    n.rotation = _mm_loadu_ps(at + 4);
    n.scale = _mm_loadu_ps(at + 8);
    n.out = turn(n.rotation);
    const F sign = _mm_set1_ps(-0.0f), one = _mm_xor_ps(_mm_and_ps(n.scale, sign), _mm_set1_ps(1));
    n.less = _mm_and_ps(_mm_cmplt_ps(n.scale, _mm_setzero_ps()), sign);
    n.flips = _mm_and_ps(sign, _mm_andnot_ps(bits(0, 0, 0, ~0u), _mm_mul_ps(BC_SHUFFLE(one, 0x41), BC_SHUFFLE(one, 0x9a))));
    n.steady = (!up || up->steady) && !(turningOf(s.hierarchy).bits[i / 64] >> (i % 64) & 1);
    n.inverted = false;
    n.positionAt = n.rotationAt = 0;
    return &n;
}
inline Node *node(Space &s, int32_t i) { Node *n = known(s, i); return n ? n : read(s, i); }
inline void invert(Node &n) {
    if (n.inverted) return;
    n.back = turn(conjugate(n.rotation));
    n.over = inverse(n.scale);
    n.inverted = true;
}
inline F up(const Node &n, F p) { return _mm_add_ps(apply(n.out, _mm_mul_ps(n.scale, p)), n.place); }
inline bool position(const char *t, V3 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    if (!n->positionAt || (!n->steady && n->positionAt != moves)) {
        F p = n->place;
        for (const Node *k = n->up; k; k = k->up) p = up(*k, p);
        n->position = p;
        n->positionAt = moves;
    }
    out = three(n->position);
    return true;
}
inline bool rotation(const char *t, V4 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    if (!n->rotationAt || (!n->steady && n->rotationAt != moves)) {
        F r = n->rotation;
        for (const Node *k = n->up; k; k = k->up) {
            const Node &a = *k;
            r = _mm_xor_ps(a.flips, r);
            const F q = a.rotation, two = _mm_mul_ps(q, BC_SHUFFLE(r, 0x88)), three = _mm_mul_ps(BC_SHUFFLE(q, 0xaf), r), four = _mm_mul_ps(_mm_movelh_ps(q, q), BC_SHUFFLE(r, 0xf5));
            F v = _mm_sub_ps(_mm_mul_ps(q, BC_SHUFFLE(r, 0xd2)), BC_SHUFFLE(two, 0x1e));
            v = _mm_sub_ps(v, BC_SHUFFLE(three, 0x8d));
            v = _mm_sub_ps(v, BC_SHUFFLE(four, 0x63));
            r = conjugate(BC_SHUFFLE(v, 0xd2));
        }
        n->worldRotation = r;
        n->rotationAt = moves;
    }
    _mm_storeu_ps(&out.x, n->worldRotation);
    return true;
}
inline bool point(const char *t, const V3 &in, V3 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    F p = load(in);
    for (const Node *k = n; k; k = k->up) p = up(*k, p);
    out = three(p);
    return true;
}
inline bool direction(const char *t, const V3 &in, V3 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    F d = apply(n->out, load(in));
    for (const Node *k = n->up; k; k = k->up) d = apply(k->out, _mm_xor_ps(d, k->less));
    out = three(d);
    return true;
}
inline Question &question(Space &s, Question (&all)[4], const V3 &in) {
    uint64_t xy; uint32_t z;
    std::memcpy(&xy, &in, 8);
    std::memcpy(&z, &in.z, 4);
    for (Question &q : all) if (q.round == s.round && q.xy == xy && q.z == z) return q;
    Question &q = all[s.turnQuestion++ & 3];
    q.xy = xy; q.z = z; q.round = s.round; q.stamp = ++stamps; q.asked = load(in);
    return q;
}
inline F pointDown(Space &s, Question &q, Node &n) {
    const ptrdiff_t i = &n - s.node;
    if (q.at[i] == q.stamp) return q.answer[i];
    invert(n);
    const F from = n.up ? pointDown(s, q, *n.up) : q.asked, v = _mm_mul_ps(apply(n.back, _mm_sub_ps(from, n.place)), n.over);
    if (n.steady) { q.answer[i] = v; q.at[i] = q.stamp; }
    return v;
}
inline F directionDown(Space &s, Question &q, Node &n) {
    const ptrdiff_t i = &n - s.node;
    if (q.at[i] == q.stamp) return q.answer[i];
    invert(n);
    const F v = apply(n.back, n.up ? _mm_xor_ps(directionDown(s, q, *n.up), n.up->less) : q.asked);
    if (n.steady) { q.answer[i] = v; q.at[i] = q.stamp; }
    return v;
}
inline bool pointBack(const char *t, const V3 &in, V3 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    out = three(pointDown(*s, question(*s, s->points, in), *n));
    return true;
}
inline bool directionBack(const char *t, const V3 &in, V3 &out) {
    int32_t i; Space *s = space(t, i); Node *n = s ? node(*s, i) : nullptr;
    if (!n) return false;
    out = three(directionDown(*s, question(*s, s->directions, in), *n));
    return true;
}
// after the engine has turned a transform
inline void turned(const char *t) {
    const char *h; int32_t i;
    std::memcpy(&h, t + 0x38, 8);
    std::memcpy(&i, t + 0x40, 4);
    ++moves;
    if (!h || uint32_t(i) >= uint32_t(Indexes)) return;
    uint64_t &word = turningOf(h).bits[i / 64];
    const uint64_t bit = UINT64_C(1) << (i % 64), was = word;
    word |= bit;
    for (Space &s : spaces) if (s.hierarchy == h) {
        if (!(was & bit)) begin(s); // learned something new: its children are not steady
        else if (Node *n = known(s, i)) {
            n->rotation = _mm_loadu_ps(reinterpret_cast<const float *>(s.local + 48 * int64_t(i)) + 4);
            n->out = turn(n->rotation);
            n->inverted = false;
        }
    }
}
#undef BC_SHUFFLE
#endif
}
