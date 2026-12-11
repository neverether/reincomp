# Desktop release tool

`release/desktop.py` builds a reincomp desktop release on the Windows release
machine, in place of the scripts that used to be copied and edited for each
release. It runs `build/portable.py`'s steps in release mode: every
project-owned file is rebuilt from this checkout and the pinned Bunker release,
nothing is swapped in by hand, and the result is compared with the previous
release.

## Before a release

1. Commit the release's changes on `main`.
2. Bump `launcher/VERSION` (the launcher embeds it).
3. Point `bunker.lock.json` at the Bunker release to ship (`release`, `commit`).
   Leave `browserKit` and `release.lock.json` alone: they still describe the
   previous release, which is what the new one is compared with.

## Run

Run it as the user who owns the checkout. A checkout or worktree created over
an elevated SSH session is owned by Administrators, and git then refuses it to
a scheduled task running as your own account: create it from your own session,
or give it back with `icacls <folder> /setowner <computer>\<user> /T` (and the
same for `.git\worktrees` of the main checkout).

```
python release/desktop.py check 0.6.1
python release/desktop.py build 0.6.1
```

`check` refuses to go on when the versions disagree, the version is already
tagged, the checkout has uncommitted changes, or the Bunker pin is not the
tag's commit.

`build` writes to `<work>/<version>` (an empty folder each time):

- `Nier Reincarnation.exe`, linked the way the web builder links it,
- `work/site/windows`, the new browser kit,
- `report.json`: the commit, both versions, every player file that changed,
  was added or removed against the previous release, the link objects that
  changed, and the EXE's SHA-256 and size.

The kit must pass `recompiler/web/check_player.py` (blank emblem placeholder,
windowed launcher) before the EXE is linked.

`build VERSION --native TOOLS` compiles the EXE with the native tools in
TOOLS (`recompiler/native/build_tools.py`, see BUILDING.md) instead of Edge,
which machine.json then need not name; `report.json` records
`"exeBuilder": "native"`. If a native build stops, `build VERSION --native TOOLS --resume`
moves its folder aside (`<version>.stopped-<time>`) and starts again from an empty
one; a browser build cannot resume. The browser build stays the default for releases
until a native build has made the same EXE as the browser.

A native build keeps its compiled shards (the lifted game code, about 1.6 GB) in
one folder that every release built on the machine shares: `<work>/native-shards`,
or the folder machine.json names as `shards`. A shard is reused only by a build
with the same native tools, kit plan, semantics and entry lists; each such set has
its own subfolder, named by their SHA-256. When none of them changed, as between
0.6.5 and 0.7.1, the EXE step compiles nothing and takes minutes instead of most of
an hour; the build log says how many shards were reused and compiled. `--check N`
still recompiles N of them with the browser tools and compares. To compile every
shard again, name an empty `shards` folder. Subfolders of older sets are not
removed: delete the ones no release uses any more by hand.

## Machine

`release/machine.json` names the release machine's tools. It stays on that
machine (it is in `.gitignore`); copy `release/machine.example.json` and fill in
the paths. It names the 3.7.1 APK, the
original master, Unity 2019.4.29f1's `win64_nondevelopment_il2cpp` player (with
its PDB), LLVM's `llvm-pdbutil` and `llvm-undname`, MinGW g++, Go 1.25.8, Node
and Edge. Check each against its published or pinned hash when you set it up.
Run it with Python 3.12 or newer.

## Test, pack and publish

Test the EXE in a game (install it in an empty folder and play to the Portal
Cage) and the Linux runtime, then record what passed. Each record holds the
tested file's SHA-256:

```
python release/desktop.py tested 0.6.1 windows
python release/desktop.py tested 0.6.1 linux
```

The Linux runtime is still built by hand: put its tar in `<work>/<version>/linux/`
and its pin in `<work>/<version>/linux-release.json`.

`pack` runs on the release machine, on the built commit with no changes. It
refuses files that were not tested and writes `<work>/<version>/publish`:

- `runtime/`, the prepared Windows runtime for the private repository,
- `bunker-windows-browser-<bunker>-reincomp-<version>.zip`, the browser kit,
- the Linux tar,
- `release.json`, everything publish needs to know.

It also writes the new pins into `release.lock.json` and `bunker.lock.json`.
Commit them with the changelog's `## <version>` section, which becomes the
GitHub release notes. Nothing else may change after the build: publish refuses
a commit that ships code the build did not.

`publish` needs git and the GitHub CLI signed in as the owner of the
repositories, so it may run on another machine: copy the publish folder there
and give it with `--files`.

```
python release/desktop.py publish 0.6.1 --files <publish folder>
```

In order, it pushes the runtime to the private repository, pushes `main` and
the tag (the tag's Release workflow builds the launcher and toolchain),
attaches the kit to the Bunker release, attaches the Linux tar once the
reincomp release exists, commits the web builder's pins to Bunker, deploys the
site, and waits until the live site serves the new release. A step that is
already done is skipped, so after a failure fix the cause and run it again.
A release asset of the same name with another digest stops it.

## Still by hand

The in-game tests and the Linux runtime build.
