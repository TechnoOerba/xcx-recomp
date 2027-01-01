"""runtime/mod_features.h lists each feature a mod can switch that the game's code asks for, and none that nothing asks for.

    python tests/mod_features_test.py -v
"""
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RUNTIME = ROOT / 'runtime'
SKIP = {'mod_state.c', 'mod_state.h', 'mod_switch.c', 'mod_switch.h'}   # the calls themselves


def listed():
    text = (RUNTIME / 'mod_features.h').read_text(encoding='utf-8')
    return dict(re.findall(r'\{"([a-z][a-z0-9._-]*)", ([01])\}', text))


def asked():
    """The names in ModSwitch's .feature and in the calls of mod_state_feature, a macro's name looked up."""
    files = {p.relative_to(RUNTIME).as_posix(): p.read_text(encoding='utf-8') for p in RUNTIME.rglob('*')
             if p.suffix in ('.c', '.h', '.cpp', '.inc') and p.name not in SKIP}
    macros = {name: value for text in files.values() for name, value in re.findall(r'#define (\w+) +"([^"]*)"', text)}
    found, unread = {}, []
    for path, text in files.items():
        text = re.sub(r'//[^\n]*', '', text)
        asks = re.findall(r'\bmod_state_feature\(\s*([^,)]+)', text)
        switches = re.findall(r'\bModSwitch\s+\w+(?:\[\w*\])?\s*=\s*\{([^}]*)\}', text)
        for body in switches:
            named = re.search(r'\.feature\s*=\s*([^,]+)', body)
            asks.append(named[1] if named else body.split(',')[0])
        for what in map(str.strip, asks):
            name = what[1:-1] if re.fullmatch(r'"[^"]*"', what) else macros.get(what)
            if name is None:
                unread.append((path, what))
            else:
                found.setdefault(name, path)
    return found, unread


class ModFeaturesTest(unittest.TestCase):
    def test_the_list_is_what_the_code_asks_for(self):
        found, unread = asked()
        self.assertEqual(unread, [])   # write the name out, or as a #define of its own, so it is found here
        self.assertEqual(sorted(listed()), sorted(found), 'runtime/mod_features.h and the code differ')

    def test_our_folders_name_known_features(self):
        for path in sorted((ROOT / 'tools/data/builtin-mods').glob('*/mod.json')):
            names = json.loads(path.read_text(encoding='utf-8')).get('features', [])
            self.assertEqual([n for n in names if n not in listed()], [], path.parent.name)


if __name__ == '__main__':
    unittest.main()
