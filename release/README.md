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

## Machine

`release/machine.json` names the release machine's tools. It stays on that
machine (it is in `.gitignore`); copy `release/machine.example.json` and fill in
the paths. It names the 3.7.1 APK, the
original master, Unity 2019.4.29f1's `win64_nondevelopment_il2cpp` player (with
its PDB), LLVM's `llvm-pdbutil` and `llvm-undname`, MinGW g++, Go 1.25.8, Node
and Edge. Check each against its published or pinned hash when you set it up.
Run it with Python 3.12 or newer.

## Still by hand

The in-game test, the runtime pack, the new pins, the Linux runtime and
publishing are not part of the tool yet.
