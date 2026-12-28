"""runtime/coop_transport.c through tests/coop_transport_check.c: the co-op transport on its two backends, with real UDP
sockets on 127.0.0.1 and real threads. Four games in one process join a room, send each other messages of every size
class (split and joined), and leave; a message to all; the packet budget per pass; what the hub drops, seen from the
receiving game; a member that leaves, one that falls silent and a hub that never answers; a game that does not poll
while it loads; a queue that overflows; a second room on the same port. On dtls also another secret, a member that
lies about who it is, someone on the way who reads, repeats and makes up datagrams, networks that lose and reorder,
a cut between two members, and a creator that falls silent. No game files.

The check's steps are in parts that need nothing of each other. Each part is a test here, with a process, rooms and
ports of its own, and several run side by side: nearly all of their time is waiting for a member to be given up.

    python tests/coop_transport_test.py   (needs clang: MSYS2 UCRT64, or XCX_CLANG=<path to clang>; it skips without
                                            one, unless XCX_REQUIRE_CLANG=1, as on CI, makes that a failure)
"""
import os
import re
import shutil
import subprocess
import sys
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tests'))
import mbedtls_units  # noqa: E402
from side_by_side import load_tests  # noqa: E402,F401

LEVELS = ('-O0', '-O2')
# The parts of each backend, as `coop_transport_check BACKEND parts` lists them, in the order they start: longest first.
PARTS = (('dtls', 'bad_network'), ('loopback', 'room'), ('dtls', 'room'), ('dtls', 'creator_silent'),
         ('loopback', 'fake_hub'), ('dtls', 'cut'), ('dtls', 'liar'), ('dtls', 'secret'), ('dtls', 'on_the_way'))
# The part whose steps open sockets on every network, not only on 127.0.0.1: Windows Firewall asks once for each path of
# a program that does, so both levels run it under one name (test_every_network).
EVERY_NETWORK = ('dtls', 'every_network')


def clang():
    found = shutil.which(os.environ.get('XCX_CLANG', '')) or os.environ.get('XCX_CLANG') or shutil.which('clang') or \
        ('C:/msys64/ucrt64/bin/clang.exe' if os.name == 'nt' else None)
    return found if found and Path(found).is_file() else None


def symbolized(cc, exe, out):
    """The check's output, with the function and line after each `exe+0x...` of a crash report when a symbolizer is
    found beside clang or on PATH (llvm-symbolizer, else addr2line); as it was without one."""
    offsets = re.findall(r'exe\+(0x[0-9a-f]+)', out)
    tool = next((t for t in (shutil.which('llvm-symbolizer', path=str(Path(cc).parent)), shutil.which('llvm-symbolizer'),
                             shutil.which('addr2line')) if t), None)
    if not offsets or not tool:
        return out
    if os.name == 'nt':
        # A PE file's offsets count from its image base, which the symbolizers want added
        base = 0x140000000
        with open(exe, 'rb') as f:
            head = f.read(1024)
        pe = int.from_bytes(head[0x3c:0x40], 'little')
        if head[pe:pe + 4] == b'PE\0\0' and head[pe + 24:pe + 26] == b'\x0b\x02':
            base = int.from_bytes(head[pe + 48:pe + 56], 'little')
    else:
        base = 0
    # A return address is the instruction after the call: one byte back names the call's own line
    addrs = [hex(int(o, 16) + base - (i > 0)) for i, o in enumerate(offsets)]
    args = [tool, '--obj', str(exe), '-f', '-C', '--output-style=GNU'] if 'llvm' in Path(tool).name else \
        [tool, '-e', str(exe), '-f', '-C']
    r = subprocess.run(args + addrs, capture_output=True, text=True, timeout=120)
    lines = r.stdout.split('\n')
    places = [f'{lines[2 * i]} {lines[2 * i + 1]}' for i in range(min(len(addrs), len(lines) // 2))]
    return out + '\n' + '\n'.join(f'  {o}: {p}' for o, p in zip(offsets, places))


class CoopTransport(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = cc = clang()
        if not cc:
            if os.environ.get('XCX_REQUIRE_CLANG'):
                raise AssertionError('no clang (XCX_CLANG)')
            raise unittest.SkipTest('no clang')
        work = ROOT / 'build' / 'test' / 'coop_transport'
        work.mkdir(parents=True, exist_ok=True)
        cls.env = env = dict(os.environ)
        if os.name == 'nt':
            env['PATH'] = str(Path(cc).parent) + os.pathsep + env.get('PATH', '')
            plat = 'win32.c'
            libs = ['-lpdh', '-lbcrypt', '-lpsapi', '-lshell32', '-lwinmm', '-lntdll', '-lws2_32']
        else:
            plat = 'linux.c'
            libs = ['-lpthread', '-ldl', '-lm']
        rt = ROOT / 'runtime'
        # the game is left out: the check stubs the one call the platform file makes into it
        sources = [ROOT / 'tests' / 'coop_transport_check.c', rt / 'coop_transport.c', rt / 'coop_hub.c',
                   rt / 'coop_wire.c', rt / 'platform' / 'udp.c', rt / 'platform' / plat, rt / 'platform' / 'common.c']
        sources.append(rt / 'coop_link.c')
        library = mbedtls_units.build(cc, work, env)
        include = [f'-I{d}' for d in mbedtls_units.INCLUDES]
        cls.exes = {opt: work / f'coop_transport_check_{opt[1:]}{".exe" if os.name == "nt" else ""}' for opt in LEVELS}

        def compile_at(opt):
            # -g: a crash report names functions and lines (symbolized)
            subprocess.run([cc, opt, '-g', '-std=gnu11', '-Wall', '-Wno-unused-function', '-I', str(rt),
                            *include, *map(str, sources), *library, '-o', str(cls.exes[opt]), *libs],
                           check=True, env=env, cwd=ROOT)

        with ThreadPoolExecutor() as pool:
            list(pool.map(compile_at, LEVELS))

    def check(self, opt, backend, part, exe=None):
        exe = exe or self.exes[opt]
        r = subprocess.run([str(exe), backend, part], capture_output=True, text=True, env=self.env, timeout=600)
        self.assertEqual(r.returncode, 0, symbolized(self.cc, exe, r.stdout) + r.stderr)
        print(f'{opt} {r.stdout.splitlines()[-1]}\n', end='')

    def test_every_network(self):
        exe = self.exes['-O0'].with_name('coop_transport_check' + self.exes['-O0'].suffix)
        for opt in LEVELS:
            shutil.copy2(self.exes[opt], exe)
            self.check(opt, *EVERY_NETWORK, exe)

    def test_parts(self):
        """Every part the check has is run by a test of this class."""
        for opt in LEVELS:
            for backend in ('loopback', 'dtls'):
                r = subprocess.run([str(self.exes[opt]), backend, 'parts'], capture_output=True, text=True,
                                   env=self.env, timeout=60)
                self.assertEqual((r.returncode, sorted(r.stdout.split())),
                                 (0, sorted(p for b, p in (*PARTS, EVERY_NETWORK) if b == backend)), r.stderr)


def add_tests():
    # unittest starts tests by name: the number puts the longest first
    for i, (opt, backend, part) in enumerate((opt, *p) for p in PARTS for opt in LEVELS):
        def test(self, args=(opt, backend, part)):
            self.check(*args)
        setattr(CoopTransport, f'test_{i:02}_{backend}_{part}_{opt[1:]}', test)


add_tests()


if __name__ == '__main__':
    unittest.main()
