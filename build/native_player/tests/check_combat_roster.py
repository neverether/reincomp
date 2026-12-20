"""Audit the Global 3.7.1 player data used by real-time combat.

Run with a built player's data directory. This only reads the catalog and
bundles. It does not open the save or simulate animation playback.
"""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(data):
    def table(key):
        path = data / "pods/masterdata" / f"EntityM{key}Table.json"
        return json.loads(path.read_text(encoding="utf-8-sig"))

    def by_id(key):
        return {row[key + "Id"]: row for row in table(key)}

    def group(key, field):
        groups = defaultdict(list)
        for row in table(key):
            groups[row[field]].append(row)
        return groups

    def playable(kind):
        path = data / "pods/names" / f"playable_{kind}.json"
        return {r["id"] for r in json.loads(path.read_text(encoding="utf-8-sig"))["records"]}

    costumes = by_id("Costume")
    actors = by_id("Actor")
    weapons = by_id("Weapon")
    roster = {row["CostumeId"] for row in table("CatalogCostume")}
    arsenal = {row["WeaponId"] for row in table("CatalogWeapon")}
    characters = {costumes[c]["CharacterId"] for c in roster}
    require(roster == playable("costumes"), "Catalog and playable costume lists differ")
    require(characters == playable("characters"), "Catalog and playable character lists differ")
    require(len(characters) >= 33 and len(roster) >= 280 and len(arsenal) >= 637,
            "Incomplete Global 3.7.1 player catalog")

    skills = by_id("Skill")
    levels = group("SkillLevelGroup", "SkillLevelGroupId")
    details = by_id("SkillDetail")
    behaviours = by_id("SkillBehaviour")
    effects = group("SkillBehaviourGroup", "SkillBehaviourGroupId")
    checked = set()
    ultimates = group("CostumeActiveSkillGroup", "CostumeActiveSkillGroupId")
    sides = group("WeaponSkillGroup", "WeaponSkillGroupId")
    basics = group("CostumeDefaultSkillGroup", "CostumeDefaultSkillGroupId")
    rolls = group("CostumeDefaultSkillLotteryGroup", "CostumeDefaultSkillLotteryGroupId")

    def check_detail(owner, key):
        if key not in checked:
            require(key in details, f"{owner} references unknown skill detail {key}")
            group_rows = effects[details[key]["SkillBehaviourGroupId"]]
            require(group_rows and all(r["SkillBehaviourId"] in behaviours for r in group_rows),
                    f"{owner} skill detail {key} has an incomplete behaviour group")
            checked.add(key)
        return details[key]

    def check_skill(owner, skill):
        require(skill in skills, f"{owner} references unknown skill {skill}")
        rows = levels[skills[skill]["SkillLevelGroupId"]]
        require(sorted(r["LevelLowerLimit"] for r in rows) == [0, *range(2, 16)],
                f"{owner} skill {skill} has incomplete level coverage")
        for row in rows:
            key = row["SkillDetailId"]
            require(check_detail(owner, key)["SkillCooltimeValue"] > 0,
                    f"{owner} skill {skill} has invalid cooldown at {key}")

    types = set()
    for wid in sorted(arsenal):
        weapon = weapons[wid]
        types.add(weapon["WeaponType"])
        slots = sides[weapon["WeaponSkillGroupId"]]
        require(sorted(s["SlotNumber"] for s in slots) == [1, 2], f"Weapon {wid} side skills")
        for slot in slots:
            check_skill(f"Weapon {wid} slot {slot['SlotNumber']}", slot["SkillId"])
    require(types == set(range(1, 7)), f"Unexpected weapon types {types}")

    rigs = defaultdict(set)
    required = set()
    for cid in sorted(roster):
        costume = costumes[cid]
        owner = f"Costume {cid}"
        rig = f"ch{costume['ActorSkeletonId']:03}"
        actor = actors[costume["ActorId"]]
        model = actor["ActorAssetId"]
        require(model.startswith(rig), f"{owner} model {model} mismatches rig {rig}")
        require(actor["AnimatorAssetPath"] == f"AnimatorController/{rig}_ac",
                f"{owner} uses a different animation controller from {rig}")
        rigs[rig].add(model)
        base = f"assetbundle/3d/actor/{model}"
        required.update((f"{base}/mesh/{model}.assetbundle", f"{base}/setting/behaviour.assetbundle"))
        require(costume["SkillfulWeaponType"] in types, f"{owner} has no preferred weapon")
        check_detail(owner, costume["CounterSkillDetailId"])
        active = ultimates[costume["CostumeActiveSkillGroupId"]]
        require(sorted(s["CostumeLimitBreakCountLowerLimit"] for s in active) == [0, 4],
                f"{owner} character skill upgrades")
        for skill in active:
            check_skill(owner, skill["CostumeActiveSkillId"])

        # basicVariant indexes the native lottery in hit-count order.
        groups = basics[costume["CostumeDefaultSkillGroupId"]]
        require(sorted(g["CostumeDefaultSkillLotteryType"] for g in groups) == [1, 2],
                f"{owner} default attack groups")
        for g in groups:
            options = rolls[g["CostumeDefaultSkillLotteryGroupId"]]
            hits = [check_detail(owner, o["SkillDetailId"])["SkillHitCount"] for o in options]
            expected = [1, 2, 3, 4, 5] if g["CostumeDefaultSkillLotteryType"] == 1 else [1]
            require(hits == expected, f"{owner} basic attacks {hits}, expected {expected}")

    # The library uses five timeline families for six weapon types. The
    # animation controller can also reuse a different model's locomotion.
    library = {}
    special = defaultdict(set)
    with (data / "octo-library-v1.tsv").open(encoding="utf-8-sig") as stream:
        next(stream)
        for line in stream:
            _, digest, mount, path = line.rstrip("\r\n").split("\t")
            library[path] = (digest, mount)
            match = re.search(r"/runtime_tl_(ch\d+)_(ch\d+)_\d+_specialskill01\.assetbundle$", path)
            if match and match[2] in rigs.get(match[1], ()):
                special[match[2]].add(path)

    def timeline(path):
        required.update((path, path.removesuffix(".assetbundle") + "_playable.assetbundle"))

    for rig, models in rigs.items():
        animations = {f"assetbundle/3d/actor/{model}/setting/animation.assetbundle" for model in models}
        shared = animations.intersection(library)
        require(shared, f"{rig} has no animation settings")
        required.update(shared)
        required.add(f"assetbundle/3d/motion/{rig}/general/anim_bt_{rig}_avoid_01.assetbundle")
        # Fio and Hina's alternate rig have no standalone locomotion set.
        # For the others, a partial set can break individual directions.
        if rig not in ("ch019", "ch049"):
            moves = ["run_01_lp", "step_f_01", "step_b_01"]
            moves.extend(f"walk_{angle:03}_01_lp" for angle in range(0, 360, 45))
            for move in moves:
                required.add(f"assetbundle/3d/motion/{rig}/general/anim_bt_{rig}_{move}.assetbundle")
        prefix = f"assetbundle/timeline_runtime/battle/{rig}_timeline/runtime_tl_{rig}"
        for family in (1, 2, 3, 5, 6):
            for kind, count in (("defaultskill", 5), ("counterskill", 1), ("activeskill", 7)):
                for index in range(1, count + 1):
                    timeline(f"{prefix}_{family:02}_{kind}{index:02}.assetbundle")

    for cid in sorted(roster):
        costume = costumes[cid]
        model = actors[costume["ActorId"]]["ActorAssetId"]
        if costume["RarityType"] == 40:
            require(model in special, f"Costume {cid} has no special timeline")
        for path in special.get(model, ()):
            timeline(path)

    revision = data / "assets/assets/revisions/0"
    for path in sorted(required):
        require(path in library, f"Missing library entry for {path}")
        expected, mount = library[path]
        file = (revision if mount == "base" else revision / mount) / path
        require(hashlib.md5(file.read_bytes()).hexdigest() == expected, f"Bundle mismatch at {file}")
    print(f"Passed for {len(characters)} characters, {len(roster)} costumes, {len(rigs)} rigs, "
          f"{len(arsenal)} weapons, {len(checked)} skill details and {len(required)} verified bundles.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path, help="Global Windows player data directory")
    audit(parser.parse_args().data)
