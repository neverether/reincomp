#!/usr/bin/env bash
# Linux inline polls, direct guest calls and stores (poll_instrument
# --inline-poll=state --direct-calls=state --inline-stores, lift_all.py's Linux
# default) in a library loaded with dlopen, as Unity loads GameAssembly.so, with
# the default TLS dialect. Run from the repository root on Linux x86-64 with clang 18:
#   recompiler/tests/linux-inline-state.sh POLL-INSTRUMENT
set -eu
poll=${1:?usage: $0 POLL-INSTRUMENT}
clang=${CLANG:-/usr/lib/llvm-18/bin/clang}
cxx=${CXX:-c++}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"$poll" --speed --inline-poll=state --direct-calls=state --inline-stores recompiler/tests/linux-inline-state.ll "$out/polled.ll" > "$out/poll.log"
grep -q "Direct calls: 1 inline call sites" "$out/poll.log" || { cat "$out/poll.log"; exit 1; }
"$clang" -target x86_64-linux-gnu -fPIC -O1 -Wno-override-module -c "$out/polled.ll" -o "$out/lifted.o"
flags=(-std=c++17 -O2 -pthread -DADDRESS_SIZE_BITS=64 -Ithird_party/remill-include -Iruntime)
"$cxx" "${flags[@]}" -fPIC -shared -Wl,-z,defs \
    -Wl,--wrap=__bunker_guest_call,--wrap=__bunker_guest_poll_requested,--wrap=__remill_write_memory_64 \
    -DINLINE_STATE_LIBRARY recompiler/tests/linux-inline-state.cpp runtime/runtime.cpp runtime/cooperative_poll.cpp \
    "$out/lifted.o" -o "$out/inline.so" -latomic
# No TLS descriptors: the library's thread-locals are dynamic, as GameAssembly.so's are.
if readelf -rW "$out/inline.so" | grep -q TLSDESC; then echo "unexpected TLS descriptors"; exit 1; fi
"$cxx" "${flags[@]}" recompiler/tests/linux-inline-state.cpp -o "$out/test" -ldl
"$out/test" "$out/inline.so"
