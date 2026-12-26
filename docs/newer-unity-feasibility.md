# Running on a current Unity desktop player: feasibility

Study date: 2026-12-20. Read-only: no source file was changed. "Current Unity" below means 6000.7.1f1, the newest tag in Unity's public C# reference source on that date.

## Verdict

The hypothesis holds, with one correction. Moving from the pinned 2019.4.29f1 player to a current one is a re-port of the engine boundary, not a version bump. The correction: the IL2CPP metadata format is not part of the cost, because the game's own translated `libil2cpp.so` reads its own `global-metadata.dat` and the player never does.

The cost sits in three places:

1. **The managed engine layer.** The game image contains 2019.4's `UnityEngine.*.dll` code, and a current native engine expects its own. The two disagree in both directions: managed-to-native (internal calls) and native-to-managed (methods the engine calls by name).
2. **Shaders and the graphics API.** Every shader variant the game has is precompiled OpenGL ES text, which the build relabels as desktop OpenGL.
3. **Startup data.** The player data files carry no type trees, so a different engine version cannot read them as they are.

**Recommendation: do not pursue the engine move for ARM now.** Keep the 2019.4 player and run it under x64 emulation on ARM, with the game code compiled natively as ARM64EC (the experiment already started in `work/arm64ec`). Revisit only if measurement shows the emulated engine is the bottleneck, and then only after the two cheap gate experiments at the end of this document.

## How the boundary works today

- `GameAssembly` is a thin adapter. It exports the `il2cpp_*` functions the player imports and forwards each one into the translated game runtime (`build/linux_player/api.S`, `build/linux_player/game_assembly.cpp`, `build/native_player/runtime-adapter.cpp`).
- The player registers every internal call by name through `il2cpp_add_internal_call`. The adapter looks the name up in a signature table and returns a bridge from the ARM64 calling convention to the host one (`build/native_player/engine-calls.cpp:421`, `build/linux_player/engine_bridge.cpp:49`).
- The signature table is `build/native_player/abi-2019.4.29f1/engine-calls.inc`. `generate_abi.py` derives it from the player's registration code and the mangled names in the matching PDB (`engine_signatures.py`). Linux reuses the Windows table and ignores its addresses (`engine_bridge.cpp:17`).
- The game's own Android engine `libunity.so` is also translated. In the desktop players it serves only the `AndroidJNI` internal calls (`abi-2019.4.29f1/original-android-jni.inc`).

## Dependency table

