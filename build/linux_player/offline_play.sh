#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
if [[ $(uname -sm) != 'Linux x86_64' ]]; then
    echo 'This build requires x86-64 Linux.' >&2
    exit 1
fi
mkdir -p .reincomp
exec 9>.reincomp/play.lock
flock -n 9 || { echo 'This installation is already running.' >&2; exit 1; }
if [[ ! -e .reincomp/launcher.json ]]; then
    printf '%s\n' '{"updates":false,"autoInstall":false}' > .reincomp/launcher.json
fi
exec "$PWD/@RUNTIME@/launcher" "$@"
