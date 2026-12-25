// Runs each function of two builds of a shard from the same random State and
// memory, and compares everything the rest of the program could see: calls
// and jumps with the registers their targets read, polls, returns, memory.
//
//   compare-shards A.so B.so PROGRAM FUNCTIONS SEEDS
//
// A is the ordinary compile, B tune's. Both are Linux builds of the same
// code, linked with the stubs compare_shards.py writes. PROGRAM is the summary
// B was made with, FUNCTIONS a file of guest addresses. Exits with 1 on a
// difference.
#include "../registers.h"
#include <asm/prctl.h>
#include <csetjmp>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <unistd.h>
#include <unordered_map>

using registers::Set;
using Lifted = void *(*)(void *state, uint64_t pc, void *memory);

// Registers a caller may leave behind for a callee, and a callee for its caller.
constexpr Set kLostAtCall = registers::kAll & ~registers::kArguments, kLostAtReturn = registers::kAll & ~registers::kResult;
constexpr unsigned kPc = 1056, kSp = 1040, kLink = registers::kX0 + 16 * 30;

// runtime.cpp's GuestCallFrame and ExecutionContext, as far as lifted code reads them.
struct Frame { Frame *previous; uint64_t pc, sp, root; };
struct Context {
  Frame *calls;
  const uint8_t *terminal;
  uint64_t transfer[4];
  uint8_t protocol, unused[7];
  void *poll;
  void *state;
  uint64_t *slots;
};
static_assert(offsetof(Context, protocol) == 48 && offsetof(Context, slots) == 72);
struct PollView { const uint64_t *requests; uint64_t seen; };

enum Kind { Poll, Call, Indirect, Jump, IndirectJump, Finish, Trap, Return };
struct Event {
  int kind;
  uint64_t target, seen;
  bool operator==(const Event &other) const { return kind == other.kind && target == other.target && seen == other.seen; }
};

static registers::Program program;
alignas(64) static uint8_t state[1216];
static uint64_t seed;
static Context context;
static Frame root;
static uint8_t terminal;
static std::vector<Event> events;
static std::map<uint64_t, void *> pages;
static std::vector<uint64_t> slots(1 << 20);
static bool useSlots;
static uint64_t anchor, trampoline;
static sigjmp_buf out;
static const char *ending;
static int polls, calls;

static uint64_t mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ x >> 30) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ x >> 27) * 0x94d049bb133111ebull;
  return x ^ x >> 31;
}
// Pointers, small numbers, flags and noise: values that reach many branches.
static uint64_t value(uint64_t r) {
  switch (r & 7) {
    case 0: case 1: case 2: case 3: return 0x1000000000ull + (mix(r) & 0x3ffff8);
    case 4: return mix(r) & 15;
    case 5: return mix(r) & 1;
    case 6: return uint32_t(mix(r));
    default: return mix(r);
  }
}
static uint64_t number(uint64_t r) {
  const double wide = double(int64_t(mix(r) % 2001) - 1000) / 8;
  const float narrow[2] = {float(wide), float(wide / 3)};
  uint64_t bits;
  std::memcpy(&bits, r & 8 ? static_cast<const void *>(&wide) : narrow, 8);
  return bits;
}
static uint64_t word(unsigned offset) { uint64_t v; std::memcpy(&v, state + offset, 8); return v; }
static void setWord(unsigned offset, uint64_t v) { std::memcpy(state + offset, &v, 8); }

// Registers as a callee leaves them, or, with `all`, as a function finds them.
static void fill(uint64_t r, bool all) {
  for (unsigned i = 0; i < 31; ++i) if (all || i < 19) setWord(registers::kX0 + 16 * i, value(mix(r + i)));
  for (unsigned i = 0; i < 32; ++i) if (all || i < 8 || i >= 16)
    for (unsigned k = 0; k < 2; ++k) setWord(registers::kV0 + 16 * i + 8 * k, number(mix(r + 100 + 2 * i + k)));
  for (unsigned i = 0; i < 4; ++i) state[registers::kFlags + 2 * i] = mix(r + 200 + i) & 1;
}
// The State without the registers in `ignored`.
static uint64_t seen(Set ignored) {
  uint8_t copy[1200];
  std::memcpy(copy, state, sizeof copy);
  for (unsigned bit = 0; bit < registers::kCount; ++bit)
    if (ignored >> bit & 1) std::memset(copy + registers::slotOf(bit).offset, 0, registers::slotOf(bit).size);
  uint64_t hash = 1;
  for (unsigned i = 0; i < sizeof copy; i += 8) { uint64_t v; std::memcpy(&v, copy + i, 8); hash = mix(hash ^ v); }
  return hash;
}
[[noreturn]] static void stop(const char *how) { ending = how; siglongjmp(out, 1); }

