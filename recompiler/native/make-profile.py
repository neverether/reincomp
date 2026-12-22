"""Turn a local first-visit CSV into scheduling hints. Contains no game code."""
from pathlib import Path
import base64
import csv
import hashlib
import json
import sys
import zlib


def make(kit, trace, extra_traces=()):
    plan = json.loads((kit/'game-plan.json').read_bytes())
    rows = list(csv.DictReader(trace.open(encoding='utf-8-sig')))
    tap = max(int(row['tick_ms']) for row in rows if row['stage'] == 'title')
    stages = {}
    for row in rows:
        stage, delay = row['stage'], int(row['tick_ms']) - tap
        # Include the heavy burst immediately after Start. A player can tap
        # before a background compiler has had time to finish even one batch.
        if delay < 24000:
            tier = 0
        elif delay < 42000:
            tier = 1
        elif stage in ('cage-load', 'cage'):
            tier = 2
        elif stage in ('chapter1', 'quest-start'):
            tier = 3
        elif stage in ('wave-start', 'wave-finish', 'battle-complete'):
            tier = 4
        else:
            tier = 5
        stages[int(row['guest_pc'], 16)] = tier
    result = dict(apk=plan['apkSHA256'], heads={})
    groups = {name: set() for name in ('shutdown', 'login', 'savedTitle', 'savedCage')}
    # FollowFrameTime in host/game_frame_rate.h calls Unity's fixed-time
    # getter and setter as soon as the first actor loads above 30 FPS.
    # Neither is exercised by the normal 30 FPS first-visit recording.
    groups['login'].update((0x84D7EDC4, 0x84D7EDF8))
    for path in extra_traces:
        with path.open(encoding='utf-8-sig') as f:
            for row in csv.DictReader(f):
                groups[row.get('stage', 'shutdown')].add(int(row['pc'], 16))
    pending = set()
    for name, entries in groups.items():
        if entries:
            result[name] = sorted(entries)
            pending.update(entries)
    order = bytearray()
    for lib in plan['libraries']:
        heads = (kit/lib['heads']).read_bytes()
        result['heads'][lib['name']] = hashlib.sha256(heads).hexdigest()
        for value in heads.split():
            pc = int(value, 0)
            order.append(stages.pop(pc, 6))
            pending.discard(pc)
    if pending or stages or set(order) != set(range(7)):
        raise ValueError('Incomplete or incompatible profile')
    result['tiers'] = base64.b64encode(zlib.compress(order, 9)).decode('ascii')
    return result


if __name__ == '__main__':
    print(json.dumps(make(Path(sys.argv[1]), Path(sys.argv[2]), map(Path, sys.argv[3:])), indent=2))
