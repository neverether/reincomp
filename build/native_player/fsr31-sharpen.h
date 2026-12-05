#pragma once
// Sharpening after NVIDIA DLSS. DLSS no longer sharpens (NVIDIA removed its
// sharpness input), so its output gets the contrast-adaptive sharpening AMD
// FSR applies to its own: robust contrast-adaptive sharpening (RCAS), after
// AMD's FidelityFX FSR 1 (MIT licence). Each pixel moves away from the
// average of its four neighbours by as much as their range allows without
// clipping, so edges gain contrast and flat areas and noise are left alone.
// The player's one Sharpness setting (fsr_sharpness, 0-100) drives both.
//
// The compute shader is sharpenShader below; fsr31-sharpen.spv.h holds its
// SPIR-V, made by build/native_player/sharpen_shader.py. rcas() is the same
// arithmetic on the CPU for tests/dlss-sharpen.cpp.
#include <algorithm>
#include <cmath>

namespace fsr31 {
// FSR's mapping of its sharpness (0-1) to RCAS's strength: 1 sharpens fully,
// each step of 0.5 down halves it. 0 is no pass at all, as in FSR.
inline float rcasStrength(float sharpness) {
    sharpness = std::clamp(sharpness, 0.f, 1.f);
    return sharpness > 0 ? std::exp2(-(2.f - 2.f * sharpness)) : 0.f;
}

// The largest negative lobe RCAS uses, so a pixel never takes more than this
// share of each neighbour: 0.25 - 1/16.
constexpr float rcasLimit = 0.1875f;

struct Rgb { float r, g, b; };

// One pixel: centre e and its neighbours above (b), left (d), right (f) and below (h).
inline Rgb rcas(Rgb b, Rgb d, Rgb e, Rgb f, Rgb h, float strength) {
    auto clamp01 = [](Rgb c) { return Rgb{std::clamp(c.r, 0.f, 1.f), std::clamp(c.g, 0.f, 1.f), std::clamp(c.b, 0.f, 1.f)}; };
    b = clamp01(b); d = clamp01(d); e = clamp01(e); f = clamp01(f); h = clamp01(h);
    auto lobeOf = [](float b, float d, float e, float f, float h) {
        const float mn = std::min(std::min(b, d), std::min(f, h)), mx = std::max(std::max(b, d), std::max(f, h));
        const float hitMin = std::min(mn, e) / std::max(4.f * mx, 1e-6f);
        const float hitMax = (1.f - std::max(mx, e)) / std::min(4.f * mn - 4.f, -1e-6f);
        return std::max(-hitMin, hitMax);
    };
    const float lobe = std::max(-rcasLimit, std::min(std::max({lobeOf(b.r, d.r, e.r, f.r, h.r), lobeOf(b.g, d.g, e.g, f.g, h.g),
                                                               lobeOf(b.b, d.b, e.b, f.b, h.b)}), 0.f)) * strength;
    const float scale = 1.f / (4.f * lobe + 1.f);
    return {(lobe * (b.r + d.r + f.r + h.r) + e.r) * scale, (lobe * (b.g + d.g + f.g + h.g) + e.g) * scale,
            (lobe * (b.b + d.b + f.b + h.b) + e.b) * scale};
}

// The same, one 8x8 group per dispatch tile, reading the DLSS output and
// writing the shared output image. Edges reuse the nearest pixel.
constexpr const char *sharpenShader = R"(#version 450
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0, rgba16f) uniform readonly image2D source;
layout(binding = 1, rgba16f) uniform writeonly image2D target;
layout(push_constant) uniform Sharpen { float strength; } sharpen;
vec3 at(ivec2 p, ivec2 size) { return clamp(imageLoad(source, clamp(p, ivec2(0), size - 1)).rgb, 0., 1.); }
void main() {
    const ivec2 size = imageSize(source), p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, size))) return;
    const vec4 centre = imageLoad(source, p);
    const vec3 b = at(p + ivec2(0, -1), size), d = at(p + ivec2(-1, 0), size), e = clamp(centre.rgb, 0., 1.);
    const vec3 f = at(p + ivec2(1, 0), size), h = at(p + ivec2(0, 1), size);
    const vec3 mn = min(min(b, d), min(f, h)), mx = max(max(b, d), max(f, h));
    const vec3 hitMin = min(mn, e) / max(4. * mx, vec3(1e-6));
    const vec3 hitMax = (1. - max(mx, e)) / min(4. * mn - 4., vec3(-1e-6));
    const vec3 lobes = max(-hitMin, hitMax);
    const float lobe = max(-0.1875, min(max(lobes.r, max(lobes.g, lobes.b)), 0.)) * sharpen.strength;
    imageStore(target, p, vec4((lobe * (b + d + f + h) + e) / (4. * lobe + 1.), centre.a));
}
)";
}
