// bone-chains.h must answer as the engine does however often it is asked and whatever turned in between: with
// everything it remembers, bit for bit what it works out afresh, and that is the usual arithmetic of transforms.
//   g++ -std=c++17 -O2 -static build/native_player/tests/bone-chains.cpp
#include "../bone-chains.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>

using namespace bone_chains;
static std::mt19937 rng(7);
static float number(float from, float to) { return std::uniform_real_distribution<float>(from, to)(rng); }
static unsigned pick(unsigned n) { return rng() % n; }
[[noreturn]] static void fail(const char *what) { std::fprintf(stderr, "bone chains: %s\n", what); std::exit(1); }

// The parts of the engine's objects that the header reads.
struct Local { float place[4], rotation[4], scale[4]; };
struct Hierarchy {
    alignas(8) char head[0x40]{};
    std::vector<Local> local;
    std::vector<int32_t> parents;
    void busy(bool on) { const uint64_t jobs = on; std::memcpy(head, &jobs, 8); }
};
struct Transform { alignas(8) char bytes[0x48]{}; };

static void rotate(Local &l) {
    float q[4], length = 0;
    for (float &c : q) { c = number(-1, 1); length += c * c; }
    for (int i = 0; i < 4; ++i) l.rotation[i] = q[i] / std::sqrt(length);
}
static std::unique_ptr<Hierarchy> grow(int size) {
    auto h = std::make_unique<Hierarchy>();
    h->local.resize(size);
    for (int i = 0; i < size; ++i) {
        // Chains with a few branches. Some bones are mirrored, as the game's are.
        h->parents.push_back(i ? pick(4) ? i - 1 : int(pick(i)) : -1);
        Local &l = h->local[i];
        rotate(l);
        for (int k = 0; k < 3; ++k) l.place[k] = number(-1, 1), l.scale[k] = pick(8) ? 1 : number(0.5f, 1.5f) * (pick(3) ? 1 : -1);
        l.place[3] = l.scale[3] = 0;
    }
    const void *local = h->local.data(), *parents = h->parents.data();
    std::memcpy(h->head + 0x18, &local, 8);
    std::memcpy(h->head + 0x20, &parents, 8);
    return h;
}

struct Answer { float v[4]{}; bool given = true; };
static Answer ask(int what, const char *transform, const V3 &in) {
    Answer a;
    V3 out{};
    V4 turn{};
    switch (what) {
        case 0: a.given = position(transform, out); break;
        case 1: a.given = rotation(transform, turn); break;
        case 2: a.given = point(transform, in, out); break;
        case 3: a.given = direction(transform, in, out); break;
        case 4: a.given = pointBack(transform, in, out); break;
        default: a.given = directionBack(transform, in, out); break;
    }
    if (what == 1) std::memcpy(a.v, &turn, 16);
    else std::memcpy(a.v, &out, 12);
    return a;
}

// The textbook's way, in double precision: point p of bone i in the world.
struct D3 { double x, y, z; };
static D3 turnedBy(const float *q, D3 p) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const D3 t{2 * (y * p.z - z * p.y), 2 * (z * p.x - x * p.z), 2 * (x * p.y - y * p.x)};
    return {p.x + w * t.x + y * t.z - z * t.y, p.y + w * t.y + z * t.x - x * t.z, p.z + w * t.z + x * t.y - y * t.x};
}
static D3 toWorld(const Hierarchy &h, int i, D3 p) {
    for (; i >= 0; i = h.parents[i]) {
        const Local &l = h.local[i];
        p = turnedBy(l.rotation, {p.x * l.scale[0], p.y * l.scale[1], p.z * l.scale[2]});
        p = {p.x + l.place[0], p.y + l.place[1], p.z + l.place[2]};
    }
    return p;
}
static void near_(const float *got, D3 wanted, const char *what) {
    const double size = 1 + std::fabs(wanted.x) + std::fabs(wanted.y) + std::fabs(wanted.z);
    if (std::fabs(got[0] - wanted.x) + std::fabs(got[1] - wanted.y) + std::fabs(got[2] - wanted.z) > size * 1e-3) fail(what);
}

int main() {
    // More hierarchies than it keeps at a time, each about a character's size.
    std::vector<std::unique_ptr<Hierarchy>> all;
    std::vector<Transform> transforms;
    std::vector<std::pair<int, int>> where;
    for (int h = 0; h < 5; ++h) {
        all.push_back(grow(120));
        for (int i = 0; i < 120; ++i) {
            const char *head = all[h]->head;
            Transform t;
            std::memcpy(t.bytes + 0x38, &head, 8);
            std::memcpy(t.bytes + 0x40, &i, 4);
            transforms.push_back(t);
            where.emplace_back(h, i);
        }
    }
    size_t asked = 0;
    for (int frame = 0; frame < 40; ++frame) {
        forget();
        // An animation moves everything between two updates.
        for (auto &h : all) for (auto &l : h->local) if (!pick(4)) { rotate(l); l.place[0] = number(-1, 1); }
        std::vector<V3> points;
        for (int i = 0; i < 6; ++i) points.push_back({number(-3, 3), number(-3, 3), number(-3, 3)});
        std::vector<Answer> answers;
        struct Asked { int what; unsigned transform, point; };
        std::vector<Asked> questions;
        const unsigned owner = pick(5) * 120;
        for (int step = 0; step < 200; ++step) {
            const unsigned t = pick(5) ? owner + pick(120) : pick(unsigned(transforms.size()));
            if (!pick(4)) {
                // A spring turns its bone.
                const auto [h, i] = where[t];
                rotate(all[h]->local[i]);
                turned(transforms[t].bytes);
                continue;
            }
            const int what = int(pick(6));
            const V3 &in = points[pick(6)];
            const Answer remembered = ask(what, transforms[t].bytes, in);
            if (!remembered.given) fail("no answer");
            // The same question to a memory that has seen nothing.
            static std::unique_ptr<Space[]> kept(new Space[3]);
            static Turning turningKept[64];
            std::memcpy(static_cast<void *>(kept.get()), spaces, sizeof spaces);
            std::memcpy(turningKept, turning, sizeof turning);
            forget();
            std::memset(turning, 0, sizeof turning);
            const Answer afresh = ask(what, transforms[t].bytes, in);
            std::memcpy(static_cast<void *>(spaces), kept.get(), sizeof spaces);
            std::memcpy(turning, turningKept, sizeof turning);
            if (std::memcmp(&remembered, &afresh, sizeof afresh)) fail("remembered something that has changed");
            const auto [h, i] = where[t];
            if (what == 0) near_(remembered.v, toWorld(*all[h], i, {0, 0, 0}), "wrong position");
            if (what == 2) near_(remembered.v, toWorld(*all[h], i, {in.x, in.y, in.z}), "wrong point");
            if (what == 4) near_(&in.x, toWorld(*all[h], i, {remembered.v[0], remembered.v[1], remembered.v[2]}), "wrong point back");
            ++asked;
        }
    }
    // While jobs move a hierarchy the engine has to answer, because it waits for them.
    all[0]->busy(true);
    V3 out;
    forget();
    if (position(transforms[0].bytes, out)) fail("answered for a hierarchy that is still moving");
    std::printf("bone chains: %zu questions, the same with and without memory\n", asked);
}
