"""tools/cheats.py clashes(): the pairs of code cheats that replace one instruction and cannot act together.

Hand-made cheats with their sites and writes filled in, as classify() leaves them; convert() is replaced where a case
needs the words a set of writes gives, so no game files are read.
"""
import sys
import types
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
try:
    import lz4.block  # noqa: F401  (recomp/nso.py reads NSOs with it; these tests never do)
except ImportError:
    lz4 = types.ModuleType('lz4')
    lz4.block = types.ModuleType('lz4.block')
    sys.modules['lz4'], sys.modules['lz4.block'] = lz4, lz4.block
import cheats  # noqa: E402

SITE = 0x1000


def cheat(name, sites, writes, kind='code'):
    c = cheats.Cheat(name, False, 1)
    c.key = cheats.fnv(f'test/{name}'.encode())
    c.kind, c.sites, c.writes = kind, sites, writes
    return c


def names(pairs):
    return [(a.name, b.name) for a, b in pairs]


class Clashes(unittest.TestCase):
    def setUp(self):
        self.convert = cheats.convert

    def tearDown(self):
        cheats.convert = self.convert

    def test_caves_that_disagree_on_a_word(self):
        # Damage Dealt x4 and One-Hit Kill: one branch into the cave, whose multiplier word each sets its own way
        x4 = cheat('x4', {SITE: [1, 2, 3]}, {SITE: 9, 0x9000: 0x4B130AF9})
        kill = cheat('kill', {SITE: [1, 2, 4]}, {SITE: 9, 0x9000: 0x4B1702F9})
        self.assertEqual(names(cheats.clashes(None, [x4, kill], [])), [('x4', 'kill')])

    def test_the_same_words_are_no_clash(self):
        a = cheat('a', {SITE: [1, 2]}, {SITE: 1})
        b = cheat('b', {SITE: [1, 2], SITE + 4: [5]}, {SITE: 1, SITE + 4: 5})
        self.assertEqual(cheats.clashes(None, [a, b], []), [])

    def test_a_combination_holds_both(self):
        hp = cheat('hp', {SITE: [1, 2]}, {SITE: 9, 0x9000: 1})
        tp = cheat('tp', {SITE: [1, 3]}, {SITE: 9, 0x9004: 2})
        combos = [('K', [hp, tp], SITE, [1, 2, 3])]
        self.assertEqual(cheats.clashes(None, [hp, tp], combos), [])

    def test_a_larger_combination_does_not_cover_a_pair(self):
        # a combination of three runs only while all three are on: with two of them on, the first one's words run
        cheats.convert = lambda main, writes, shared=None: {SITE: [1, 2, 3]}
        hp = cheat('hp', {SITE: [1, 2]}, {SITE: 9, 0x9000: 1})
        tp = cheat('tp', {SITE: [1, 3]}, {SITE: 9, 0x9004: 2})
        third = cheat('third', {SITE: [1, 4]}, {SITE: 9, 0x9008: 3})
        combos = [('K', [hp, tp, third], SITE, [1, 2, 3, 4])]
        self.assertEqual(names(cheats.clashes(None, [hp, tp, third], combos)),
                         [('hp', 'tp'), ('hp', 'third'), ('tp', 'third')])

    def test_the_first_already_does_both(self):
        # Infinite HP and Damage Dealt x4 at their shared branch: Infinite HP's words hold the cave with its own store
        # filled in, the words of both together; the patch file runs the first one, so nothing is lost there
        cheats.convert = lambda main, writes, shared=None: {SITE: [1, 2, 7]}
        hp = cheat('hp', {SITE: [1, 2, 7]}, {SITE: 9, 0x9000: 7})
        x4 = cheat('x4', {SITE: [1, 2, 0]}, {SITE: 9})
        self.assertEqual(cheats.clashes(None, [hp, x4], []), [])

    def test_the_first_lacks_the_second(self):
        cheats.convert = lambda main, writes, shared=None: {SITE: [1, 2, 7]}
        x4 = cheat('x4', {SITE: [1, 2, 0]}, {SITE: 9})
        hp = cheat('hp', {SITE: [1, 2, 7]}, {SITE: 9, 0x9000: 7})
        self.assertEqual(names(cheats.clashes(None, [x4, hp], [])), [('x4', 'hp')])

    def test_writes_that_do_not_convert(self):
        def refuse(main, writes, shared=None):
            raise ValueError('no')
        cheats.convert = refuse
        a = cheat('a', {SITE: [1]}, {SITE: 1})
        b = cheat('b', {SITE: [2]}, {SITE + 4: 2})
        self.assertEqual(names(cheats.clashes(None, [a, b], [])), [('a', 'b')])

    def test_only_code_cheats_and_each_pair_once(self):
        # steps of one cheat: every pair of them; a button cheat's set is switched by its buttons, not counted here
        steps = [cheat(f'exp{n}', {SITE: [n], SITE + 8: [n]}, {SITE: n, SITE + 8: n}) for n in (5, 10, 40)]
        key = cheat('key', {SITE: [99]}, {SITE: 99}, kind='key')
        self.assertEqual(names(cheats.clashes(None, steps + [key], [])),
                         [('exp5', 'exp10'), ('exp5', 'exp40'), ('exp10', 'exp40')])


if __name__ == '__main__':
    unittest.main()
