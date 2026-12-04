"""runtime/cheats.c: reading mods/cheats-enabled.txt.

tests/cheats_state_check.c includes cheats.c and prints the lines state_read keeps. The file is written the way
editors write it (a UTF-8 BOM, CRLF line ends, comments); every cheat in it, the first included, must come back.
Needs clang (MSYS2 UCRT64 on Windows).
"""
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BOM = b'\xef\xbb\xbf'


def clang():
    found = shutil.which('clang') or ('C:/msys64/ucrt64/bin/clang.exe' if os.name == 'nt' else None)
    return found if found and Path(found).is_file() else None


@unittest.skipUnless(clang(), 'needs clang (MSYS2 UCRT64)')
class CheatsState(unittest.TestCase):
    exe = None

    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        rt = ROOT / 'runtime'
        plat = 'win32' if os.name == 'nt' else 'linux'
        libs = ['-lwinmm', '-lbcrypt'] if os.name == 'nt' else ['-lpthread', '-lm', '-ldl']
        cls.exe = Path(cls.build.name) / ('cheats_state_check' + ('.exe' if os.name == 'nt' else ''))
        stub = []
        if os.name != 'nt':
            sdl = Path(cls.build.name) / 'sdl'
            (sdl / 'SDL3').mkdir(parents=True)
            (sdl / 'SDL3' / 'SDL_clipboard.h').write_text(
                '#include <stdbool.h>\nbool SDL_SetClipboardText(const char *t);\n')
            (sdl / 'sdl_stub.c').write_text(
                '#include <SDL3/SDL_clipboard.h>\nbool SDL_SetClipboardText(const char *t) { (void)t; return false; }\n')
            stub = [f'-I{sdl}', str(sdl / 'sdl_stub.c')]
        # cheats.c embeds the built-in cheat list with #embed, which clang 18 (the Ubuntu runner's) does not have and
        # which these tests do not read: the check includes a copy with that one line turned into a single zero byte.
        text = (rt / 'cheats.c').read_text(encoding='utf-8')
        embed = re.search(r'^#embed .*$', text, re.M)
        assert embed, 'cheats.c no longer has its #embed line: update this test'
        copy = Path(cls.build.name) / 'cheats_no_embed.c'
        copy.write_text(text[:embed.start()] + '0' + text[embed.end():], encoding='utf-8', newline='\n')
        subprocess.run([clang(), '-O1', '-Wall', '-Wextra', '-Werror=implicit-function-declaration', f'-I{rt}',
                        f'-I{rt / "platform"}', f'-DCHEATS_SOURCE="{copy.as_posix()}"', *stub,
                        str(ROOT / 'tests/cheats_state_check.c'),
                        str(rt / 'cheat_vm.c'), str(rt / f'platform/{plat}.c'), str(rt / 'platform/common.c'), *libs, '-o', str(cls.exe)],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.build.cleanup()

    def lines(self, raw):
        with tempfile.TemporaryDirectory() as mods:
            (Path(mods) / 'cheats-enabled.txt').write_bytes(raw)
            r = subprocess.run([str(self.exe), mods], capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        return [line[5:] for line in r.stdout.splitlines() if line.startswith('line ')]

    def test_plain_file(self):
        self.assertEqual(self.lines(b'Built-in\tA\nmod\tB\n'), ['Built-in|A', 'mod|B'])

    def test_bom_does_not_hide_the_first_cheat(self):
        self.assertEqual(self.lines(BOM + b'Built-in\tA\nmod\tB\n'), ['Built-in|A', 'mod|B'])

    def test_bom_with_crlf_and_comments(self):
        self.assertEqual(self.lines(BOM + b'# kept by hand\r\nBuilt-in\tA\r\nmod\tB\r\n'), ['Built-in|A', 'mod|B'])

    def test_a_repeated_cheat_counts_once(self):
        # what a build that missed the line behind the BOM left after the cheat was switched on again in the menu
        self.assertEqual(self.lines(BOM + b'Built-in\tA\nmod\tB\nBuilt-in\tA\n'), ['Built-in|A', 'mod|B'])

    def test_bom_alone_and_empty(self):
        self.assertEqual(self.lines(BOM), [])
        self.assertEqual(self.lines(b''), [])


if __name__ == '__main__':
    unittest.main()
