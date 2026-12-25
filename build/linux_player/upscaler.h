#pragma once

// Fsr31.so is loaded on every GPU launch, also with the upscaler off, so that
// a save of the Display page can turn it on while the game runs. Keep Vulkan,
// NGX and the shader library out of GameAssembly's dependencies.
struct LinuxUpscaler {
    void (*beforeCull)(void *);
    const void *(*texture)(void *, int, const void *);
    const void *(*blit)(void *, const void *);
    void *(*draw)(void *, void *);
    void (*execute)(void *);
    int (*stats)(int *size, char *name, int length); // the size drawn at and the upscaler running, or 0
    int (*configure)(unsigned long long settings);   // Display's upscaling settings (fsr31-live.h); 1 when understood
};
using BindUpscaler = const LinuxUpscaler *(*)(void *assembly);