| # | Dependency | Count | Bound by | On a current player |
| --- | --- | --- | --- | --- |
| 1 | Internal calls the player registers | 7,722 Windows (`generate_abi.py:192`), 7,718 Linux (`engine_calls.py:86`) | name | Regenerate. The recovery code pattern-matches 2019.4 machine code and must be rewritten for the new binary. |
| 2 | Signature table | 7,006 rows, hash-pinned (`generate_abi.py:282`) | name, plus address as a consistency check (`engine-calls.cpp:424`) | Regenerate from the new PDB. The scalar-only signature model no longer fits (row 5). |
| 3 | Internal calls the game image names | 1,986 Unity names; 1,983 registered by the 2019.4 desktop player | name | See rows 4 to 6. |
| 4 | Of those, `AndroidJNI` and `AndroidJNIHelper` | 153 | address in translated `libunity.so` | Survives. Independent of the desktop engine. |
| 5 | Of those, desktop engine calls | 1,830 | name and argument ABI | Shim for all. 1,582 keep the same C# declaration, 136 changed, 112 are gone. Even unchanged declarations take different native arguments (see "Managed engine layer"). |
| 6 | Named in the game, never registered on desktop | 3 (`AudioSettings::StartAudioOutput`, `StopAudioOutput`, `Handheld::Vibrate`) | name | Survives as today (unbound). |
| 7 | Direct calls at private player addresses | 14 fast paths in `engine-calls.cpp:86-148` and `:427-468`: 4 CanvasRenderer, RectTransform and hit-test routines and 10 Transform accessors, each guarded by a 5-byte call-site check | address and machine code | Rewrite or drop. Each falls back to the name-bound call, so dropping costs speed only. |
| 8 | Calls through table addresses | 2 sites (`desktop-bundles.h:280`, `client-days.h:20`) | address from row 2 | Survives once row 2 is regenerated. |
| 9 | Hooks on named internal calls (input, HDR, FSR, DLSS, supersampling, pacing, paths, bundles) | 150 distinct names across the adapters | name, plus game return addresses (`GAME_PC`) | Shim. Each name needs re-checking against row 5; the game-side addresses survive. |
| 10 | `il2cpp_*` exports the player imports | 223 names in the Windows player (`abi-2019.4.29f1/player-apis.csv`), 222 exported by the game and translated; Linux checks exactly 222 (`build_game_assembly.py:186`) | name and C signature | Shim. A current player imports a different set; each added or changed export needs a host implementation over the 2019.4 runtime. Not measured (see "il2cpp runtime API"). |
| 11 | IL2CPP metadata | version 24, header 264 bytes (`generate_abi.py:200`) | data format, read only by the game's own runtime | Survives. The player does not read it. |
| 12 | Code and metadata registration layouts | fixed addresses and counts in `build_game_assembly.py:36-128` | layout of the game image | Survives. Pinned to the game, not the engine. |
| 13 | Managed methods the engine calls by name | not countable from the repo; Unity's source marks 476 members in 2019.4 and 1,196 in 6000.7 as required by native code, 352 in common (editor code included) | name and signature | Rewrite. The missing ones have no managed code in the game image. |
| 14 | Player data files (`globalgamemanagers`, scenes, `resources.assets`, `unity_builtin_extra`) | SerializedFile version 21, engine string `2019.4.29f1`, no type trees (`stage.py:37`, `desktop_bundles.py:159`) | data format | Rewrite. Must be re-serialized, or given 2019.4 type trees so the new player can upgrade them on load. |
| 15 | Asset bundles | converted on demand; type trees present (`desktop_bundles.py:190`) | data format | Likely survives for non-shader objects. Unity documents old bundles with type trees as generally loadable. |
| 16 | Shaders | blob version 201806140; platform 9 to 15, program type to 8, `#version 300 es` to `#version 450` (`desktop_shader.py:146-193`) | data format and graphics API | Rewrite. See risk 1. |
| 17 | Textures | ASTC and ETC decoded, then stored as DXT1/DXT5 or RGBA32 (`desktop_bundles.py`, `convert_texture`) | data format | Survives. |
| 18 | `unity default resources` | 1 file, hash-pinned (`stage.py:24`) | data format, shipped with the player | Survives. Take it from the new player. |
| 19 | Collector thread scanning | 5 translated collector entry points and fixed globals (`native-gc.h:5-9`, `:75`) | address in the game image | Survives. Engine-independent. |
| 20 | Liveness walkers | ARM code range `0x8257d5ac`-`0x8257dfa4` recompiled as a group (`liveness.py:9`) | address in the game image | Game side survives. The engine side is 4 `il2cpp_unity_liveness_*` exports under row 10. |
| 21 | Game code patches | 11 in `game/patches.json`, 3 in `linux-patches.json`, 335 + 83 `GAME_PC` references in the two player folders | address in the game image | Survives. |
| 22 | `build/native_player/*.patch` | 42 files | patches to Bunker sources | Survives. None touches the engine. |
| 23 | HDR output | import-table hook on `gdi32!SwapBuffers` in the player (`hdr-output.cpp:221-239`), GL and Vulkan paths | player import table and graphics API | Rewrite if the player is not on OpenGL. |
| 24 | FSR 3.1 and DLSS | GL and Vulkan interop around camera and command-buffer calls (`fsr31-engine.h`, `build/linux_player/upscaler.cpp`) | name and graphics API | Rewrite if the player is not on OpenGL. |
| 25 | Launch flags | `-force-glcore45` on Windows (`launcher/display.go:178`), `-force-glcore` on Linux (`launcher/linux.go:450`) | graphics API | Depends on risk 1. |

