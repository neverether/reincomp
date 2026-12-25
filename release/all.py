#!/usr/bin/env python3
"""Build, test and pack a whole desktop release with one command.

    python release/all.py VERSION            run every stage that has not passed yet
    python release/all.py VERSION --list     show the stages and what each took
    python release/all.py VERSION --redo STAGE [STAGE ...]   run these again, and all that wait for them
    python release/all.py VERSION --only STAGE [STAGE ...]   run just these
    python release/all.py VERSION --serial   one stage at a time

Stages that do not depend on each other run side by side.

VERSION must be launcher/VERSION of the commit being released; the Bunker version comes from
bunker.lock.json. Everything a release makes goes into one folder on the release drive,
<drive>/rel-VERSION (--name picks another, for a trial next to the real one):

    src/        the stage scripts of release/pipeline, with this release's versions and paths filled in
    log/        one log per stage
    state/      one file per passed stage, with how long it took
    checkout/   this commit, where release/desktop.py runs
    releases/VERSION/   the Global build, its tests' record and the publish folder

Publishing is not a stage: when every stage has passed, commit the pins and the changelog in
checkout/ and run release/desktop.py publish there.

The release machine is described by release/machine.json; besides the tools release/desktop.py
needs, its "pipeline" object names:

    drive        the release drive's folder, mounted in the container as /r
    previous     the folder with the game inputs (inputs/<region>/), mounted as /prev
    container    the Docker container with the Linux tools
    bunker_repo  a Bunker checkout that has the pinned release's tag
    references   the Linux route's reference screenshots (log/qa-sg, log/qa-sj)
"""
import argparse
import json
import shutil
import subprocess
import sys
import tarfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PIPELINE = ROOT/'release/pipeline'


def read(path):
    return json.loads(Path(path).read_text(encoding='utf-8'))


