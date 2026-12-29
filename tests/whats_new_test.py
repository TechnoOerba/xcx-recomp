"""Changelog fragments -> release-notes.json (tools/gather_changelog.py --release) -> <game folder>/whats-new.json
(installer/whats_new.py, called by Setup's cleanup step). No game files, no game boot.

    python tests/whats_new_test.py
"""
import io
import json
import sys
import tempfile
import os
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT))
import gather_changelog as gc  # noqa: E402
import make_release as mr  # noqa: E402
from installer import whats_new  # noqa: E402

FRAGMENTS = {
    '261.md': 'area: Graphics\nhighlight: Bloom\nsetting: XCX_BLOOM\n'
              '- A Bloom setting on the Graphics tab (#261, by TechnoOerba)\n- Bloom follows the sun (#261, by WarpedEdge)\n',
    '204.md': 'area: Game and menus\n- 30 manual save slots as pages (#204, by WarpedEdge)\n',
    '300.md': 'area: Crashes\n- Crash after landing (#300, #232)\n',
    '301.md': 'area: Internal\n- Faster tests (#301, by Helper)\n',
    '305.md': 'area: Documentation\n- A page about fog (#305, by Writer)\n',
    '302.md': 'area: Mods\nhighlight: Mod folders\n- Mods load from subfolders (#302, by technooerba, Fainted93)\n',
}

# changelog/highlights.md: what a release puts at the top of the window
HIGHLIGHTS = '''# why Bloom comes first: a note for whoever edits this
notice: Keep your install folder
Updates use the game files in it.
It also works for a second PC.

card: Bloom
setting: XCX_BLOOM
Bright lights glow: windows, lava and Skell engines.

card: Mod folders
opens: catalog
Mods load from subfolders.

also: 30 save slots
setting: XCX_MENU_LANG
Ten to a page
also: Target Lines
opens: mod:target-lines
Lines show who aims at whom
also: Faster loads
About a second shorter
'''


class Release:
    """A temporary repository: changelog/, CHANGELOG.md and the notes file, then Setup's side."""

    def __init__(self, files):
        self.tmp = tempfile.TemporaryDirectory()
        self.base = Path(self.tmp.name)
        self.dir = self.base / 'changelog'
        self.dir.mkdir()
        for name, text in files.items():
            (self.dir / name).write_text(text, encoding='utf-8')
        self.notes = self.base / 'release-notes.json'

    def release(self, version='0.2.1', out=None):
        err = out if out is not None else io.StringIO()
        with redirect_stdout(io.StringIO()), redirect_stderr(err):
            return gc.main(['--release', version, '--dir', str(self.dir), '--changelog', str(self.base / 'CHANGELOG.md'),
                            '--notes', str(self.notes)])

    def install(self, release='0.2.1+973c626', dev=False, carry=True):
        """Setup on a folder: the release folder holds the notes when carry, the game folder is returned."""
        pkg, game = self.base / 'pkg', self.base / 'game'
        pkg.mkdir(exist_ok=True)
        game.mkdir(exist_ok=True)
        (pkg / 'release-notes.json').unlink(missing_ok=True)
        if carry and self.notes.is_file():
            (pkg / 'release-notes.json').write_bytes(self.notes.read_bytes())
        layout = SimpleNamespace(root=pkg, dev=dev, release=release)
        return whats_new.write(layout, game), game / 'whats-new.json'

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.tmp.cleanup()


