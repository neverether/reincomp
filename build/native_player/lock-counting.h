#pragma once
// Counts every std::mutex and std::shared_mutex of the runtime in held_locks.
// The runtime is linked with --wrap for each function here (compile_player.py),
// so the locks inside the C++ library are counted too.
#include "../../host/held_locks.h"
#include <pthread.h>
__attribute__((constructor(101))) static void countHeldLocks() {
    const DWORD slot = TlsAlloc();
    if (slot && slot < 64) held_locks::index = slot;
}
// Counted from before the lock is asked for until after it is given back.
#define REINCOMP_TAKES(name, type) extern "C" int __real_##name(type *); \
    extern "C" int __wrap_##name(type *lock) { held_locks::add(1); const int error = __real_##name(lock); if (error) held_locks::add(-1); return error; }
#define REINCOMP_GIVES(name, type) extern "C" int __real_##name(type *); \
    extern "C" int __wrap_##name(type *lock) { const int error = __real_##name(lock); if (!error) held_locks::add(-1); return error; }
REINCOMP_TAKES(pthread_mutex_lock, pthread_mutex_t)
REINCOMP_TAKES(pthread_mutex_trylock, pthread_mutex_t)
REINCOMP_GIVES(pthread_mutex_unlock, pthread_mutex_t)
REINCOMP_TAKES(pthread_rwlock_rdlock, pthread_rwlock_t)
REINCOMP_TAKES(pthread_rwlock_wrlock, pthread_rwlock_t)
REINCOMP_TAKES(pthread_rwlock_tryrdlock, pthread_rwlock_t)
REINCOMP_TAKES(pthread_rwlock_trywrlock, pthread_rwlock_t)
REINCOMP_GIVES(pthread_rwlock_unlock, pthread_rwlock_t)
#undef REINCOMP_TAKES
#undef REINCOMP_GIVES
