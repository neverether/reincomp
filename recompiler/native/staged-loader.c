// The startup DLL owns all mutable host state. Deferred modules have no CRT
// or entry point. Populate their import slots before publishing any address.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>

typedef void *(*Trace)(void *, uint64_t, void *);
typedef struct { Trace entry; uint32_t module, pc; } Slot;
typedef struct { Trace entry; uint32_t index, reserved; } Import;
typedef struct {
    uint64_t generation;
    uint32_t id, first, count, imports;
    Trace entries[];
} Module;

extern struct {
    uint64_t generation;
    uint32_t count, first;
    Slot slots[];
} staged_directory;
extern char staged_thunks[];
static SRWLOCK lock = SRWLOCK_INIT;

static void record(unsigned id, const char *event, unsigned value) {
    char line[180];
    DWORD written, n = wsprintfA(line, "%lu module %u %s %u\r\n", GetTickCount(), id, event, value);
    HANDLE log = CreateFileW(L"module-times.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log != INVALID_HANDLE_VALUE) {
        WriteFile(log, line, n, &written, NULL);
        CloseHandle(log);
    }
}

static void fail(unsigned module, const char *reason) {
    record(module, reason, GetLastError());
    MessageBoxW(NULL, L"Could not prepare a local game module. Restart the EXE to resume compilation. "
                L"See background-compiler.log for details.", L"Local compiler", MB_OK | MB_ICONERROR);
    TerminateProcess(GetCurrentProcess(), 1);
    abort();
}

static Module *load(unsigned id) {
    wchar_t file[1024], request[1024], failed[1024];
    HMODULE self;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&load, &self)) fail(id, "runtime handle");
    DWORD n = GetModuleFileNameW(self, file, 920);
    if (!n || n >= 920) fail(id, "runtime location");
    while (n && file[n-1] != L'\\') --n;
    if (!n) fail(id, "runtime folder");
    uint64_t gen = staged_directory.generation;
    n += wsprintfW(file + n, L"compiled-%08x%08x\\", (unsigned)(gen >> 32), (unsigned)gen);
    CreateDirectoryW(file, NULL);
    lstrcpyW(request, file);
    lstrcpyW(failed, file);
    wsprintfW(file + n, L"%u.dll", id);
    if (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) {
        ULONGLONG start = GetTickCount64();
        wsprintfW(request + n, L"%u.need", id);
        lstrcpyW(failed + n, L"failed");
        HANDLE notify = CreateFileW(request, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                    NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (notify == INVALID_HANDLE_VALUE) fail(id, "request");
        CloseHandle(notify);
        do {
            if (GetTickCount64() - start > 20 * 60 * 1000 ||
                GetFileAttributesW(failed) != INVALID_FILE_ATTRIBUTES) fail(id, "build");
            Sleep(15);
        } while (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES);
        record(id, "wait-ms", (DWORD)(GetTickCount64()-start));
    }
    HMODULE handle = LoadLibraryExW(file, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!handle) fail(id, "load");
    Module *module = (Module *)GetProcAddress(handle, "staged_module");
    if (!module || module->id != id || module->generation != gen ||
        module->first < staged_directory.first || module->first >= staged_directory.count ||
        !module->count || module->count > staged_directory.count - module->first ||
        module->imports > staged_directory.count) fail(id, "incompatible module");
    return module;
}

// The generated x64 tail jumps pass their directory index in R9D. All original
// trace arguments (RCX, RDX and R8) retain their Windows ABI locations.
void *staged_lookup(void *state, uint64_t pc, void *memory, unsigned index) {
    AcquireSRWLockExclusive(&lock);
    Slot *slots = staged_directory.slots;
    if (index < staged_directory.first || index >= staged_directory.count) fail(0, "index");
    unsigned id = slots[index].module;
    if (slots[index].entry == (Trace)staged_lookup) {
        DWORD start = GetTickCount();
        Module *m = load(id);
        if (index < m->first || index >= m->first + m->count) fail(id, "entry range");
        Import *imports = (Import *)(m->entries + m->count);
        for (unsigned i = 0; i < m->imports; ++i) {
            unsigned j = imports[i].index;
            if (j >= staged_directory.count) fail(id, "import");
            Trace target = slots[j].entry;
            // Forward references need the destination's index, not our own.
            if (target == (Trace)staged_lookup)
                target = (Trace)(staged_thunks + 12 * (j - staged_directory.first));
            imports[i].entry = target;
        }
        for (unsigned i = 0; i < m->count; ++i) {
            Slot *s = &slots[m->first+i];
            if (s->module != id || !m->entries[i]) fail(id, "export");
            InterlockedExchangePointer((void *volatile *)&s->entry, (void *)m->entries[i]);
        }
        record(id, "ready-ms", GetTickCount()-start);
    }
    Trace call = slots[index].entry;
    ReleaseSRWLockExclusive(&lock);
    return call(state, pc, memory);
}
