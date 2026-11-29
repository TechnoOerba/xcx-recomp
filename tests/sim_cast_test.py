"""runtime/sim_cast.c through tests/sim_cast_check.c: Living Mira's built-in cast (tools/data/sim-online/cast.txt)
and the content packs of tests/data/sim-online-packs merged over it, the broken ones skipped whole. No game files.

    python tests/sim_cast_test.py          (needs clang: MSYS2 UCRT64, or XCX_CLANG=<path to clang>; it skips without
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


class SimCast(unittest.TestCase):
    def test_check(self):
        cc = clang()
        if not cc:
            if os.environ.get('XCX_REQUIRE_CLANG'):
                self.fail('no clang (XCX_CLANG)')
            self.skipTest('no clang')
        work = ROOT / 'build' / 'test' / 'sim_cast'
        mods = work / 'mods'
        shutil.rmtree(mods, ignore_errors=True)
        shutil.copytree(ROOT / 'tests' / 'data' / 'sim-online-packs', mods)
        exe = work / ('sim_cast_check.exe' if os.name == 'nt' else 'sim_cast_check')
        env = dict(os.environ)
        if os.name == 'nt':
            env['PATH'] = str(Path(cc).parent) + os.pathsep + env.get('PATH', '')
        for opt in ('-O0', '-O2'):
            subprocess.run([cc, opt, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'runtime'),
                            str(ROOT / 'tests' / 'sim_cast_check.c'), '-o', str(exe)], check=True, env=env)
            r = subprocess.run([str(exe), str(mods)], capture_output=True, text=True, env=env)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            print(opt, r.stdout.splitlines()[0])


if __name__ == '__main__':
    unittest.main()