class NotesTest(unittest.TestCase):
    def test_fragments_to_whats_new_json(self):
        with Release(FRAGMENTS) as r:
            self.assertEqual(r.release(), 0)
            self.assertEqual(r.install()[0], 'written')
            got = json.loads(r.install()[1].read_text(encoding='utf-8'))
        self.assertEqual(got['version'], '0.2.1')
        self.assertEqual([s['name'] for s in got['sections']], ['Crashes', 'Graphics', 'Game and menus', 'Mods'])
        graphics = next(s for s in got['sections'] if s['name'] == 'Graphics')
        self.assertEqual(graphics['lines'], ['A Bloom setting on the Graphics tab', 'Bloom follows the sun'])
        self.assertEqual(next(s for s in got['sections'] if s['name'] == 'Crashes')['lines'], ['Crash after landing'])

    def test_the_highlights_file_reaches_the_game_folder(self):
        with Release(dict(FRAGMENTS, **{'highlights.md': HIGHLIGHTS})) as r:
            self.assertEqual(r.release(), 0)
            self.assertEqual(r.install()[0], 'written')
            got = json.loads(r.install()[1].read_text(encoding='utf-8'))
            self.assertFalse((r.dir / 'highlights.md').exists())   # the next release picks its own
        self.assertEqual(got['notice'], {'title': 'Keep your install folder',
                                         'text': 'Updates use the game files in it. It also works for a second PC.'})
        self.assertEqual(got['highlights'], [
            {'title': 'Bloom', 'text': 'Bright lights glow: windows, lava and Skell engines.', 'setting': 'XCX_BLOOM', 'opens': ''},
            {'title': 'Mod folders', 'text': 'Mods load from subfolders.', 'setting': '', 'opens': 'catalog'}])
        self.assertEqual(got['also'], [
            {'title': '30 save slots', 'text': 'Ten to a page', 'setting': 'XCX_MENU_LANG', 'opens': ''},
            {'title': 'Target Lines', 'text': 'Lines show who aims at whom', 'setting': '', 'opens': 'mod:target-lines'},
            {'title': 'Faster loads', 'text': 'About a second shorter', 'setting': '', 'opens': ''}])

    def test_a_candidate_leaves_the_files_for_its_release(self):
        with Release(dict(FRAGMENTS, **{'highlights.md': HIGHLIGHTS})) as r:
            before = sorted(p.name for p in r.dir.iterdir())
            notes = []
            for version in ('0.4.0-rc1', '0.4.0'):
                self.assertEqual(r.release(version), 0)
                notes.append(json.loads(r.notes.read_text(encoding='utf-8')))
                if '-' in version:
                    self.assertEqual(sorted(p.name for p in r.dir.iterdir()), before)
            self.assertFalse((r.dir / 'highlights.md').exists())
        for key in ('notice', 'highlights', 'also', 'sections', 'contributors'):
            self.assertEqual(notes[0][key], notes[1][key], key)

    def test_a_notice_alone(self):
        with Release(dict(FRAGMENTS, **{'highlights.md': 'notice: Keep it\nYour folder.\n'})) as r:
            self.assertEqual(r.release(), 0)
            notes = json.loads(r.notes.read_text(encoding='utf-8'))
        self.assertEqual((notes['notice'], notes['highlights'], notes['also']),
                         ({'title': 'Keep it', 'text': 'Your folder.'}, [], []))

    def test_notes_from_before_the_notice_and_the_small_items(self):
        old = {'version': '0.2.1', 'highlights': [{'title': 'T', 'text': 't', 'setting': 'XCX_A', 'picture': 'x.png'}],
               'sections': [], 'contributors': ['B', 'A']}
        self.assertEqual(whats_new.clean(old), {'version': '0.2.1', 'also': [], 'sections': [], 'contributors': ['B', 'A'],
                                                'highlights': [{'title': 'T', 'text': 't', 'setting': 'XCX_A', 'opens': ''}]})
        for notice in (7, [], {}, {'title': ' '}, {'text': 'no title'}):
            self.assertNotIn('notice', whats_new.clean(dict(old, notice=notice)))

    def test_proposals_are_listed_and_not_picked(self):
        with Release(FRAGMENTS) as r:
            err = io.StringIO()
            self.assertEqual(r.release(out=err), 0)
            notes = json.loads(r.notes.read_text(encoding='utf-8'))
        self.assertEqual((notes['highlights'], notes['also'], 'notice' in notes), ([], [], False))
        self.assertIn('A Bloom setting on the Graphics tab', notes['sections'][1]['lines'])
        self.assertIn('#261 Bloom', err.getvalue())
        self.assertIn('#302 Mod folders', err.getvalue())

    def test_a_bad_highlights_file_is_refused_before_anything_is_written(self):
        cases = {
            'Bloom\n': 'line 1: a block starts with one of: notice: <title>, card: <title>, also: <title>',
            'card:\nText\n': 'line 1: "card:" needs a title',
            'card: Bloom\n': 'line 1: "Bloom" has no text',
            'card: Bloom\nsetting: bloom\nText\n': 'line 2: setting: takes a settings key',
            'card: Bloom\nsetting: XCX_A\nsetting: XCX_B\nText\n': 'line 3: one "setting:" or "opens:"',
            'card: Bloom\nsetting: XCX_A\nopens: catalog\nText\n': 'line 3: one "setting:" or "opens:"',
            'card: Bloom\nopens: Settings\nText\n': 'line 2: opens: takes catalog or mod:<id>',
            'card: Bloom\nopens: mod:\nText\n': 'line 2: opens: takes catalog or mod:<id>',
            'card: Bloom\nText\nsetting: XCX_A\n': 'line 3: unknown "setting:" (setting: and opens: go before the text)',
            'card: Bloom\npicture: a.png\nText\n': 'line 2: unknown "picture:"',
            'card: Bloom\nText\nSetting: XCX_A\n': 'line 3: unknown "setting:"',
            'card: Bloom\nsetting: XCX_NO_SUCH_ROW\nText\n': 'line 2: XCX_NO_SUCH_ROW is no setting of the F1 menu',
            'card: Bloom\nopens: mod:a.\nText\n': 'line 2: opens: takes catalog or mod:<id>',
            'card: Bloom\nopens: mod:' + 'a' * 65 + '\nText\n': 'line 2: opens: takes catalog or mod:<id>',
            'card: ' + '\u00e9' * 48 + '\nx\n': 'a title of 96 bytes; 95 at most',
            'notice: T\n' + '\u20ac' * 214 + '\n': '642 bytes of text; 639 at most',
            'notice: Read this\nsetting: XCX_A\nText\n': 'line 2: a notice has no button',
            'notice: A\nx\nnotice: B\nx\n': '2 "notice:" blocks; the window shows 1 at most',
            'card: T\nx\n' * 4: '4 "card:" blocks; the window shows 3 at most',
            'also: T\nx\n' * 13: '13 "also:" blocks; the window shows 12 at most',
            'also: T\n' + 'x' * 81 + '\n': '81 characters of text; 80 at most for "also:"',
            'card: ' + 'T' * 61 + '\nx\n': 'a title of 61 characters; 60 at most',
        }
        for text, why in cases.items():
            with Release(dict(FRAGMENTS, **{'highlights.md': text})) as r, self.subTest(text=text[:40]):
                err = io.StringIO()
                self.assertEqual(r.release(out=err), 1)
                self.assertIn('highlights.md: ' + why if why.startswith('line') else why, err.getvalue())
                with redirect_stderr(io.StringIO()):
                    self.assertEqual(gc.main(['--check', '--dir', str(r.dir)]), 1)
                self.assertFalse(r.notes.exists())
                self.assertFalse((r.base / 'CHANGELOG.md').exists())
                self.assertEqual(len(list(r.dir.glob('*.md'))), len(FRAGMENTS) + 1)

    def test_a_colon_in_the_text_is_text(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'highlights.md'
            path.write_text('\ufeffcard: Bloom\r\nLights: they glow.\r\nNote: https://x.test/a\r\n', encoding='utf-8')
            self.assertEqual(gc.parse_highlights(path)['card'],
                             [{'title': 'Bloom', 'text': 'Lights: they glow. Note: https://x.test/a', 'setting': '', 'opens': ''}])

    def test_the_window_takes_what_the_file_may_hold(self):
        header = (ROOT / 'runtime' / 'update_check.h').read_text(encoding='utf-8')
        self.assertIn(f'#define UPD_WN_CARDS {gc.BLOCKS["card"][0]} ', header)
        self.assertIn(f'#define UPD_WN_ALSO {gc.BLOCKS["also"][0]} ', header)

    def test_no_proposals_no_list_and_no_highlights(self):
        plain = {k: v for k, v in FRAGMENTS.items() if 'highlight:' not in v}
        with Release(plain) as r:
            err = io.StringIO()
            self.assertEqual(r.release(out=err), 0)
            self.assertNotIn('ropose', err.getvalue())
            self.assertEqual(json.loads(r.notes.read_text(encoding='utf-8'))['highlights'], [])

    def test_a_plain_run_lists_proposals_on_stderr_only(self):
        plain = {k: v for k, v in FRAGMENTS.items() if 'highlight:' not in v}
        stripped = {k: '\n'.join(line for line in v.splitlines() if not line.startswith(('highlight:', 'setting:'))) + '\n'
                    for k, v in FRAGMENTS.items()}
        outs = []
        for files in (FRAGMENTS, stripped):
            with Release(files) as r:
                out, err = io.StringIO(), io.StringIO()
                with redirect_stdout(out), redirect_stderr(err):
                    self.assertEqual(gc.main(['--dir', str(r.dir)]), 0)
                outs.append((out.getvalue(), err.getvalue()))
        self.assertEqual(outs[0][0], outs[1][0])
        self.assertIn('#261 Bloom', outs[0][1])
        self.assertNotIn('Proposed', outs[1][1])
        self.assertTrue(plain)

    def test_contributors_once_by_name_and_hidden_areas_stay_out_of_sections(self):
        with Release(FRAGMENTS) as r:
            r.release()
            notes = json.loads(r.notes.read_text(encoding='utf-8'))
        # sorted without regard to case; technooerba (#302) is TechnoOerba (#261), whose first spelling stays
        self.assertEqual(notes['contributors'], ['Fainted93', 'Helper', 'TechnoOerba', 'WarpedEdge', 'Writer'])
        self.assertEqual([s['name'] for s in notes['sections']], ['Crashes', 'Graphics', 'Game and menus', 'Mods'])
        shown = '\n'.join(line for s in notes['sections'] for line in s['lines'])
        self.assertNotIn('Faster tests', shown)
        self.assertNotIn('about fog', shown)

    def test_no_fragments_no_notes_no_file(self):
        with Release({}) as r:
            self.assertEqual(r.release(), 1)   # gather_changelog: nothing to gather
            self.assertFalse(r.notes.exists())
            self.assertEqual(r.install(), ('none', r.base / 'game' / 'whats-new.json'))
            self.assertFalse((r.base / 'game' / 'whats-new.json').exists())

    def test_only_internal_fragments_give_empty_lists(self):
        with Release({'5.md': 'area: Internal\n- Docs (#5, by Helper)\n'}) as r:
            r.release()
            r.install()
            got = json.loads((r.base / 'game' / 'whats-new.json').read_text(encoding='utf-8'))
        self.assertEqual((got['highlights'], got['sections'], got['contributors']), ([], [], ['Helper']))

    def test_stale_or_wrong_version_is_not_shown(self):
        with Release(FRAGMENTS) as r:
            r.release('0.2.1')
            self.assertEqual(r.install('0.2.1')[0], 'written')
            # a test build of another version: the old file is removed rather than left to describe the wrong version
            self.assertEqual(r.install('0.3.0+abc')[0], 'removed')
            self.assertFalse((r.base / 'game' / 'whats-new.json').exists())

    def test_dev_checkout_and_package_without_notes_write_nothing(self):
        with Release(FRAGMENTS) as r:
            r.release()
            self.assertEqual(r.install('0.2.1-dev+abc', dev=True)[0], 'none')
            self.assertEqual(r.install(carry=False)[0], 'none')

    def test_broken_notes_file_is_ignored(self):
        with Release(FRAGMENTS) as r:
            r.release()
            r.install()
            r.notes.write_text('{not json', encoding='utf-8')
            self.assertEqual(r.install()[0], 'removed')

    def test_bad_highlight_markers_are_refused(self):
        bad = {
            'setting: XCX_A\n- x': 'goes with a "highlight',
            'highlight: T\nsetting: bloom\n- x': 'settings key',
            'highlight: T\nhighlight: U\n- x': 'twice',
        }
        for body, why in bad.items():
            with Release({'9.md': 'area: Graphics\n' + body + '\n'}) as r, self.subTest(body=body):
                err = io.StringIO()
                with redirect_stderr(err), redirect_stdout(io.StringIO()):
                    code = gc.main(['--check', '--dir', str(r.dir)])
                self.assertEqual(code, 1)
                self.assertIn(why, err.getvalue())
        for area in gc.HIDDEN_AREAS:
            with Release({'9.md': f'area: {area}\nhighlight: T\n- x (#9)\n'}) as r, self.subTest(area=area):
                err = io.StringIO()
                with redirect_stderr(err), redirect_stdout(io.StringIO()):
                    self.assertEqual(gc.main(['--check', '--dir', str(r.dir)]), 1)
                self.assertIn(f'{area} changes cannot be highlights', err.getvalue())

    def test_prerelease_notes_match_only_their_own_package(self):
        with Release(FRAGMENTS) as r:
            r.release('0.3.0-rc1')
            self.assertEqual(r.install('0.3.0-rc1+abc123')[0], 'written')
            self.assertEqual(r.install('0.3.0+abc123')[0], 'removed')

    def test_credits_split_at_commas_and_and(self):
        self.assertEqual(gc.split_line('- Text (#12, by A and B, C)'), ('Text', ['A', 'B', 'C']))
        self.assertEqual(gc.split_line('- Text (by A)'), ('Text', ['A']))
        self.assertEqual(gc.split_line('- Text (#12)'), ('Text', []))

    def test_text_that_cannot_be_utf8_leaves_no_file(self):
        with Release(FRAGMENTS) as r:
            (r.dir / 'highlights.md').write_text(HIGHLIGHTS, encoding='utf-8')
            r.release()
            r.install()
            notes = json.loads(r.notes.read_text(encoding='utf-8'))
            notes['highlights'][0]['title'] = '\ud800'
            r.notes.write_text(json.dumps(notes), encoding='utf-8')
            with self.assertRaises(ValueError):
                r.install()
            self.assertEqual(sorted(p.name for p in (r.base / 'game').iterdir()), [])

    def test_deeply_nested_notes_are_ignored(self):
        with Release(FRAGMENTS) as r:
            r.release()
            r.notes.write_text('[' * 100000 + ']' * 100000)
            self.assertEqual(r.install()[0], 'none')

    def test_a_failed_write_leaves_no_old_file_and_no_temp(self):
        with Release(FRAGMENTS) as r:
            r.release()
            r.install()
            game = r.base / 'game'
            with mock.patch('installer.whats_new.os.replace', side_effect=PermissionError('locked')):
                with self.assertRaises(OSError):
                    r.install()
            self.assertEqual(sorted(p.name for p in game.iterdir()), [])

    def test_bare_highlight_and_a_credit_without_its_comma_are_refused(self):
        cases = {'area: Graphics\nhighlight:\n- x\n': 'needs a title',
                 'area: Graphics\n- Thing (#9 by A)\n': '"(#9, by A)"'}
        for body, why in cases.items():
            with Release({'9.md': body}) as r, self.subTest(body=body):
                err = io.StringIO()
                with redirect_stderr(err), redirect_stdout(io.StringIO()):
                    self.assertEqual(gc.main(['--check', '--dir', str(r.dir)]), 1)
                self.assertIn(why, err.getvalue())

    def test_only_the_exact_release_tag_ships_the_notes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / 'VERSION').write_text('0.2.1\n')
            (root / 'release-notes.json').write_text('{}')

            def ships(env, tags):
                done = SimpleNamespace(returncode=0, stdout=''.join(t + '\n' for t in (tags or [])))
                with mock.patch.object(mr, 'ROOT', root), mock.patch.dict(os.environ, env, clear=False), \
                        mock.patch.object(mr.subprocess, 'run', return_value=done):
                    return mr.ships_notes()
            clean = {'GITHUB_REF_NAME': '', 'GITHUB_REF_TYPE': ''}
            self.assertTrue(ships({'GITHUB_REF_NAME': 'v0.2.1', 'GITHUB_REF_TYPE': 'tag'}, None))
            self.assertTrue(ships(clean, ['v0.2.1']))
            self.assertTrue(ships(clean, ['test-x', 'v0.2.1']))
            self.assertTrue(ships({'GITHUB_REF_NAME': '', 'GITHUB_REF_TYPE': 'tag'}, ['v0.2.1']))
            self.assertFalse(ships({'GITHUB_REF_NAME': 'test-fixes', 'GITHUB_REF_TYPE': 'tag'}, None))
            self.assertFalse(ships({'GITHUB_REF_NAME': 'release-0.2', 'GITHUB_REF_TYPE': 'branch'}, None))
            self.assertFalse(ships(clean, ['test-0.2.1-rc1']))
            self.assertFalse(ships(clean, []))
            (root / 'release-notes.json').unlink()
            self.assertFalse(ships({'GITHUB_REF_NAME': 'v0.2.1', 'GITHUB_REF_TYPE': 'tag'}, None))


if __name__ == '__main__':
    unittest.main()
