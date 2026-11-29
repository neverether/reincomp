"""Rebuild an existing Hard enemies installation before the server loads its master data."""
import sys

import android_challenges
import android_runtime


def migrate(save, assets, tools):
    config = android_runtime.configure(save, assets, tools, None)
    applied = android_challenges.applied_challenges()
    if applied["hardEnemies"] <= 1 or applied.get("fixedStoryParties"):
        return
    master = config.find_master_data_bin()
    if (applied.get("master") == android_runtime.fingerprint(master)
            and android_challenges.unchallenged(master) == master):
        raise ValueError("The original copy of the challenged master data is missing. Restore it in Bunker.")
    android_challenges.reapply()


if __name__ == "__main__":
    migrate(*sys.argv[1:])