// A function outside the shard: its results depend on all it could see, so a
// difference shows in everything after it. Some leave a transfer behind, some
// return to the wrong address. A leaf can do neither.
static void behave(uint64_t hash, uint64_t back, bool leaf) {
  if (++calls > 60) stop("budget");
  fill(mix(hash ^ seed), false);
  setWord(kPc, back);
  if (leaf) return;
  const auto chance = mix(hash ^ seed ^ 77) % 24;
  if (chance == 0) context.transfer[0] = 1;
  else if (chance == 1) state[kPc] ^= 4;
}
static bool returnedAsAsked(uint64_t pc, uint64_t sp) { return !uint8_t(context.transfer[0]) && word(kPc) == pc && word(kSp) == sp; }
// A stub cannot tell a call from a jump inside a called function, so it allows either.
static Set lost(const registers::Use &use) { return (kLostAtCall & ~use.call) | (kLostAtCall & ~use.jump); }

extern "C" {
uint32_t test_poll_requested() {
  if (++polls > 4000) stop("budget");
  return 1;
}
void test_poll_slow(void *, uint64_t trace, uint64_t ordinal, uint64_t) {
  // tune takes the poll out of leaves, where no loop can need it.
  if (!program.of(trace).leaf) events.push_back({Poll, trace << 8 | ordinal, seen(registers::kAll)});
}
uint32_t test_transfer_pending(void *) { return uint8_t(context.transfer[0]) | terminal; }
void *test_call_finish(void *, void *memory, Frame *frame) {
  events.push_back({Finish, frame->pc, frame->sp});
  return memory;
}
void *test_call(void *, uint64_t target, void *memory, uint64_t expected, uint64_t sp, void *direct) {
  const auto use = program.of(target);
  const auto hash = seen(direct ? lost(use) : kLostAtCall);
  events.push_back({direct ? Call : Indirect, target, hash});
  if (!direct && useSlots) slots[((target >> 2) * 0x9E3779B97F4A7C15ull) >> 44] = (trampoline - anchor + 0x80000000ull) << 32 | uint32_t(target + 2);
  behave(hash, expected, direct && use.leaf);
  if (!returnedAsAsked(expected, sp)) events.push_back({Finish, expected, sp});
  return memory;
}
// A guest function of another shard, entered directly.
void *test_other_shard(void *, uint64_t pc, void *memory) {
  const auto use = program.of(pc);
  if (!use.leaf && context.calls == &root) {
    events.push_back({Jump, pc, seen(kLostAtCall & ~use.jump)});
    stop("jump");
  }
  const auto hash = seen(lost(use));
  events.push_back({Call, pc, hash});
  behave(hash, word(kLink), use.leaf);
  return memory;
}
// An address from a register, through the runtime or through a slot.
void *test_indirect(void *, uint64_t pc, void *memory) {
  if (context.calls == &root) {
    events.push_back({IndirectJump, pc, seen(0)});
    stop("jump");
  }
  const auto hash = seen(kLostAtCall);
  events.push_back({Indirect, pc, hash});
  behave(hash, word(kLink), false);
  return memory;
}
void *test_jump(void *s, uint64_t pc, void *memory) {
  if (useSlots) slots[((pc >> 2) * 0x9E3779B97F4A7C15ull) >> 44] = (trampoline - anchor + 0x80000000ull) << 32 | uint32_t(pc + 2);
  return test_indirect(s, pc, memory);
}
// A trap, or an instruction the runtime carries out itself: it needs the whole State.
void *test_error(void *, uint64_t pc, void *) {
  events.push_back({Trap, pc, seen(0)});
  stop("trap");
}
void *test_sync_hyper_call(void *, void *, uint32_t what) {
  events.push_back({Trap, what, seen(0)});
  stop("trap");
}
void test_unsupported() { stop("unsupported"); }

// Memory, and the exclusive access of this one thread.
#define WRITE(name, type) \
void *test_write_memory_##name(void *memory, uint64_t address, type v) { *reinterpret_cast<type *>(address) = v; return memory; }
WRITE(8, uint8_t) WRITE(16, uint16_t) WRITE(32, uint32_t) WRITE(64, uint64_t) WRITE(f32, float) WRITE(f64, double)
#undef WRITE
#define NOTHING(name) void *test_##name(void *memory) { return memory; }
NOTHING(barrier_load_load) NOTHING(barrier_load_store) NOTHING(barrier_store_load) NOTHING(barrier_store_store)
NOTHING(atomic_begin) NOTHING(atomic_end)
#undef NOTHING
static uint64_t reserved;
uint64_t test_aarch64_load_exclusive(void *, uint64_t address, uint64_t size, uint64_t) {
  uint64_t v = 0;
  std::memcpy(&v, reinterpret_cast<void *>(address), size);
  reserved = address;
  return v;
}
uint32_t test_aarch64_store_exclusive(void *, uint64_t address, uint64_t v, uint64_t size, uint64_t) {
  const bool stored = reserved == address;
  if (stored) std::memcpy(reinterpret_cast<void *>(address), &v, size);
  reserved = 0;
  return !stored;
}
void test_aarch64_clear_exclusive(void *) { reserved = 0; }
void test_aarch64_load_exclusive_pair(void *, uint64_t address, uint64_t size, uint64_t, uint64_t *first, uint64_t *second) {
  *first = *second = 0;
  std::memcpy(first, reinterpret_cast<void *>(address), size);
  std::memcpy(second, reinterpret_cast<void *>(address + size), size);
  reserved = address;
}
uint32_t test_aarch64_store_exclusive_pair(void *, uint64_t address, uint64_t first, uint64_t second, uint64_t size, uint64_t) {
  const bool stored = reserved == address;
  if (stored) {
    std::memcpy(reinterpret_cast<void *>(address), &first, size);
    std::memcpy(reinterpret_cast<void *>(address + size), &second, size);
  }
  reserved = 0;
  return !stored;
}
}