def git(*args, cwd=ROOT):
    return subprocess.run(['git', *args], cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


class Release:
    def __init__(self, version, name, machine):
        self.version = version
        self.machine_file = machine
        self.machine = read(machine)
        p = self.machine.get('pipeline')
        if not p:
            raise SystemExit(f'{machine} has no "pipeline" object (see release/all.py)')
        self.drive = Path(p['drive'])
        self.previous = Path(p['previous'])
        self.container = p['container']
        self.bunker_repo = Path(p['bunker_repo'])
        self.references = Path(p['references'])
        self.name = name or 'rel-' + version
        self.run = self.drive/self.name
        self.src, self.logs, self.state = self.run/'src', self.run/'log', self.run/'state'
        self.checkout = self.run/'checkout'
        self.out = self.run/'releases'/version
        self.inside = '/r/' + self.name             # the run folder as the container sees it
        if (ROOT/'launcher/VERSION').read_text().strip() != version:
            raise SystemExit(f'launcher/VERSION is not {version}')
        tag = read(ROOT/'bunker.lock.json')['bunker']['release']
        self.bunker = tag.removeprefix('v')
        self.commit = git('rev-parse', 'HEAD')

    # -- running things -------------------------------------------------------------------
    def log_file(self, stage):
        return self.logs/(stage + '.log')

    def call(self, stage, args, cwd=None):
        """Run one command of a stage; its output is appended to the stage's log."""
        with self.log_file(stage).open('ab') as log:
            log.write(('\n$ ' + ' '.join(map(str, args)) + '\n').encode())
            log.flush()
            env = {**__import__('os').environ, 'PYTHONUTF8': '1', 'PYTHONIOENCODING': 'utf-8',
                   'PYTHONDONTWRITEBYTECODE': '1', 'PYTHONUNBUFFERED': '1',
                   # Downloads and Go's caches are kept on the release drive between releases.
                   'REINCOMP_DOWNLOADS': str(self.drive/'cache/downloads'),
                   'REINCOMP_GO_CACHE': str(self.drive/'cache/go')}
            # The Windows native compiler helper invokes docker.exe through Go's
            # executable lookup. Give it the same Docker CLI as the pipeline.
            if sys.platform == 'win32' and (docker := shutil.which('docker.exe')):
                env['PATH'] = str(Path(docker).parent) + ';' + env.get('PATH', '')
            code = subprocess.run([str(a) for a in args], cwd=cwd, env=env, stdout=log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL).returncode
        if code:
            tail = self.log_file(stage).read_text(encoding='utf-8', errors='replace').splitlines()[-12:]
            raise SystemExit(f'{stage} failed (exit {code}); the end of {self.log_file(stage)}:\n  ' +
                             '\n  '.join(line[:200] for line in tail))

    def python(self, stage, *args, cwd=None):
        self.call(stage, [sys.executable, '-B', '-X', 'utf8', *args], cwd)

    def linux(self, stage, script, *args):
        """A stage script inside the container."""
        command = ' '.join(['bash', f'{self.inside}/src/{script}', *args])
        self.call(stage, ['docker', 'start', self.container])     # it may have been stopped since setup
        self.call(stage, ['docker', 'exec', self.container, 'bash', '-c', command])

    def powershell(self, stage, script, *args):
        self.call(stage, ['pwsh', '-NoProfile', '-File', self.src/script, *args])

    def desktop(self, stage, *args):
        self.python(stage, 'release/desktop.py', *args, cwd=self.checkout)

    # -- stages ---------------------------------------------------------------------------
    def setup(self, stage):
        if git('status', '--porcelain', '--untracked-files=no'):
            raise SystemExit('Commit or set aside the changes to tracked files first: the release is built from HEAD')
        for folder in (self.src, self.logs, self.state):
            folder.mkdir(parents=True, exist_ok=True)
        self.call(stage, ['docker', 'start', self.container])
        values = {
            'VERSION': self.version, 'BUNKER': self.bunker, 'COMMIT': self.commit, 'RUN': self.name,
            'VERSION_RE': self.version.replace('.', r'\.'), 'BUNKER_RE': self.bunker.replace('.', r'\.'),
            'DRIVE': self.drive.as_posix(), 'PREV': self.previous.as_posix(), 'PREV_NAME': self.previous.name,
            'BUNKER_REPO': self.bunker_repo.as_posix(), 'GO': str(Path(self.machine['go'])),
            'CHROME': str(Path(self.machine['edge'])), 'CONTAINER': self.container,
        }
        for source in sorted(PIPELINE.iterdir()):
            if not source.is_file():        # __pycache__ from running a script in place
                continue
            text = source.read_text(encoding='utf-8')
            for key, value in values.items():
                text = text.replace(f'@{key}@', value)
            (self.src/source.name).write_text(text, encoding='utf-8', newline='')
        tools = {k: v for k, v in self.machine.items() if k != 'pipeline'}
        tools['work'] = (self.run/'releases').as_posix()
        if not self.checkout.exists():
            self.call(stage, ['git', 'clone', '-q', '--no-local', ROOT, self.checkout])
            self.call(stage, ['git', 'remote', 'set-url', 'origin', git('remote', 'get-url', 'origin')], self.checkout)
        if git('rev-parse', 'HEAD', cwd=self.checkout) != self.commit:
            raise SystemExit(f'{self.checkout} is not at {self.commit[:12]}')
        (self.checkout/'release/machine.json').write_text(json.dumps(tools, indent=2) + '\n')
        (self.run/'machine.json').write_text(json.dumps(tools, indent=2) + '\n')
        for copy in ('reincomp', 'reincomp-build'):
            if not (self.run/copy).exists():
                self.call(stage, ['git', 'clone', '-q', '--no-local', self.checkout, self.run/copy])
        if not (self.run/'bunker').exists():
            self.call(stage, ['git', 'clone', '-q', '--no-local', self.bunker_repo, self.run/'bunker'])
        git('rev-parse', '--verify', f'refs/tags/v{self.bunker}', cwd=self.run/'bunker')
        if not (self.run/'pre29').exists():
            shutil.copytree(self.references, self.run/'pre29')
        self.desktop(stage, 'check', self.version)

    def windows_global(self, stage):
        self.desktop(stage, 'build', self.version)

    def linux_window(self, stage):
        """Build the Bunker window and its WebKit from this commit, test them, and keep that bundle.

        A release must never take a window from an earlier one: 1.3.0 to 1.9.1 did, and shipped
        without the controller fix their notes announced (issue 33).
        """
        tests = 'build/linux_player/bunker_window/tests'
        out = self.run/'window'
        out.mkdir(exist_ok=True)
        for target in ('build', 'bare'):
            self.call(stage, ['docker', 'build', '-q', '--platform', 'linux/amd64', '--target', target,
                              '-t', 'bunker-window-' + target, self.checkout/tests])
        run = ['docker', 'run', '--rm', '--platform', 'linux/amd64', '--shm-size=1g',
               '-v', f'{self.checkout.as_posix()}:/src:ro', '-v', f'{out.as_posix()}:/out']
        self.call(stage, [*run, 'bunker-window-build', 'sh', f'/src/{tests}/in-build.sh', '/out'])
        self.call(stage, [*run, 'bunker-window-bare', 'sh', f'/src/{tests}/in-bare.sh', '/out', 'bunker-window-bare'])
        self.linux(stage, 'window.sh')

    def jp_native(self, stage):
        self.linux(stage, 'job-jp-native.sh')
        with self.log_file(stage).open('a', encoding='utf-8') as log:
            log.write('\nDONE\n')       # qa-win.ps1 reads this last line

    def jp_hash(self):
        return (self.logs/'jp-native.sha256').read_text().split()[0]

    def jp_candidate(self, stage):
        jp = self.run/'japanese'
        self.python(stage, 'release/jp.py', '--kit', jp/'work-jp/site/windows-jp', '--exe', jp/'Nier Reincarnation JP.exe',
                    '--exe-sha256', self.jp_hash(), '--linux-release', jp/'linux/linux-jp-release.json',
                    '--web', self.run/'bunker/web', '--out', self.run/'candidate', cwd=self.checkout)

    def site(self, stage):
        self.linux(stage, 'buildsite.sh', 'full')
        target = self.run/'preview-full'
        target.mkdir()
        with tarfile.open(self.run/'preview-full.tar') as tar:
            tar.extractall(target, filter='data')

    def offline(self, stage):
        # The packaging checkout needs the pins that pack and jp.py just wrote.
        for name in ('release.lock.json', 'bunker.lock.json'):
            shutil.copyfile(self.checkout/name, self.run/'reincomp'/name)
        for region in ('global', 'jp'):
            self.powershell(stage, 'make-offline.ps1', '-Region', region)

    def offline_test(self, stage):
        hashes = {'global': read(self.out/'report.json')['exe']['sha256'], 'jp': self.jp_hash()}
        for region, suffix in (('global', ''), ('jp', '-jp')):
            self.powershell(stage, 'offline-qa.ps1', '-Region', region, '-Mode', 'official', '-Archive',
                            self.run/'offline'/f'reincomp-builder{suffix}-{self.version}.zip', '-ExeHash', hashes[region])

    def jp_pages(self, stage):
        jp = self.run/'japanese'
        self.python(stage, 'release/jp_pages.py', self.run/'offline'/f'reincomp-builder-jp-{self.version}.zip',
                    '--bunker', self.bunker_repo, '--jp-lock', self.run/'candidate/jp.lock.json',
                    '--out', self.run/'staged/reincomp',
                    '--linux-runtime', jp/'linux'/f'reincomp-linux-jp-x86_64-{self.version}.tar.gz',
                    '--publish-dir', self.out/'publish', cwd=self.checkout)

    def stages(self):
        """Every stage: (name, what runs it, what it waits for).

        A stage starts as soon as everything it waits for is there, so stages that do not depend
        on each other run side by side. "stage@text" waits only until that stage's log shows
        the text, for a stage that needs just the early part of another one's work.
        """
        linux, power = self.linux, self.powershell
        return [
            ('setup', self.setup, ()),
            ('windows-global', self.windows_global, ('setup',)),
            # The container's checkout is compared with the ABI the Global build generates first.
            ('linux-init', lambda s: linux(s, 'init230.sh'), ('windows-global@Previous kit',)),
            ('linux-window', self.linux_window, ('setup',)),
            ('linux-server-global', lambda s: linux(s, 'qa-server.sh'), ('linux-init',)),
            ('linux-assembly-global', lambda s: linux(s, 'lassembly.sh'), ('linux-init',)),
            ('jp-host', lambda s: self.python(s, self.src/'jp-host.py'), ('setup',)),
            ('jp-native', self.jp_native, ('jp-host', 'linux-init')),
            ('linux-server-jp', lambda s: linux(s, 'qa-server-jp.sh'), ('linux-server-global',)),
            ('linux-assembly-jp', lambda s: linux(s, 'lassembly-jp.sh'), ('linux-init',)),
            ('linux-test-global', lambda s: linux(s, 'linux130b.sh'),
             ('windows-global', 'linux-window', 'linux-server-global', 'linux-assembly-global')),
            ('linux-test-jp', lambda s: linux(s, 'linux130jp.sh'), ('jp-host', 'linux-window', 'linux-server-jp', 'linux-assembly-jp')),
            ('windows-test-global', lambda s: power(s, 'qa-win.ps1', '-Region', 'global'), ('windows-global',)),
            ('windows-test-jp', lambda s: power(s, 'qa-win.ps1', '-Region', 'jp'), ('jp-native',)),
            # The Japanese EXE is built once more with 16 shards and the link compared against the
            # browser tools. It runs beside the game tests, which do not wait for it.
            ('jp-native-check', lambda s: linux(s, 'job-jp-native-check.sh'), ('jp-native',)),
            # Packing and the files built from it wait for the Global tests only, so they overlap
            # with the Japanese Windows test. The release is ready only when every stage has passed.
            ('tested', lambda s: self.desktop(s, 'tested', self.version, 'windows', 'linux'),
             ('windows-test-global', 'linux-test-global')),
            ('pack', lambda s: self.desktop(s, 'pack', self.version), ('tested',)),
            ('jp-candidate', self.jp_candidate, ('pack', 'jp-native', 'linux-test-jp')),
            ('site', self.site, ('jp-candidate',)),
            ('offline', self.offline, ('site',)),          # the builders carry the site
            ('offline-test', self.offline_test, ('offline',)),
            ('jp-pages', self.jp_pages, ('offline-test',)),
        ]

    def ready(self, need, running):
        """Whether one thing a stage waits for is there."""
        stage, _, text = need.partition('@')
        if self.passed(stage):
            return True
        if not text or stage not in running:
            return False
        log = self.log_file(stage)
        if not log.is_file():
            return False
        with log.open('rb') as f:
            f.seek(running[stage])          # only what this attempt wrote
            return text.encode() in f.read()

    def run_all(self, serial=False):
        """Run every stage that has not passed, side by side where they allow it. False if one failed."""
        import threading
        stages = self.stages()
        waiting = [stage for stage in stages if not self.passed(stage[0])]
        running, failed, finished = {}, {}, threading.Event()

        def work(name, run):
            start = time.monotonic()
            try:
                run(name)
                (self.state/(name + '.json')).write_text(json.dumps(
                    {'seconds': round(time.monotonic() - start, 1), 'finished': time.strftime('%Y-%m-%d %H:%M:%S')}))
                print(time.strftime('%H:%M:%S'), f'passed   {name} ({time.monotonic() - start:.0f} s)', flush=True)
            except BaseException as error:      # SystemExit carries the failed command's message
                failed[name] = str(error)
                print(time.strftime('%H:%M:%S'), f'FAILED   {name}', flush=True)
            finally:
                del running[name]
                finished.set()

        self.logs.mkdir(parents=True, exist_ok=True)
        self.state.mkdir(parents=True, exist_ok=True)
        while waiting or running:
            if not failed:
                for stage in list(waiting):
                    name, run, needs = stage
                    if (serial and running) or not all(self.ready(need, running) for need in needs):
                        continue
                    waiting.remove(stage)
                    log = self.log_file(name)
                    running[name] = log.stat().st_size if log.is_file() else 0
                    print(time.strftime('%H:%M:%S'), f'started  {name}', flush=True)
                    threading.Thread(target=work, args=(name, run), daemon=True).start()
            if not running:
                break                       # a failure, or stages that can never start
            finished.wait(1)
            finished.clear()
        for name, message in failed.items():
            print(f'\n{message}')
        if waiting and not failed:
            print('These stages wait for something that did not come:', ', '.join(stage[0] for stage in waiting))
        return not failed and not waiting

    # -- bookkeeping ----------------------------------------------------------------------
    def passed(self, stage):
        mark = self.state/(stage + '.json')
        return read(mark) if mark.is_file() else None

    def report(self):
        total = 0
        for stage, *_ in self.stages():
            done = self.passed(stage)
            total += done['seconds'] if done else 0
            print(f'  {stage:24}', f'{done["seconds"]:7.0f} s' if done else '      -')
        print(f'  {"total":24} {total:7.0f} s  ({total/60:.1f} min)')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('version')
    parser.add_argument('--name', help='the run folder on the release drive (default rel-VERSION)')
    parser.add_argument('--machine', type=Path, default=ROOT/'release/machine.json')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--redo', nargs='+', metavar='STAGE')
    parser.add_argument('--only', nargs='+', metavar='STAGE')
    parser.add_argument('--serial', action='store_true', help='one stage at a time')
    a = parser.parse_args()
    release = Release(a.version, a.name, a.machine)
    stages = release.stages()
    names = [stage[0] for stage in stages]
    for name in (a.redo or []) + (a.only or []):
        if name not in names:
            parser.error(f'no stage {name}; the stages are {", ".join(names)}')
    if a.list:
        release.report()
        return
    if a.redo:
        again = set(a.redo)
        for name, _, needs in stages:       # and every stage that waits for one of them
            if again & {need.partition('@')[0] for need in needs}:
                again.add(name)
        for name in again:
            (release.state/(name + '.json')).unlink(missing_ok=True)
    print(f'reincomp {release.version} on Bunker {release.bunker} from {release.commit[:12]} in {release.run}', flush=True)
    begun = time.monotonic()
    if a.only:
        release.logs.mkdir(parents=True, exist_ok=True)
        release.state.mkdir(parents=True, exist_ok=True)
        for name, run, _ in stages:
            if name in a.only:
                print(time.strftime('%H:%M:%S'), name, flush=True)
                start = time.monotonic()
                run(name)
                (release.state/(name + '.json')).write_text(json.dumps(
                    {'seconds': round(time.monotonic() - start, 1), 'finished': time.strftime('%Y-%m-%d %H:%M:%S')}))
        release.report()
        return
    ok = release.run_all(a.serial)
    release.report()
    print(f'  this run took {(time.monotonic() - begun)/60:.1f} min by the clock')
    if not ok:
        raise SystemExit(1)
    print(f'Every stage has passed. Next: write the changelog section, commit it with the pins in '
          f'{release.checkout}, then\n  python release/desktop.py publish {release.version} --files {release.out/"publish"}')


if __name__ == '__main__':
    main()
