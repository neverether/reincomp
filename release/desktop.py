"""Build a reincomp desktop release on the release machine.

    python release/desktop.py check 0.6.1
    python release/desktop.py build 0.6.1

check  The versions agree before anything is built: launcher/VERSION is the new
       version and has no tag yet, bunker.lock.json names the Bunker release to
       ship and its commit, the checkout is clean, and release.lock.json still
       describes the previous release, whose kit is downloaded and checked.
build  The Windows player is built from source with build/portable.py's steps
       in release mode: the previous release's kit with every project-owned file
       rebuilt from this checkout and the pinned Bunker release, linked into the
       EXE the web builder would make. The kit and the launcher are checked
       (check_player.py) and report.json names every file that differs from the
       previous release, with the EXE's SHA-256 and size.

Machine paths (APK, master, Unity, LLVM, Go, Node, Edge, MinGW) come from
release/machine.json (kept on the release machine; see machine.example.json),
or from the file given with --machine. Work goes to
<work>/<version>, which must not exist yet: every release starts clean.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/'build'), str(ROOT/'build/native_player'), str(ROOT/'recompiler/web')]

TOOLS = ('apk', 'master', 'unity_player', 'llvm', 'cxx', 'go', 'node', 'edge')


def read(path):
    return json.loads(Path(path).read_bytes())


def git(*args):
    result = subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, text=True)
    if result.returncode:
        # A checkout made over an elevated SSH session belongs to Administrators,
        # and git refuses it to the user a scheduled task runs as.
        raise SystemExit(f'git {" ".join(args)} failed:\n{result.stderr.strip()}')
    return result.stdout.strip()


def log(message):
    print(time.strftime('%H:%M:%S'), message, flush=True)


def machine(path):
    """The release machine's tools, each checked to exist."""
    config = read(path)
    tools = {}
    for name in TOOLS:
        value = config.get(name)
        if not value:
            raise SystemExit(f'{path} names no {name}')
        if '*' in value:
            found = sorted(Path(value).parent.glob(Path(value).name))
            if len(found) != 1:
                raise SystemExit(f'{name}: expected one match for {value}, found {len(found)}')
            value = found[0]
        value = Path(value)
        if not value.exists():
            raise SystemExit(f'{name} not found: {value}')
        tools[name] = value.resolve()
    tools['work'] = Path(config.get('work', 'build-output/releases')).resolve()
    tools['jobs'] = int(config.get('jobs', min(8, os.cpu_count() or 2)))
    return tools


def check(version):
    """Return the release's facts, or stop with what is wrong."""
    problems = []
    if not re.fullmatch(r'\d+\.\d+\.\d+', version):
        raise SystemExit('Give the version as X.Y.Z')
    if (ROOT/'launcher/VERSION').read_text().strip() != version:
        problems.append(f'launcher/VERSION is {(ROOT/"launcher/VERSION").read_text().strip()}, not {version}: bump it first '
                        '(the launcher embeds it)')
    if git('tag', '--list', 'v'+version):
        problems.append(f'v{version} is already tagged')
    if git('status', '--porcelain', '--untracked-files=no'):
        problems.append('the checkout has uncommitted changes')
    bunker = read(ROOT/'bunker.lock.json')['bunker']
    remote = subprocess.run(['git', 'ls-remote', bunker['repository'], f'refs/tags/{bunker["release"]}^{{}}',
                             f'refs/tags/{bunker["release"]}'], capture_output=True, text=True)
    commits = {line.split()[1]: line.split()[0] for line in remote.stdout.splitlines()}
    tagged = commits.get(f'refs/tags/{bunker["release"]}^{{}}') or commits.get(f'refs/tags/{bunker["release"]}')
    if tagged != bunker['commit']:
        problems.append(f'bunker.lock.json pins {bunker["release"]} at {bunker["commit"]}, but the tag is at {tagged}')
    portable = read(ROOT/'release.lock.json')['portable']
    kit = bunker['browserKit']['file']
    previous = re.fullmatch(r'bunker-windows-browser-(.+)-reincomp-(.+)\.zip', kit)
    if not previous:
        problems.append('bunker.lock.json browserKit does not name a release kit: ' + kit)
    elif not git('tag', '--list', 'v'+previous[2]):
        problems.append(f'the previous kit is reincomp {previous[2]}, which has no tag')
    if problems:
        raise SystemExit('Not ready to build:\n- ' + '\n- '.join(problems))
    return {'version': version, 'commit': git('rev-parse', 'HEAD'), 'bunker': bunker['release'].removeprefix('v'),
            'bunkerCommit': bunker['commit'], 'previous': {'reincomp': previous[2], 'bunker': previous[1], 'kit': kit,
            'exeSHA256': portable['sha256']}}