Reading the table: rows bound by name or by game-image address carry over. Rows bound by player address (7), by argument ABI (5, 9, 13), by `il2cpp` export set (10) and by data format (14, 16) are what break.

## Answers to the five questions

### 1. Engine boundary

- The translated game reaches the desktop engine through 1,830 named internal calls, out of 7,722 the 2019.4 Windows player registers. 496 of the 1,983 registered names are `_Injected` variants.
- Calls bound by name: all of them. The table's address is only compared against what the player registered.
- Calls bound by address or private layout: the 14 fast paths in row 7, plus the `SwapBuffers` import hook. These are optimisations and one output hook. None is load-bearing for correctness.
- So the address-bound surface is small. What breaks on a new engine is the argument ABI behind the names, not the binding mechanism.

### 2. il2cpp runtime API

- The 2019.4 player imports 223 `il2cpp_*` names. The game's Android `libil2cpp.so` exports and the build translates 222 of them; the remaining name, `il2cpp_data`, is a string, not a function. The two `UnityPlugin*` names in the CSV are not il2cpp API.
- The liveness contract in this version is `il2cpp_unity_liveness_calculation_begin`, `_end`, `_from_root` and `_from_statics` (`player-apis.csv:222-225`).
- Metadata version 24 and the `Il2CppCodeRegistration` / `Il2CppMetadataRegistration` layouts are consumed only by the game's runtime and by this repo's build scripts. A new player does not constrain them.
- How the export set differs in a current player: **not verified.** Unity does not publish `il2cpp-api-functions.h` outside the editor install, and searches found no usable copy. Community tools list metadata versions 29, 31, 35, 38 and 39 and later for 2021 through Unity 6, which shows the runtime moved several generations; that affects only someone replacing the VM. From memory, unconfirmed: the liveness functions were reshaped after 2019.4 and GC handles widened. Measuring this needs the import list of a current `UnityPlayer.dll`.

### 3. Managed engine layer

Measured against Unity's public C# reference source, tags `2019.4.29f1` and `6000.7.1f1`, for the 1,830 desktop names:

| Result | Count | Share |
| --- | --- | --- |
| Same C# declaration in both versions | 1,582 | 86.4% |
| Declaration changed | 136 | 7.4% |
| No extern member of that name in 6000.7 | 112 | 6.1% |

- Examples of changes: `UnsafeUtility::Malloc` gained a parameter; NavMesh owner and instance IDs became `EntityId`; `AnimationCurve::SetKeys` takes a span; `AnimationMixerPlayable::CreateHandleInternal` lost a parameter.
- Examples of removals: `ParticleSystem/MainModule` start-value accessors, `Quaternion` and `Matrix4x4` helpers, `Event` accessors, `PhysicMaterial`, `UnityWebRequest::get_isNetworkError`.
- The 86% figure is an upper bound on what survives. Type matching was by simple type name, and an identical C# declaration does not mean an identical native call. The 6000.7 source contains a marshalling layer that 2019.4 lacks entirely: `MarshalledUnityObject` (objects passed as native pointers), `ManagedSpanWrapper` (strings and arrays passed as pointer and length), `UnityMarshalAs` (261 uses) and `EntityId` (6,592 uses in 553 files). All have zero occurrences in the 2019.4 tree.
- Inferred from that: for most calls taking a Unity object, string or array, the registered native function now expects a different argument shape and often a different registered name. The current table models only scalars and opaque pointers (`engine_signatures.py:6-22`), so the shim needs per-parameter knowledge the PDB alone does not give.
- The reverse direction is worse. The engine calls managed methods by name. `RenderPipelineManager.DoRenderLoop_Internal` went from 3 parameters to 4, for example. Where the new engine wants a method the 2019.4 image lacks, there is no C# to compile; it must be synthesised as host code and presented through the il2cpp API.
- Structs passed by value or pointer across the boundary (culling parameters, draw settings, render target identifiers and similar) have layouts fixed at 2019.4 inside the game image. Not counted; each changed one needs a conversion.

