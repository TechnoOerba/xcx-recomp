"""kern_ap_stub (runtime/kernel.c), which an interrupted game thread runs: a --cpu x86-64-v2 build of kernel.c has no AVX
instruction, as a CPU of that level may have none, and at both levels the stub gives back every register it must keep
(tests/ap_stub_check.c). No game files.

    python tests/ap_stub_test.py           (needs clang: MSYS2 UCRT64, or XCX_CLANG=<path to clang>; it skips without
                                            one, unless XCX_REQUIRE_CLANG=1, as on CI, makes that a failure)
"""
import os
import platform
import re
import shutil
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / 'build' / 'test' / 'ap_stub'
# an operand of an AVX or AVX-512 register, or a VEX-encoded mnemonic (verr and verw are not)
AVX = re.compile(r'%[yz]mm|^\s*v(?!err|erw)[a-z0-9]+\s', re.M)


def clang():
    # XCX_CLANG may be a path or a name on PATH (CI's Linux job gives just 'clang')
    found = shutil.which(os.environ.get('XCX_CLANG', '')) or os.environ.get('XCX_CLANG') or shutil.which('clang') or \
        ('C:/msys64/ucrt64/bin/clang.exe' if os.name == 'nt' else None)
    return found if found and Path(found).is_file() else None


@unittest.skipUnless(platform.machine().lower() in ('amd64', 'x86_64'), 'x86-64 only')
class ApStub(unittest.TestCase):
    def setUp(self):
        self.cc = clang()
        if not self.cc:
            if os.environ.get('XCX_REQUIRE_CLANG'):   # CI: a skip would be a pass that tested nothing
                self.fail('no clang (XCX_CLANG)')
            self.skipTest('no clang')
        WORK.mkdir(parents=True, exist_ok=True)
        self.env = dict(os.environ)
        if os.name == 'nt':
            self.env['PATH'] = str(Path(self.cc).parent) + os.pathsep + self.env.get('PATH', '')

    def kernel_asm(self, level):
        """kernel.c compiled to assembly with the flags of build_game.py's RT_FLAGS that matter here."""
        out = WORK / f'kernel-{level}.s'
        subprocess.run([self.cc, '-S', '-O2', '-fno-strict-aliasing', f'-march={level}', '-I', str(ROOT / 'runtime'),
                        str(ROOT / 'runtime' / 'kernel.c'), '-o', str(out)], check=True, env=self.env)
        return out.read_text(encoding='utf-8', errors='replace')

    def stub(self, asm):
        m = re.search(r'^\s*\.globl\s+kern_ap_stub\b.*?(?:\.seh_endproc|\.size\s+kern_ap_stub[^\n]*)\n', asm, re.M | re.S)
        self.assertIsNotNone(m, 'no kern_ap_stub in the assembly')
        # the note: a .s file without it asks GNU ld for an executable stack
        note = '' if os.name == 'nt' else '.section .note.GNU-stack,"",@progbits\n'
        return '.text\n' + m.group(0) + note

    def test_v2_has_no_avx(self):
        asm = self.kernel_asm('x86-64-v2')
        self.assertIn('%xmm15', self.stub(asm))
        self.assertEqual(AVX.findall(asm), [])

    def test_v3_keeps_the_upper_halves(self):
        self.assertIn('%ymm15', self.stub(self.kernel_asm('x86-64-v3')))

    def round_trip(self, level):
        s = WORK / f'stub-{level}.s'
        s.write_text(self.stub(self.kernel_asm(level)), encoding='utf-8')
        exe = WORK / f'check-{level}{".exe" if os.name == "nt" else ""}'
        subprocess.run([self.cc, '-O1', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-mno-red-zone', f'-march={level}',
                        str(ROOT / 'tests' / 'ap_stub_check.c'), str(s), '-o', str(exe)], check=True, env=self.env)
        r = subprocess.run([str(exe)], capture_output=True, text=True, env=self.env)
        print(level, r.stdout.strip().splitlines()[-1] if r.stdout.strip() else '')
        if r.returncode == 77:
            self.skipTest('this CPU has no AVX2')
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_round_trip_v2(self):
        self.round_trip('x86-64-v2')

    def test_round_trip_v3(self):
        self.round_trip('x86-64-v3')


if __name__ == '__main__':
    unittest.main()
