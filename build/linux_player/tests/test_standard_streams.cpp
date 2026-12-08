// The Linux player's fputc, fwrite, fflush and stream writer for Bionic's __sF
// (standard_streams.h): libc++abi's abort_message line reaches stderr, and any
// other stream fails with EBADF instead of the player aborting on the import.
//   tests/run.sh BUNKER    (Linux)
#include "../standard_streams.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <string>
#include <unistd.h>

static int lastError;
int main() {
    alignas(8) std::array<char, 3 * standard_streams::fileSize> sF{};
    const auto base = uintptr_t(sF.data());
    const uintptr_t in = base, out = base + 152, err = base + 304;
    assert(standard_streams::descriptor(base, in) == -1);
    assert(standard_streams::descriptor(base, out) == 1);
    assert(standard_streams::descriptor(base, err) == 2);
    assert(standard_streams::descriptor(base, err + 8) == -1 && standard_streams::descriptor(base, base + 456) == -1);

    int fds[2];
    assert(pipe(fds) == 0);
    const int saved = dup(2);
    assert(dup2(fds[1], 2) == 2);
    const standard_streams::Calls calls{base, [](int e) { lastError = e; }};
    // abort_message: vfprintf(stderr, ...) through the stream writer, then fputc('\n', stderr).
    const std::string line = "terminating with uncaught exception of type X: y";
    assert(standard_streams::write(standard_streams::descriptor(base, err), line) == line.size());
    assert(calls.fputc('\n', err) == '\n');
    assert(calls.fwrite("ab", 1, 2, err) == 2);
    assert(calls.fflush(err) == 0 && calls.fflush(0) == 0);
    dup2(saved, 2);
    close(fds[1]);
    char buffer[128] = {};
    const auto n = read(fds[0], buffer, sizeof buffer - 1);
    assert(std::string(buffer, n) == line + "\nab");

    assert(calls.fputc('x', in) == EOF && lastError == EBADF);
    lastError = 0;
    assert(calls.fwrite("x", 1, 1, base + 1000) == 0 && lastError == EBADF);
    lastError = 0;
    assert(calls.fflush(in) == EOF && lastError == EBADF);
    std::printf("PASS standard streams: stdout and stderr take fputc, fwrite and fflush; other streams fail with EBADF\n");
}