### 4. Serialized data

- Player data files are 2019.4 files with the build target field changed (Android 13 to Windows 19 or Linux 24). They have no type trees, so only a player with identical class layouts can read them.
- Bundles keep their type trees. Unity's guidance is that such bundles generally load in newer players but must be rebuilt where features changed substantially, and names shaders as the usual failure.
- Precompiled shader variants are the hard part. The game ships only compiled OpenGL ES 3 program text. Today's conversion edits the version line and relabels the program type. That works because the 2019.4 desktop player is launched on OpenGL Core.
- A current player needs the newer shader blob layout and keyword model, which today's converter does not write. If it also has to run on Direct3D, every variant must be cross-compiled from GLSL to HLSL bytecode with matching reflection data. There is no shader source to rebuild from.

### 5. Everything else pinned to the engine

- Collector integration, liveness walkers, game patches and the 42 `.patch` files are pinned to the game image or to Bunker, not to the engine. They carry over.
- Input: the desktop input layer hooks 17 named internal calls (`desktop-input.h`) and Windows APIs directly. It carries over subject to row 5.
- HDR, FSR, DLSS and supersampling assume OpenGL or Vulkan presentation inside the player. They carry over only if the new player renders through OpenGL.

## Three largest risks

1. **Graphics API on Windows ARM64.** Unity's documentation states Vulkan is not supported on Windows on Arm and describes DirectX 11 and 12 there. Whether the ARM64 player accepts OpenGL Core is not documented either way. If it does not, all shaders, HDR and both upscalers need a Direct3D rewrite, and the shader part has no source to work from. This alone can end the project.
2. **Native-to-managed contract.** The engine will look up managed classes and methods that the 2019.4 image does not contain or contains with another signature. The count is unknown until a current player is run against the adapter, and each miss needs a synthesised method. Failures here appear as silent misbehaviour (a callback that never fires), not as a crash at a known place.
3. **Open-ended argument conversion.** About 1,830 calls need a per-parameter description that says which arguments are Unity objects, strings, arrays or changed structs. 248 need individual attention, and the remaining 1,582 cannot be assumed safe. One wrong entry corrupts memory. The current design avoids this class of error by pinning hashes of the player, PDB and generated tables; that guarantee is lost while the table is being rebuilt by hand.

## Size relative to the Linux port

The Linux port is the baseline: 100 tracked files, 13,136 lines, 85 of the repository's 531 commits, 2026-11-23 to 2026-12-19, and still labelled experimental.

It was cheap for reasons that do not repeat:

| Area | Linux port | Current-engine port |
| --- | --- | --- |
| Internal-call names | same engine, 7,718 of 7,722 | 248 of 1,830 changed or gone |
| Signature table | reused unchanged | regenerate and extend beyond scalars |
| il2cpp exports | same 222 | different set, shims needed |
| Managed entry points | identical | unknown number missing |
| Data | one header field per file | re-serialize startup data |
| Shaders | reused unchanged | new blob layout, possibly a new shader language |
| Host layer | new (POSIX threads, files, GC scanning) | new again for ARM64 Windows |

Estimate, inferred and not measured: **four to eight times the Linux port** to reach the title screen if OpenGL is available, with a long tail to reach parity. If OpenGL is not available, the shader work has no reliable bound.

## Alternatives for ARM