def build(version, tools):
    facts = check(version)
    out = tools['work']/version
    if out.exists():
        raise SystemExit(f'{out} exists: every release starts from an empty folder')
    out.mkdir(parents=True)
    work = out/'work'
    from types import SimpleNamespace
    from generate_abi import generate
    from native_release import MASTER_HASH, prepare_windows_pod_files
    from portable_host import build_go, build_native, dependencies, prepare_site, public_bunker, run
    from portable_inputs import digest, prepare
    from check_player import check_kit, check_windowed
    if digest(tools['master']) != MASTER_HASH:
        raise SystemExit('Expected the original Global master 20240404193219.bin.e')
    a = SimpleNamespace(**{name: tools[name] for name in TOOLS}, unity_symbols=None, jobs=tools['jobs'])
    log(f'reincomp {version} on Bunker {facts["bunker"]} from {facts["commit"][:12]}; previous {facts["previous"]["reincomp"]}')
    log('ABI from the APK and the Unity player')
    abi = work/'generated/abi'
    generate(a.apk, a.unity_player, a.llvm, abi, None)
    log('Previous kit ' + facts['previous']['kit'])
    site = prepare(work)
    windows = site/'windows'
    log('Bunker ' + facts['bunker'])
    bunker = public_bunker(work)
    release = work/'release'
    dependencies(windows, release)
    log('Go: Bunker server, archive helper, launcher')
    build_go(bunker, work, a.go, release/'game')
    check_windowed((work/'launcher.exe').read_bytes())
    prepare_windows_pod_files(release/'pods', bunker)
    log('Native: host objects, player DLLs, adapter')
    build_native(a, work, bunker, release, abi)
    log('Kit')
    report = prepare_site(a, work, windows, bunker, release, verify=False)
    check_kit(windows)
    log('EXE (browser link)')
    exe = out/'Nier Reincarnation.exe'
    run(a.node, ROOT/'build/portable_web.cjs', site, a.apk, a.master, exe, a.edge, a.jobs, 'new')
    facts.update(exe={'sha256': digest(exe), 'size': exe.stat().st_size},
                 kitManifestSHA256=digest(windows/'kit.json'), **report)
    (out/'report.json').write_text(json.dumps(facts, indent=2) + '\n')
    summary(facts)
    return facts


def summary(facts):
    print(f'\nreincomp {facts["version"]} on Bunker {facts["bunker"]}, against {facts["previous"]["reincomp"]}:')
    for kind in ('changed', 'added', 'removed'):
        names = facts.get(kind) or []
        print(f'  {kind} player files ({len(names)}):', *names[:60], sep='\n    ' if names else ' ')
        if len(names) > 60:
            print(f'    ... and {len(names) - 60} more (report.json)')
    print(f'  rebuilt link objects that changed ({len(facts.get("hostObjects", {}))}):',
          *sorted(facts.get('hostObjects', {})), sep='\n    ')
    print(f'  EXE SHA-256 {facts["exe"]["sha256"]}, {facts["exe"]["size"]:,} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('stage', choices=('check', 'build'))
    parser.add_argument('version')
    parser.add_argument('--machine', type=Path, default=ROOT/'release/machine.json')
    a = parser.parse_args()
    if a.stage == 'check':
        facts = check(a.version)
        print(json.dumps(facts, indent=2))
        return
    if os.name != 'nt' or sys.version_info < (3, 12):
        raise SystemExit('Build on Windows with Python 3.12 or newer')
    build(a.version, machine(a.machine))


if __name__ == '__main__':
    main()
