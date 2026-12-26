#pragma once
#include <cctype>
#include <cstdlib>

// desktop_bundles.py stores converted textures block-compressed, or as RGBA32
// with REINCOMP_TEXTURES=rgba32. Each mode has its own cache directory, and
// the native loaders must name the one the converter writes.
namespace texture_cache {
inline bool rgba32() {
    static const bool value = [] {
        const char *mode = std::getenv("REINCOMP_TEXTURES"), *expected = "rgba32";
        if (!mode) return false;
        while (*mode && std::isspace(static_cast<unsigned char>(*mode))) ++mode;
        for (; *expected; ++mode, ++expected)
            if (std::tolower(static_cast<unsigned char>(*mode)) != *expected) return false;
        while (*mode && std::isspace(static_cast<unsigned char>(*mode))) ++mode;
        return !*mode;
    }();
    return value;
}
inline const char *windowsDirectory() { return rgba32() ? "desktop-bundles-v2" : "desktop-bundles-v3"; }
inline const char *linuxDirectory() { return rgba32() ? "linux-bundles-v1" : "linux-bundles-v2"; }
}