- **Keep the 2019.4 x64 player under emulation, game code native (recommended first).** On Windows 11 on Arm an x64 `UnityPlayer.dll` can share a process with ARM64EC code. The game is ARM64 to begin with, so its recompiled code should be close to original speed. The engine stays emulated. `work/arm64ec` shows this was started on 2026-12-20. The number to measure is the cost of the boundary: `engine_slot.h` records about 8,000 engine calls per frame, and each crossing between ARM64EC and emulated x64 goes through a thunk.
- **The translated Android engine.** The repository still carries the original path that translates `libunity.so` itself (71,252 trace heads in `game/heads-unity.txt`, the Android host in `host/`, ANGLE in the dependencies). On an ARM64 host that is ARM64-to-ARM64 with no engine mismatch at all. Whether that path still reaches gameplay was not checked.

## Gate experiments before any engine move

Both are cheap and both can end the question early.

1. On a Windows ARM64 machine, build an empty project with a current Unity for Windows ARM64 and launch it with `-force-glcore`. If the player refuses, stop.
2. On x64, where all current tooling works, point the existing adapter at a current x64 player and log every `il2cpp_*` import it cannot satisfy and every managed class or method lookup that fails before the first frame. That turns rows 10 and 13 from unknown into counts.

## Verified and inferred

**Verified in this repository**

- Every count that cites a file and line.
- The 2019.4 players' registration counts and the hash pins.
- The data conversions, the launch flags, the 42 Bunker patches and the Linux port's size.

**Verified by measurement on local files** (read-only, under `work/zh-hans-playtest-5638a4`)

- The 1,986, 1,983, 153, 3 and 496 figures. They come from the internal-call name strings in that install's `libil2cpp.so` (SHA-256 `ff5c66ad…0522`, a Bunker-patched Global image) intersected with the registrations recovered from its hash-verified `UnityPlayer.dll`.
- These are static counts of names present in the image, not calls observed at runtime.

**Verified against public sources**

- The 1,582 / 136 / 112 split, the marshalling-type counts and the required-by-native-code counts, from Unity's C# reference source at tags `2019.4.29f1` and `6000.7.1f1` (source text only, no binaries). Matching was textual and by simple type name, so treat the split as approximate.
- Vulkan unsupported on Windows on Arm, and the bundle type-tree compatibility guidance, from Unity's manual and blog.
- Windows ARM64 player support starting in 2023.1, from Unity's and Microsoft's announcements.

**Inferred, not verified**

- That unchanged C# declarations still changed their native argument shape. The marshalling layer's existence is verified; its application to each call is not, because generated binding code is not in the reference source.
- The il2cpp export differences in a current player.
- Whether the ARM64 player supports OpenGL Core.
- Whether a current player upgrades type-tree-less startup data once type trees are added.
- The effort multiple.
- The per-frame cost of ARM64EC-to-x64 crossings.

Nothing was downloaded except the two reference-source archives. No Unity binary was fetched or run.

## Sources

- [Unity C# reference source](https://github.com/Unity-Technologies/UnityCsReference), tags `2019.4.29f1` and `6000.7.1f1`
- [Unity manual: Vulkan](https://docs.unity3d.com/6000.4/Documentation/Manual/vulkan.html)
- [Unity manual: DirectX](https://docs.unity3d.com/6000.3/Documentation/Manual/UsingDX11GL3Features.html)
- [Unity manual: system requirements](https://docs.unity3d.com/Manual/system-requirements.html)
- [Unity blog: Asset Bundles tips and pitfalls](https://unity.com/blog/engine-platform/unity-asset-bundles-tips-pitfalls)
- [Unity blog: Unity runtime on Arm-based Windows devices](https://unity.com/blog/engine-platform/unity-runtime-on-arm-based-windows-devices)
- [Unity release notes: 2023.1.0a20](https://unity.com/releases/editor/alpha/2023.1.0a20)
- [Il2CppInspectorRedux](https://github.com/LukeFZ/Il2CppInspectorRedux), for the list of metadata versions
