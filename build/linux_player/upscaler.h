#pragma once

// Fsr31.so is loaded only on a GPU launch with an upscaler selected. Keep
// Vulkan, NGX and the shader library out of GameAssembly's dependencies.
struct LinuxUpscaler {
    void (*beforeCull)(void *);
    const void *(*texture)(void *, int, const void *);
    const void *(*blit)(void *, const void *);
    void *(*draw)(void *, void *);
    void (*execute)(void *);
    int (*stats)(int *size, char *name, int length); // the size drawn at and the upscaler running, or 0
};
using BindUpscaler = const LinuxUpscaler *(*)(void *assembly);
