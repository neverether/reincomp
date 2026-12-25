#pragma once
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

// FindObjectsOfType makes Unity gather and sort every script in memory before it looks at their
// classes: several milliseconds of one frame in the field, for each search of the add-ons. Unity
// makes each script's managed object through il2cpp_object_new, so once a class has been searched
// for, its new objects are noted there and later searches ask only those. The answer is Unity's
// own: the objects of the class whose GameObject is active, by instance ID.
//
// Unity makes scripts on its loading thread too, before it lets anyone find them. So for the first
// seconds after a class was asked for, Unity still answers and the list learns from it. After that
// Unity checks it once a minute, and answers for good if the two ever differ.
namespace known_objects {
constexpr unsigned Kinds = 64;
constexpr size_t Limit = 512; // a class with more objects than this is left to Unity
constexpr ULONGLONG Learning = 10000, Checking = 60000; // ms
struct Kind {
    P klass = nullptr;
    std::vector<uint32_t> handles;
    std::atomic<bool> off{};
    ULONGLONG learned = 0, check = 0;
};
static Kind kinds[Kinds];
static std::atomic<unsigned> count{};
static std::atomic<uint64_t> others[1024]; // a class that belongs to none of the first (bits 56 up) kinds
static std::mutex lock;                    // guards the lists; never held while calling the game

static void note(unsigned kind, P object) {
    const uint32_t handle = il2cpp_gchandle_new_weakref(object, false);
    std::lock_guard guard(lock);
    kinds[kind].handles.push_back(handle);
}
// From il2cpp_object_new, on any thread.
static void created(P klass, P object) {
    const unsigned n = count.load(std::memory_order_acquire);
    if (!n || !object) return;
    auto &other = others[(uintptr_t(klass) >> 4) & 1023];
    const uint64_t none = uint64_t(uintptr_t(klass)) | uint64_t(n) << 56;
    if (other.load(std::memory_order_relaxed) == none) return;
    bool any = false;
    for (unsigned i = 0; i < n; ++i)
        if (il2cpp_class_is_subclass_of(klass, kinds[i].klass, false)) {
            any = true;
            if (!kinds[i].off.load(std::memory_order_relaxed)) note(i, object);
        }
    if (!any) other.store(none, std::memory_order_relaxed);
}

static P engine(const char *name, P type) {
    const auto it = registry.find(name);
    return it == registry.end() ? nullptr : reinterpret_cast<P (*)(P)>(it->second)(type);
}
static P item(P array, size_t i) { return static_cast<P *>(array)[4 + i]; } // after the array's header
static int start(P type) {
    static const P behaviour = [] {
        size_t n = 0;
        const auto all = static_cast<P *>(il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n));
        for (size_t i = 0; i < n; ++i)
            if (P k = il2cpp_class_from_name(il2cpp_assembly_get_image(all[i]), "UnityEngine", "MonoBehaviour")) return k;
        return P(nullptr);
    }();
    const P klass = il2cpp_class_from_system_type(type);
    const unsigned at = count.load(std::memory_order_relaxed);
    if (!klass || !behaviour || at == Kinds || klass == behaviour || !il2cpp_class_is_subclass_of(klass, behaviour, false)) return -1;
    kinds[at].klass = klass;
    kinds[at].learned = GetTickCount64() + Learning;
    count.store(at + 1, std::memory_order_release);
    // Those that exist already, active or not.
    const P all = engine("UnityEngine.Resources::FindObjectsOfTypeAll", type);
    const size_t n = all ? il2cpp_array_length(all) : 0;
    if (!all || n > Limit) {
        kinds[at].off.store(true);
        return -1;
    }
    for (size_t i = 0; i < n; ++i)
        if (P object = item(all, i)) note(at, object);
    return int(at);
}

// Unity's main thread, as for every search. Null leaves the question to Unity.
static P search(P type) {
    static const auto gameObject = reinterpret_cast<P (*)(P)>(registry.at("UnityEngine.Component::get_gameObject"));
    static const auto active = reinterpret_cast<uint8_t (*)(P)>(registry.at("UnityEngine.GameObject::get_activeInHierarchy"));
    static std::unordered_map<P, int> known;
    auto it = known.find(type);
    if (it == known.end()) it = known.emplace(type, start(type)).first;
    if (it->second < 0) return nullptr;
    Kind &kind = kinds[it->second];
    static std::vector<uint32_t> handles, gone;
    static std::vector<std::pair<int, P>> found;
    { std::lock_guard guard(lock); handles = kind.handles; }
    found.clear();
    gone.clear();
    for (uint32_t handle : handles) {
        const P object = il2cpp_gchandle_get_target(handle);
        if (!object) { gone.push_back(handle); continue; }
        const auto native = static_cast<const char *const *>(object)[2];
        if (!native) continue; // destroyed, or still being made
        const P owner = gameObject(object);
        if (!owner || !active(owner)) continue;
        int id;
        std::memcpy(&id, native + 8, sizeof id);
        found.emplace_back(id, object);
    }
    if (!gone.empty()) {
        std::lock_guard guard(lock);
        auto &all = kind.handles;
        all.erase(std::remove_if(all.begin(), all.end(), [](uint32_t h) { return std::find(gone.begin(), gone.end(), h) != gone.end(); }), all.end());
    }
    for (uint32_t handle : gone) il2cpp_gchandle_free(handle);
    const auto leave = [&] { kind.off.store(true); it->second = -1; };
    if (handles.size() > Limit) { leave(); return nullptr; }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());

    const ULONGLONG now = GetTickCount64();
    if (now < kind.learned || now >= kind.check) {
        const bool learning = now < kind.learned || !kind.check;
        kind.check = now + Checking;
        const P real = engine("UnityEngine.Object::FindObjectsOfType", type);
        if (!real) { leave(); return nullptr; }
        const size_t n = il2cpp_array_length(real);
        size_t here = 0;
        for (size_t i = 0; i < n; ++i) {
            const P object = item(real, i);
            if (std::any_of(found.begin(), found.end(), [&](const auto &f) { return f.second == object; })) ++here;
            else if (learning) note(unsigned(it->second), object);
        }
        if (here != found.size() || (!learning && here != n)) {
            std::fprintf(stderr, "Scene search: Unity answers for %s from now on (%zu found, %zu known, %zu the same)\n", il2cpp_class_get_name(kind.klass), n, found.size(), here);
            leave();
        }
        return real;
    }
    const P result = il2cpp_array_new(kind.klass, found.size());
    if (!result) return nullptr;
    for (size_t i = 0; i < found.size(); ++i) il2cpp_gc_wbarrier_set_field(result, static_cast<P *>(result) + 4 + i, found[i].second);
    return result;
}
}
extern "C" __declspec(dllexport) P FindKnownObjects(P type) { return type ? known_objects::search(type) : nullptr; }
