#pragma once
#include <array>
#include <memory>
#include <unordered_map>

// An Animator reports OnDidApplyAnimationProperties to every picture it drives on every frame,
// and Unity's pictures answer by setting their material and building their mesh again. In the
// menus these are glows whose colour changes and nothing else: the material does not read the
// colour, so such a report only asks for the mesh. One whose fields are all as they were asks
// for nothing. A picture with a material of its own is always passed on: an animation can drive
// that material directly.
namespace animated_ui {
static std::atomic<P> image{}, graphic{};
static size_t material, dirty[2], color, materialCallback;
static void prepare() {
    if (image.load(std::memory_order_relaxed)) return;
    size_t count = 0;
    const auto assemblies = static_cast<P *>(il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count));
    for (size_t i = 0; i < count; ++i) {
        const P from = il2cpp_assembly_get_image(assemblies[i]);
        const P base = il2cpp_class_from_name(from, "UnityEngine.UI", "Graphic"), picture = il2cpp_class_from_name(from, "UnityEngine.UI", "Image");
        if (!base || !picture) continue;
        const auto at = [&](const char *name, size_t &offset) {
            const P field = il2cpp_class_get_field_from_name(base, name);
            if (field) offset = il2cpp_field_get_offset(field);
            return field != nullptr;
        };
        const P a = il2cpp_class_get_method_from_name(base, "OnDidApplyAnimationProperties", 0), b = il2cpp_class_get_method_from_name(picture, "OnDidApplyAnimationProperties", 0);
        if (!a || !b || !at("m_Material", material) || !at("m_VertsDirty", dirty[0]) || !at("m_MaterialDirty", dirty[1]) || !at("m_Color", color) || !at("m_OnDirtyMaterialCallback", materialCallback)) {
            bunkerLog("Animated pictures: could not resolve the original picture");
            return;
        }
        graphic.store(a, std::memory_order_release);
        image.store(b, std::memory_order_release);
        return;
    }
}

struct Shape { size_t size = 0; P mesh = nullptr; }; // of a class: its objects' size, its own SetVerticesDirty
struct Seen { size_t size = 0; std::array<unsigned char, 1024> bytes; };
// The method to run in place of the reported one; null for none. Unity's main thread only.
static P method(P method, P object) {
    if (!object || !method || (method != image.load(std::memory_order_relaxed) && method != graphic.load(std::memory_order_relaxed))) return method;
    static std::unordered_map<P, std::unique_ptr<Seen>> all;
    static std::unordered_map<P, Shape> shapes;
    const auto from = static_cast<const unsigned char *>(object);
    P own, callback, klass;
    std::memcpy(&own, from + material, sizeof own);
    std::memcpy(&callback, from + materialCallback, sizeof callback);
    std::memcpy(&klass, from, sizeof klass);
    if (own || callback) return method;
    auto &shape = shapes[klass];
    if (!shape.size) shape = {size_t(il2cpp_class_instance_size(klass)), il2cpp_class_get_method_from_name(klass, "SetVerticesDirty", 0)};
    const size_t size = shape.size;
    if (size > sizeof(Seen::bytes) || size <= color + 16) return method;
    if (all.size() > 8192) all.clear();
    auto &seen = all[object];
    if (!seen) seen = std::make_unique<Seen>();
    // The whole object, with its class and its native part, but without its lock and its own notes
    // that something is to be done.
    unsigned char now[sizeof(Seen::bytes)];
    std::memcpy(now, from, size);
    std::memset(now + 8, 0, 8);
    now[dirty[0]] = now[dirty[1]] = 0;
    auto &old = seen->bytes;
    const bool known = seen->size == size && !std::memcmp(now, old.data(), color) && !std::memcmp(now + color + 16, old.data() + color + 16, size - color - 16);
    if (known && !std::memcmp(now + color, old.data() + color, 16)) return nullptr;
    seen->size = size;
    std::memcpy(old.data(), now, size);
    return known && shape.mesh ? shape.mesh : method;
}
}
