// SysV guest calls pass State, PC and Memory in RDI, RSI and RDX. A cold
// entry stub adds its index in ECX. Once loaded, it jumps straight to code.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef void *(*Entry)(void *, uint64_t, void *);
typedef struct { uint64_t pc; Entry entry; } Trace;
typedef struct { uint64_t index; Entry entry; } Binding;
typedef struct {
    uint64_t generation, id, count, imports;
    uint64_t *filter;
    Binding entries[];
} Module;
extern const Trace linux_game_traces[];
extern const size_t linux_game_trace_count;
extern uint64_t __bunker_guest_override_filter[1024];
extern Entry linux_slots[];
extern const Entry linux_helpers[];
extern const uint64_t linux_helper_count, linux_generation;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void fail(unsigned id, const char *why) {
    fprintf(stderr, "Offline Linux module %u: %s. See background-compiler.log\n", id, why);
    abort();
}

static int64_t millis(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static void load_module(unsigned id, unsigned index) {
    Dl_info info;
    if (!dladdr(linux_game_traces, &info)) fail(id, "missing runtime location");
    const char *slash = strrchr(info.dli_fname, '/');
    if (!slash || slash-info.dli_fname > PATH_MAX-100) fail(id, "invalid runtime location");
    char dir[PATH_MAX], path[PATH_MAX+48], request[PATH_MAX+48], failed[PATH_MAX+48];
    snprintf(dir, sizeof(dir), "%.*s/compiled", (int)(slash-info.dli_fname), info.dli_fname);
    snprintf(path, sizeof(path), "%s/%u.so", dir, id);
    int64_t start = millis();
    if (access(path, R_OK)) {
        snprintf(request, sizeof(request), "%s/need-%u", dir, id);
        snprintf(failed, sizeof(failed), "%s/failed", dir);
        int fd = open(request, O_CREAT|O_WRONLY|O_CLOEXEC|O_NOFOLLOW, 0600);
        if (fd < 0) fail(id, "could not request module");
        close(fd);
        while (access(path, R_OK)) {
            if (errno != ENOENT || !access(failed, F_OK) || millis()-start > 1200000)
                fail(id, "compilation failed or timed out");
            usleep(15000);
        }
        fprintf(stderr, "Linux module %u wait-ms %" PRId64 "\n", id, millis()-start);
    }
    void *lib = dlopen(path, RTLD_NOW|RTLD_LOCAL);
    if (!lib) fail(id, dlerror());
    Module *m = dlsym(lib, "staged_module");
    if (!m || m->generation != linux_generation || m->id != id ||
        !m->count || m->count > 512 || m->imports > linux_game_trace_count + linux_helper_count)
        fail(id, "incompatible module");
    // AddGuestOverride freezes the filter before guest execution. Lifted code
    // reads this table via PC-relative loads, so each DSO needs its own copy.
    memcpy(m->filter, __bunker_guest_override_filter, sizeof(__bunker_guest_override_filter));
    Binding *imports = m->entries + m->count;
    for (size_t i=0; i<m->imports; i++) {
        uint64_t j = imports[i].index;
        if (j >= linux_game_trace_count + linux_helper_count) fail(id, "bad import");
        imports[i].entry = j < linux_game_trace_count ? linux_game_traces[j].entry :
                           linux_helpers[j-linux_game_trace_count];
    }
    for (size_t i=0; i<m->count; i++) {
        uint64_t j = m->entries[i].index;
        if (j >= linux_game_trace_count || j/512 != id || !m->entries[i].entry)
            fail(id, "bad export");
        __atomic_store_n(&linux_slots[j], m->entries[i].entry, __ATOMIC_RELEASE);
    }
    if (!__atomic_load_n(&linux_slots[index], __ATOMIC_ACQUIRE)) fail(id, "missing entry");
    fprintf(stderr, "Linux module %u ready-ms %" PRId64 "\n", id, millis()-start);
}

void *linux_resolve(void *state, uint64_t pc, void *memory, unsigned index) {
    if (index >= linux_game_trace_count) fail(0, "bad trace index");
    pthread_mutex_lock(&lock);
    Entry entry = __atomic_load_n(&linux_slots[index], __ATOMIC_ACQUIRE);
    if (entry == (Entry)linux_resolve) {
        load_module(index/512, index);
        entry = __atomic_load_n(&linux_slots[index], __ATOMIC_ACQUIRE);
        if (entry == (Entry)linux_resolve) fail(index/512, "missing trace");
    }
    pthread_mutex_unlock(&lock);
    return entry(state, pc, memory);
}
