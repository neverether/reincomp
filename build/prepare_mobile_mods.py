"""Validate shared Bunker support for both mobile packages."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

from native_release import (NATIVE, add_mod_pages, controller_patch, prepare_archive_3d, prepare_content,
                            prepare_native_movement, prepare_timeline, require_shared, verify_bunker)


def stage_mobile_movement(bunker):
    """Android and iOS build the same movement code from Bunker's cpp directory."""
    main = bunker / "android/app/src/main"
    prepare_native_movement(main / "python", bunker / "translations/bunker/en.json")
    cpp = main / "cpp"
    bridge = cpp / "pad-native-game.h"
    source = bridge.read_text(encoding="utf-8")
    if "using desktop_move::configure;" not in source:
        controller_patch(cpp, "mobile-movement.patch")
    if (NATIVE / "desktop-move.h").read_bytes() != (cpp / "desktop-move.h").read_bytes():
        shutil.copyfile(NATIVE / "desktop-move.h", cpp / "desktop-move.h")


def stage_mobile_archive(bunker):
    """Update both phone builds at their source and flag generated files that need a refresh."""
    app = bunker / "android/app/src/main/python"
    overlays = bunker / "overlays"
    prepare_archive_3d(app)
    prepare_timeline(app, web_root=overlays / "python")
    for original, generated, paths in (
            (overlays / "python/web", app / "web", ("static/js/content.js", "templates/patcher.html",
             "templates/_panels.html", "static/css/run-timeline.css", "static/js/run-timeline.js")),
            (overlays / "server/mobile/unityasset", bunker / "server/mobile/unityasset",
             ("model.go", "animation.go", "actor_sources.go", "humanoid.go"))):
        for path in paths:
            if not (generated / path).is_file() or (generated / path).read_bytes() != (original / path).read_bytes():
                return True
    return False


def prepare(bunker):
    verify_bunker(bunker)
    main = bunker / "android/app/src/main"
    app = main / "python"
    require_shared(main, "cpp/external-program.h", "cpp/host/fields/game_vm.h", "cpp/mobile-pad.h",
                   "cpp/in_game_filter.h", "python/external_mods/bundles.py")
    if stage_mobile_archive(bunker):
        subprocess.run([sys.executable, "-X", "utf8", "scripts/prepare.py"], cwd=bunker, check=True)
    stage_mobile_movement(bunker)
    prepare_content(app)
    add_mod_pages(app)
    require_shared(bunker / "server", "mobile/multiplayer.go", "mobile/add_players.go")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bunker", type=Path, help="prepared Bunker source directory to validate")
    prepare(parser.parse_args().bunker.resolve())
