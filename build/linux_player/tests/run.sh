#!/bin/sh
# The Linux player's controller, component-list and bridge tests, on Linux:
#   build/linux_player/tests/run.sh BUNKER
# BUNKER is the pinned Bunker checkout (its controller_rules.c is part of the player).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
core=${1:?usage: run.sh BUNKER}/android/app/src/main/cpp
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
gcc -std=gnu11 -Wall -Wextra -c "$core/controller_rules.c" -o "$out/rules.o"
g++ -std=c++17 -Wall -Wextra -I"$core" "$here/test_play_controller.cpp" "$out/rules.o" -o "$out/test" -lm
"$out/test"
g++ -std=c++17 -Wall -Wextra "$here/test_component_list.cpp" -o "$out/component_list"
"$out/component_list"
g++ -std=c++17 -Wall -Wextra -pthread "$here/test_write_barrier.cpp" -o "$out/write_barrier"
"$out/write_barrier"
g++ -std=c++17 -Wall -Wextra -pthread "$here/test_engine_slot.cpp" -o "$out/engine_slot"
"$out/engine_slot"
g++ -std=c++17 -Wall -Wextra "$here/test_metadata_leaves.cpp" -o "$out/metadata_leaves"
"$out/metadata_leaves"
g++ -std=c++17 -O2 -w -DADDRESS_SIZE_BITS=64 -I"$here/../../../third_party/remill-include" "$here/test_ui_vertex.cpp" -o "$out/ui_vertex"
"$out/ui_vertex" && echo "PASS ui vertex: AddVert and AddQuad append as Unity UI does, falling back otherwise"
g++ -std=c++17 -O2 -w -DADDRESS_SIZE_BITS=64 -I"$here/../../../third_party/remill-include" "$here/test_frame_rate.cpp" -o "$out/frame_rate"
"$out/frame_rate"
g++ -std=c++17 -Wall -Wextra "$here/test_standard_streams.cpp" -o "$out/standard_streams"
"$out/standard_streams"
g++ -std=c++17 -O2 -w -DADDRESS_SIZE_BITS=64 -I"$here/../../../third_party/remill-include" -I"$here/../../../runtime" -I"$core" \
    "$here/test_bunker_events.cpp" "$here/../bunker_events.cpp" -o "$out/bunker_events"
"$out/bunker_events" 2>/dev/null
# Bunker's game-code fixes in the library the lift reads (needs the Global libil2cpp.so).
if [ -n "${REINCOMP_TEST_IL2CPP:-}" ]; then
    REINCOMP_TEST_BUNKER=$1 python3 "$here/test_bunker_library_patches.py"
fi