// Guest memory comes into being where it is used, with contents that depend on address and seed alone.
static void onSignal(int signal, siginfo_t *info, void *) {
  if (signal != SIGSEGV && signal != SIGBUS) stop(signal == SIGALRM ? "timeout" : "signal");
  const uint64_t page = reinterpret_cast<uint64_t>(info->si_addr) & ~4095ull;
  if (page < 0x10000 || page >= 1ull << 46 || pages.count(page) || pages.size() > 3000) stop("wild");
  auto *wanted = reinterpret_cast<void *>(page);
  if (mmap(wanted, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != wanted) stop("wild");
  for (uint64_t at = page; at < page + 4096; at += 8) *reinterpret_cast<uint64_t *>(at) = value(mix(seed ^ at));
  pages[page] = wanted;
}

struct Result {
  std::string ending;
  std::vector<Event> events;
  uint64_t memory;
  std::vector<uint8_t> state;
  bool complete() const { return ending == "returned" || ending == "jump" || ending == "trap" || ending == "budget"; }
};

static Result run(void *function, uint64_t pc, uint64_t from) {
  seed = from;
  std::memset(state, 0, sizeof state);
  fill(seed, true);
  constexpr uint64_t sp = 0x1000200000ull;
  setWord(kSp, sp);
  setWord(kPc, pc);
  static const uint64_t requests = 1;
  static PollView view{&requests, 0};  // always something to deliver
  static uint8_t block[4096];
  context = {};
  root = {nullptr, 0, sp, 1};
  context.calls = &root;
  context.terminal = &terminal;
  context.state = state;
  context.slots = slots.data();
  auto *running = &context;
  auto *polling = &view;
  std::memcpy(block + 0x100, &running, 8);  // __bunker_exec_tls_offset
  std::memcpy(block + 0x108, &polling, 8);  // __bunker_poll_tls_offset
  syscall(SYS_arch_prctl, ARCH_SET_GS, block);
  events.clear();
  pages.clear();
  polls = calls = 0;
  reserved = 0;
  ending = "returned";
  itimerval limit{{0, 0}, {0, 400000}};
  setitimer(ITIMER_REAL, &limit, nullptr);
  if (!sigsetjmp(out, 1)) {
    reinterpret_cast<Lifted>(function)(state, pc, reinterpret_cast<void *>(0x5555));
    // Leaving because a callee asked for it keeps every register, a return only those its callers read.
    events.push_back({Return, 0, seen(uint8_t(context.transfer[0]) ? 0 : kLostAtReturn & ~program.of(pc).after)});
  }
  limit = {};
  setitimer(ITIMER_REAL, &limit, nullptr);
  Result result{ending, events, 1, {state, state + 1200}};
  for (auto &[page, memory] : pages) {
    uint64_t hash = page;
    bool written = false;
    for (uint64_t at = page; at < page + 4096; at += 8) {
      const auto now = *reinterpret_cast<uint64_t *>(at);
      written |= now != value(mix(seed ^ at));
      hash = mix(hash ^ now);
    }
    if (written) result.memory = mix(result.memory ^ hash);
    munmap(memory, 4096);
  }
  return result;
}

int main(int argc, char **argv) {
  if (argc != 6 || !program.load(argv[3])) { std::puts("compare-shards A.so B.so PROGRAM FUNCTIONS SEEDS"); return 2; }
  void *builds[2] = {dlopen(argv[1], RTLD_NOW | RTLD_LOCAL), dlopen(argv[2], RTLD_NOW | RTLD_LOCAL)};
  if (!builds[0] || !builds[1]) { std::puts(dlerror()); return 2; }
  anchor = reinterpret_cast<uint64_t>(dlsym(builds[1], "test_anchor"));
  trampoline = reinterpret_cast<uint64_t>(dlsym(builds[1], "test_trampoline"));
  struct sigaction action {};
  action.sa_sigaction = onSignal;
  action.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
  stack_t stack{};
  stack.ss_sp = std::malloc(1 << 18);
  stack.ss_size = 1 << 18;
  sigaltstack(&stack, nullptr);
  for (int signal : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGALRM}) sigaction(signal, &action, nullptr);
  std::ifstream list(argv[4]);
  const int seeds = std::atoi(argv[5]);
  std::map<std::string, int> endings;
  int functions = 0, complete = 0, differences = 0;
  size_t compared = 0;
  for (std::string line; std::getline(list, line);) {
    const uint64_t pc = std::strtoull(line.c_str(), nullptr, 16);
    const auto name = "sub_" + line;
    void *ordinary = dlsym(builds[0], name.c_str()), *tuned = dlsym(builds[1], name.c_str());
    if (!ordinary || !tuned) { std::printf("%s is not in both builds\n", name.c_str()); return 2; }
    ++functions;
    bool any = false;
    for (int s = 1; s <= seeds; ++s) {
      useSlots = false;
      std::fill(slots.begin(), slots.end(), 0);
      const auto expected = run(ordinary, pc, mix(pc * 31 + s));
      // Twice: the first run finds no indirect target in the slots, the second all of them.
      for (int round = 0; round < 2; ++round) {
        useSlots = true;
        const auto result = run(tuned, pc, mix(pc * 31 + s));
        const bool full = expected.complete() && result.ending == expected.ending;
        // A run cut off by a wild address or the clock has no common end: only what both did counts.
        const size_t common = full ? expected.events.size() : std::min(expected.events.size(), result.events.size());
        const bool same = full ? expected.events == result.events && expected.memory == result.memory
                               : std::equal(expected.events.begin(), expected.events.begin() + common, result.events.begin());
        any |= full;
        compared += common;
        ++endings[full ? expected.ending : "cut off, " + expected.ending + "/" + result.ending];
        if (same || ++differences > 12) continue;
        size_t at = 0;
        while (at < expected.events.size() && at < result.events.size() && expected.events[at] == result.events[at]) ++at;
        std::printf("DIFFERENT %s seed %d round %d: %s/%s, %zu/%zu events, first difference at %zu", name.c_str(), s, round,
                    expected.ending.c_str(), result.ending.c_str(), expected.events.size(), result.events.size(), at);
        if (at < expected.events.size() && at < result.events.size())
          std::printf(" (kind %d/%d, target %lx/%lx)", expected.events[at].kind, result.events[at].kind,
                      expected.events[at].target, result.events[at].target);
        std::printf(", State bytes");
        for (int i = 0, shown = 0; i < 1200 && shown < 10; ++i)
          if (expected.state[i] != result.state[i]) { std::printf(" %d", i); ++shown; i |= 7; }
        std::puts("");
      }
    }
    complete += any;
  }
  std::printf("%d functions, %d ran to an end, %zu events compared, %d differences;", functions, complete, compared, differences);
  for (auto &[how, count] : endings) std::printf(" %s %d", how.c_str(), count);
  std::puts("");
  return differences ? 1 : 0;
}
