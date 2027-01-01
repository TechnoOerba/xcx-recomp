"""The main menu's Online > Disconnect (runtime/coop_disconnect.c) through tests/coop_disconnect_check.c, with the game's
confirm box as a stand-in: the row is there only in a squad and gray in split screen; the box has the words for who
leaves, and only its first choice leaves; nothing opens when the squad ended meanwhile. No game files.

    python tests/coop_disconnect_test.py  (needs clang: MSYS2 UCRT64, or XCX_CLANG=<path to clang>; it skips without
                                            one, unless XCX_REQUIRE_CLANG=1, as on CI, makes that a failure)
"""
import os
import shutil
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def clang():
    found = shutil.which(os.environ.get('XCX_CLANG', '')) or os.environ.get('XCX_CLANG') or shutil.which('clang') or \
        ('C:/msys64/ucrt64/bin/clang.exe' if os.name == 'nt' else None)
    return found if found and Path(found).is_file() else None


class CoopDisconnect(unittest.TestCase):
    def test_check(self):
        cc = clang()
        if not cc:
            if os.environ.get('XCX_REQUIRE_CLANG'):
                self.fail('no clang (XCX_CLANG)')
            self.skipTest('no clang')
        work = ROOT / 'build' / 'test' / 'coop_disconnect'
        work.mkdir(parents=True, exist_ok=True)
        exe = work / ('coop_disconnect_check.exe' if os.name == 'nt' else 'coop_disconnect_check')
        env = dict(os.environ)
        if os.name == 'nt':
            env['PATH'] = str(Path(cc).parent) + os.pathsep + env.get('PATH', '')
        rt = ROOT / 'runtime'
        # the check includes coop_disconnect.c itself
        sources = [ROOT / 'tests' / 'coop_disconnect_check.c']
        for opt in ('-O0', '-O2'):
            # the layout the release build of the runtime has: an address it doesn't know fails here too
            subprocess.run([cc, opt, '-std=gnu11', '-D_GNU_SOURCE', '-Wall', '-Wno-unused-function',
                            '-I', str(ROOT / 'tools' / 'runtime-layout'), '-I', str(rt), *map(str, sources),
                            *([] if os.name == 'nt' else ['-lm']), '-o', str(exe)], check=True, env=env, cwd=ROOT)
            r = subprocess.run([str(exe)], capture_output=True, text=True, env=env, timeout=120)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            print(opt, r.stdout.splitlines()[-1])


if __name__ == '__main__':
    unittest.main()
