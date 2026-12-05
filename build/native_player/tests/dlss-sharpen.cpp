// Sharpening after DLSS (fsr31-sharpen.h): the Sharpness setting's strength
// matches FSR's, flat areas are left alone, edges gain contrast and nothing
// is pushed out of range.
#include "../fsr31-sharpen.h"

#include <cmath>
#include <cstdio>
#include <random>

namespace {
int failed = 0;
void expect(bool ok, const char *what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failed;
    }
}
bool near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }
fsr31::Rgb grey(float v) { return {v, v, v}; }
}

int main() {
    using fsr31::rcas;
    using fsr31::rcasStrength;
    // FSR's mapping: full strength at 100%, halved per 50%, none at 0.
    expect(rcasStrength(0) == 0, "0% does not sharpen");
    expect(near(rcasStrength(1), 1), "100% is full strength");
    expect(near(rcasStrength(.5f), .5f), "50% is half strength");
    expect(near(rcasStrength(.2f), std::exp2(-1.6f)), "the default 20% is FSR's 2^-1.6");
    expect(rcasStrength(-1) == 0 && near(rcasStrength(2), 1), "out-of-range settings are clamped");

    // A flat area stays as it is, at any strength.
    for (float v : {0.f, .1f, .5f, .9f, 1.f}) {
        const auto out = rcas(grey(v), grey(v), grey(v), grey(v), grey(v), 1);
        expect(near(out.r, v) && near(out.g, v) && near(out.b, v), "a flat area is unchanged");
    }

    // Strength 0 is the input.
    const auto same = rcas(grey(.2f), grey(.3f), grey(.6f), grey(.4f), grey(.8f), 0);
    expect(near(same.r, .6f), "no strength, no change");

    // An edge: a light pixel beside a dark one gets lighter, the dark one darker.
    const auto light = rcas(grey(.7f), grey(.2f), grey(.7f), grey(.7f), grey(.7f), 1);
    const auto dark = rcas(grey(.2f), grey(.2f), grey(.2f), grey(.7f), grey(.2f), 1);
    expect(light.r > .7f, "the light side of an edge gets lighter");
    expect(dark.r < .2f, "the dark side of an edge gets darker");
    // Stronger is sharper.
    const auto softer = rcas(grey(.7f), grey(.2f), grey(.7f), grey(.7f), grey(.7f), rcasStrength(.2f));
    expect(softer.r > .7f && softer.r < light.r, "the default strength sharpens less than full");

    // Any neighbourhood: the result stays in 0-1 and never moves towards the
    // neighbours' average (sharpening, never blurring).
    std::mt19937 random(7);
    std::uniform_real_distribution<float> value(0, 1);
    for (int i = 0; i < 100000; ++i) {
        fsr31::Rgb p[5];
        for (auto& c : p) c = {value(random), value(random), value(random)};
        const float strength = value(random);
        const auto out = rcas(p[0], p[1], p[2], p[3], p[4], strength);
        bool ok = true;
        for (int k = 0; k < 3; ++k) {
            const auto channel = [k](const fsr31::Rgb& c) { return k == 0 ? c.r : k == 1 ? c.g : c.b; };
            const float o = channel(out), e = channel(p[2]);
            const float average = (channel(p[0]) + channel(p[1]) + channel(p[3]) + channel(p[4])) / 4;
            ok = ok && o >= -1e-5f && o <= 1 + 1e-5f && std::fabs(o - average) >= std::fabs(e - average) - 1e-5f;
        }
        if (!ok) {
            expect(false, "sharpening stays in range and away from the neighbours' average");
            break;
        }
    }
    if (!failed) std::printf("dlss-sharpen: all cases pass\n");
    return failed != 0;
}
