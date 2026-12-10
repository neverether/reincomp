"""The Linux runtime's Python never runs the system's `file` program.

platform.architecture() runs `file -b` on the interpreter, and pyfmodex and
fmod_toolkit call it when UnityPy is imported. Steam preloads its overlay
library into every child of a game it starts, `file` runs in a seccomp sandbox,
and the overlay's exit handler makes a system call the sandbox refuses, so each
start from Steam left a SIGSYS crash report for `file` (issue 21). This runtime
is x86-64 Linux only (Play.sh checks), so the answer is known.
"""
import platform
import sys

_architecture = platform.architecture


def architecture(executable=sys.executable, bits='', linkage=''):
    if executable == sys.executable and not bits and not linkage:
        return '64bit', 'ELF'
    return _architecture(executable, bits, linkage)


platform.architecture = architecture
