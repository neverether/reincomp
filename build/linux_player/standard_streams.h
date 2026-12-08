#pragma once
// Bionic's legacy __sF: three opaque 152-byte FILE objects (stdin, stdout,
// stderr). The game writes to stdout and stderr only through them; it has no
// fopen of its own on Linux, so no other FILE reaches these calls. Their text
// goes to the player's own stdout and stderr (the player log), as on Windows
// (host/filesystem.cpp).
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <unistd.h>

namespace standard_streams {
constexpr size_t fileSize = 152;

// The descriptor for a guest FILE pointer into the __sF block at base: 1 or 2,
// or -1 (stdin, or not one of the three).
inline int descriptor(uintptr_t base, uintptr_t stream) {
    if (stream < base || stream >= base + 3 * fileSize || (stream - base) % fileSize) return -1;
    const auto index = int((stream - base) / fileSize);
    return index == 0 ? -1 : index;
}

// Writes all of text; the count written, which is short only on an error (errno set).
inline size_t write(int fd, std::string_view text) {
    size_t done = 0;
    while (done < text.size()) {
        const auto n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0) { if (errno == EINTR) continue; break; }
        done += size_t(n);
    }
    return done;
}

// fputc, fwrite and fflush as Bionic defines them, for __sF's stdout and stderr.
// Anything else fails with EBADF, reported through error.
struct Calls {
    uintptr_t base;
    void (*error)(int);
    int fputc(int c, uintptr_t stream) const {
        const int fd = descriptor(base, stream);
        if (fd < 0) { error(EBADF); return EOF; }
        const char byte = char(c);
        if (write(fd, {&byte, 1}) != 1) { error(errno); return EOF; }
        return (unsigned char)byte;
    }
    size_t fwrite(const void *data, size_t size, size_t count, uintptr_t stream) const {
        const int fd = descriptor(base, stream);
        if (fd < 0) { error(EBADF); return 0; }
        if (!size || !count) return 0;
        if (count > SIZE_MAX / size) { error(EOVERFLOW); return 0; }
        const auto done = write(fd, {static_cast<const char *>(data), size * count});
        if (done != size * count) error(errno);
        return done / size;
    }
    int fflush(uintptr_t stream) const {
        // Unbuffered: every write above is already on its descriptor. fflush(NULL) flushes all streams.
        if (stream && descriptor(base, stream) < 0) { error(EBADF); return EOF; }
        return 0;
    }
};
}
