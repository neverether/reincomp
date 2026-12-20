# Building the game code for Windows on ARM (experimental)

Unity 2019.4.29f1 has no ARM64 desktop player, so the player stays the x64
`UnityPlayer.dll`, which Windows on ARM emulates. An x64 process there can also
load ARM64EC code, so the translated game (`GuestRuntime.dll`) and the Unity
adapter (`GameAssembly.dll`) can be native ARM code in the same process.

**Status.** With llvm-mingw 20261215 the whole host layer compiles, all 4,749
Global shards compile, and `GuestRuntime.dll`, `GameAssembly.dll`,
`EngineCalls.dll` and `Fsr31.dll` link as ARM64EC images. Nothing has been run
on an ARM device. `build/portable.py` still builds x64 only: the steps below
are run by hand, and the result is not packaged into the portable EXE.

## What you need

- A finished x64 portable build of the same sources ([BUILDING.md](../BUILDING.md#build-the-portable-exe)).
  Its work folder supplies the kit (`work/site/windows`), the generated ABI
  (`work/generated/abi`), the adapter source (`work/runtime-adapter.generated.cpp`),
  the adapted Bunker modules (`work/*.c`), the Bunker checkout and the x64
  field interpreter (`work/field-vm`). `<work>` below is that folder.
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases) 20250826 or
  later (LLVM 21+) for Windows x64. MinGW GCC cannot target ARM64EC, and
  LLVM 18 is too old. `<mingw>` below is its folder.
- The native compiler tools (`lift`, `poll`) for Linux, as for the
  [native portable build](../BUILDING.md#without-a-browser), with Node.js 20+.
- About 25 GB of disk for the instrumented IR and the objects.

## 1. Host layer

```powershell
python build/build.py --compile-only --embedded-player --apk game.apk --cxx <mingw>/bin/arm64ec-w64-mingw32-g++.exe --out <out>/host-build
```

`build.py` asks the compiler for its target. For ARM64EC it links `pthread` in
place of `atomic` (llvm-mingw has the atomic helpers in compiler-rt) and skips
the post-link helper inliner, which rewrites x86-64 call sites.

Compile `runtime-host.cpp` with the same flags as the x64 build:

```powershell
<mingw>/bin/arm64ec-w64-mingw32-g++ -std=c++17 -O2 -DADDRESS_SIZE_BITS=64 -DBUNKER_GAME_COOPERATIVE_POLLS=1 -DBUNKER_GAME_COLLECTOR_DELIVERY=1 -I<out>/host-build/generated -Igame -Ithird_party/remill-include -Ithird_party/zlib -Ithird_party/angle-include -I<work>/generated/abi -Ibuild/native_player -c build/native_player/runtime-host.cpp -o <out>/host-build/host/runtime-host.o
```

## 2. Shards

On Linux, where the native tools run, write every shard as instrumented IR.
This keeps the kit's shard plan (keys, entries, rounds and link order) and
uses the State-based poll options, since ARM64EC code has no GS segment for
the x86-64 TEB read:

```sh
node recompiler/native/emit-ir.mjs <work>/site/windows game.apk <native-tools> <ir> 12
```

It writes `KEY.ll`, `KEY.targets` and `KEY.opt` for each shard, `order.txt`,
and the player methods as x86-64 objects in `<ir>/methods`: about 21 GB for
Global. A stopped run resumes.

On Windows, compile the IR. Finished objects are kept, so this resumes too:

```powershell
python recompiler/native/compile_ir.py --ir <ir> --clang <mingw>/bin/arm64ec-w64-mingw32-clang.exe --out <objects> --jobs 14
```

Shards are compiled with `-ffp-contract=off`: an ARM host has fused
multiply-add, and the guest's separate multiply and add must stay separate.
`recompiler/lift_all.py --target arm64ec-w64-windows-gnu` does the same for
the `from_apk.py` shard layout.

## 3. GuestRuntime.dll

The x86-64 objects in the link need the x86-64 stack probe. Take it from
llvm-mingw's own runtime; only this member, because the whole archive would
also answer for the ARM64EC code:

```powershell
<mingw>/bin/llvm-ar x <mingw>/lib/clang/<version>/lib/windows/libclang_rt.builtins-x86_64.a chkstk.S.obj
python recompiler/native/link_ir.py --recipe <work>/site/windows/link/runtime-link.json --host <out>/host-build/host --ir <ir> --objects <objects> --cxx <mingw>/bin/arm64ec-w64-mingw32-g++.exe --x64-builtins chkstk.S.obj --out <out>/link
```

`link_ir.py` reads the x64 player's GNU ld recipe. lld does not apply `--wrap`
to ARM64EC symbols (they are named `#name`) and has no `--defsym`, so the
script applies the recipe's wraps by renaming symbols in copies of the
objects, with GNU ld's meaning. The result is `<out>/link/GuestRuntime.dll`,
with a link map beside it.

## 4. GameAssembly.dll, EngineCalls.dll and Fsr31.dll

Compile the Bunker modules as `build/native_player/compile_player.py` lists
them, each with
`arm64ec-w64-mingw32-gcc -x c -std=gnu11 -O2 -I<bunker>/android/app/src/main/cpp`
(add `-I<work>` for the adapted copies in `<work>`). Then link the adapter
with the x64 build's flags and these differences:

- add `-lpthread`;
- put `-lc++ <mingw>/lib/clang/<version>/lib/windows/libclang_rt.builtins-aarch64.a`
  ahead of the field interpreter. The interpreter is an x86-64 Rust library
  (Rust has no MinGW ARM64EC target) with its own 128-bit helpers, which
  would otherwise answer for the ARM64EC code.

```powershell
<mingw>/bin/arm64ec-w64-mingw32-g++ <flags> -DREINCOMP_VIEW_REVISION=1 -DREINCOMP_BUNKER_MODULES -DREINCOMP_NOTICE_DOTS -I<work> -I<bunker>/android/app/src/main/cpp -Wl,--image-base,0x2da8e0000 -static -shared <work>/runtime-adapter.generated.cpp build/native_player/hdr-output.cpp build/native_player/scene-shadows.cpp <modules> host/bunker_view.cpp -lc++ <builtins-aarch64.a> <work>/field-vm/x86_64-pc-windows-gnu/release/libreincomp_field.a -lbcrypt -lws2_32 -luserenv -lntdll -lkernel32 -lsynchronization -lpthread -lole32 -luuid -lcomctl32 -lopengl32 -lgdi32 -ldxgi -ld3d11 -ldcomp -o GameAssembly.dll
```

`<flags>` are those of step 1's `runtime-host.cpp` command.

llvm-mingw has no `xinput9_1_0` import library. Make one for `EngineCalls.dll`:

```powershell
"LIBRARY xinput9_1_0.dll`nEXPORTS`nXInputGetCapabilities`nXInputGetDSoundAudioDeviceGuids`nXInputGetState`nXInputSetState" | Set-Content xinput9_1_0.def
<mingw>/bin/arm64ec-w64-mingw32-dlltool -d xinput9_1_0.def -l libxinput9_1_0.a
```

Then build `EngineCalls.dll` and `Fsr31.dll` with the commands in
`build/portable_host.py` and `compile_player.py`, using the ARM64EC compiler,
its `dlltool` for the Vulkan import library, and `-L.` for the XInput one.

## What stays x86-64

The Unity player, Firebase, gRPC, the upscaler and Mesa DLLs are loaded as
they are. Inside the ARM64EC images, the player methods (springs, follow-path,
snap scroll and the liveness walker), zlib and the field interpreter are
x86-64 objects, which an ARM64EC link accepts and Windows emulates.

## Not done

- A run on a Windows on ARM device. Calls between the native code and the
  emulated x86-64 objects have never executed.
- Packaging into the portable EXE, and a one-command build.
- The liveness edge: the release patches a faster collector path into some
  x86-64 shards (`routeLiveness`). The ARM64EC shards use the original walkers.
- The crash and profiling stack walkers assume x86-64 frames.

Linux on ARM has no equivalent of ARM64EC. The same Windows build may run
there under Wine with FEX as its x86-64 emulator; that is untested.
