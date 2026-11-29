"""Simulated online's code patches stay clear of the native Online screen hooks.

jmars125/xcx-recomp#142 (Lua mod hooks for the game's Online screens) wraps the entries of a few main-module functions
with checked hooks, and its generator stops when a code patch sits on a hooked function's first instruction or on one
of the call sites it checks. Simulated online patches some of the same functions (recomp/patches-upd.txt, set
sim_online), so its sites go one instruction in: the hook runs first and our patch answers when it doesn't
(docs/sim-online/hooks.md). This check keeps it that way. Once recomp/native_ui.py exists in this tree it
reads the hooks from there; until then it uses the entries and call-site words as #142 had them on 2026-11-22.

Run: python tests/sim_online_hooks_test.py   (no game files needed)
"""
from pathlib import Path
import importlib.util
import sys

ROOT = Path(__file__).resolve().parents[1]

# #142's hook entries and the instruction words it checks (main-relative offsets), until its catalog is in the tree.
ENTRIES = (0xc89f0, 0x4e3ae4, 0x54ace0, 0xc8860, 0x717460, 0x716370, 0x9262a0, 0xc8960, 0x715e84, 0x8f0218, 0xc8908)
WORDS = (0xc89f0, 0x4e3ae4, 0x54ace0, 0xc8860, 0x717460, 0x40b93c, 0x55faf4, 0x716370, 0x8383e4, 0x78b8e0, 0x78bab0,
         0x716328, 0x716334, 0x716318, 0x7174a0, 0x9262a0, 0x716cb4, 0xc8960, 0x715e84, 0x8f0218, 0x715c80, 0x715ca0,
         0x715d74, 0xc8908, 0x838444)


def hooks():
    path = ROOT / 'recomp' / 'native_ui.py'
    if not path.exists():
        return ENTRIES, WORDS, 'the list as of #142 on 2026-11-22'
    spec = importlib.util.spec_from_file_location('native_ui', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return tuple(e for _, _, e, _ in mod.HOOKS), tuple(mod.WORDS), str(path.relative_to(ROOT))


def sites(set_name):
    out = []
    for n, line in enumerate((ROOT / 'recomp' / 'patches-upd.txt').read_text(encoding='utf-8').splitlines(), 1):
        f = line.split('#', 1)[0].split()
        if len(f) >= 5 and f[0] == 'site' and f[1] == set_name and f[2] == 'main':
            out.append((int(f[3], 16), n))
    return out


def main():
    entries, words, source = hooks()
    found = sites('sim_online')
    if not found:
        print('FAIL: no sim_online sites in recomp/patches-upd.txt')
        return 1
    bad = []
    for off, n in found:
        if any(e <= off < e + 4 for e in entries):
            bad.append(f'line {n}: main+{off:#x} is a hooked function entry')
        if off in words:
            bad.append(f'line {n}: main+{off:#x} is an instruction the hooks check')
    for b in bad:
        print('FAIL:', b)
    if not bad:
        print(f'ok: {len(found)} sim_online sites clear of {len(entries)} hook entries ({source})')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
