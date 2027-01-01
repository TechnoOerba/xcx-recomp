"""How hard a FrontierNav site is to get to (tools/savegen/difficulty.py), and the order further probes follow, on
made-up tables and placement files: no game data, every row here is invented."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import savegen_fixture as F  # noqa: E402
import savegen_enemies_test as ET  # noqa: E402
import savegen_visited_test as VT  # noqa: E402
import savegen_world_test as WT  # noqa: E402
import difficulty as D  # noqa: E402
import missions as M  # noqa: E402
import places as P  # noqa: E402
import savegen  # noqa: E402
import world as W  # noqa: E402

FLAT = (0, 0, 0)
RATINGS = {101: 3, 103: 4, 201: 2}          # the others 1
# where the sites are, 1000 m apart; 105 is in no placement file
SPOTS = {1501: {101: (0, 0, 0), 102: (1000, 0, 0), 103: (2000, 0, 0), 104: (3000, 0, 0)}, 1601: {201: (0, 0, 0)}}
# CHR_EnList rows from 0: these levels at most. Rows 6 and 11 are tyrants of the survey map
LEVELS = (1, 1, 1, 5, 80, 90, 7, 10, 20, 30, 60, 99)
TYRANT = 11                                 # its hex is beside 103 and the easier 104
POINTS = {1501: [((10, 0, 0), 7), ((0, 20, 0), 8), ((0, 0, 30), 9), ((0, 0, 149), 9),  # 101: 10, 20, 30, 30
                 ((0, 151, 0), 7), ((200, 0, 0), 7), ((300, 0, 0), 7),                  # too far from it
                 ((1000, 0, 5), 9), ((1000, 0, 6), 6), ((1001, 0, 6), 6), ((1002, 0, 6), 6),   # 102: 30, and a tyrant
                 ((2000, 0, 0), 7), ((2000, 90, 90), 8)],                              # 103: 10, 20
          1601: [((9999, 0, 0), 7)]}                                                   # nobody near 201


def spec():
    sp = WT.map_spec()
    sp['CHR_EnList'] = (['LvMax'], {i: {'LvMax': v} for i, v in enumerate(LEVELS, 1)})
    sp['FnetVeinList'] = (['name', D.RATING], {
        r: {'name': WT.PLACE + r, D.RATING: RATINGS.get(s, 1)} for s, r in W.SITE_ROWS.items()})
    columns, rows = sp[P.LOCATIONS]
    sp[P.LOCATIONS] = [*columns, M.TEXT_COL], {
        i: {**r, M.TEXT_COL: 'Place%d' % i} for i, r in rows.items()}
    columns, rows = sp[W.HEX_TABLES[2]]
    far = {len(rows) + n: {W.COLUMN: 2 * s, W.ROW: 50, 'flg_open': WT.OPEN + s, 'seg_type': W.SITE,
                     'fieldLoc_id': WT.PLACE + W.SITE_ROWS[s]} for n, s in enumerate((103, 104, 105), 1)}
    far[len(rows) + 4] = {W.COLUMN: 207, W.ROW: 50, 'flg_open': WT.OPEN + 30, 'seg_type': W.SEGMENT, 'seg_id': 30}
    sp[W.HEX_TABLES[2]] = columns, {**rows, **far}
    sp['SEG_NormalList'][1][30] = {'flg_evt_stat': WT.STAT + 30, 'evt_clear_type': W.TYRANT_CLEARS,
                                   'evt_clear_value1': TYRANT, 'zone': 2}
    return sp


def files(spots=None, points=None):
    out = {}
    for m, at in (SPOTS if spots is None else spots).items():
        out['gimmick/%d/arrangement_locationdata.gimk' % m] = VT.placement(
            [('PLACE%d' % (WT.PLACE + W.SITE_ROWS[s]), spot, FLAT, (9, 9, 9)) for s, spot in at.items()])
    for m, at in (POINTS if points is None else points).items():
        rows = sorted({row for _, row in at})
        out['gimmick/%d/arrangement_enemypopdata.gimk' % m] = ET.placement(
            [(spot, rows.index(row)) for spot, row in at], [[(row, 100)] for row in rows])
    return out


def world(placed=None, archive=True):
    """A World after chapter 2, as savegen.py makes it; placed: its placement files."""
    placed = files() if placed is None else placed
    game = savegen.Game(F.tables(spec()))
    if archive:
        game.t.archive = SimpleNamespace(has=placed.__contains__, read=placed.__getitem__)
    st = savegen.State(game)
    st.party_level, st.story = 1, 2007
    return W.World(st, game.t, D.sites)


class DifficultyTest(unittest.TestCase):
    def test_the_enemies_around_a_site(self):
        around = D.levels_around(world())
        self.assertEqual(around[101], 30)       # of 10, 20, 30 and 30 the upper of the two in the middle
        self.assertEqual(around[102], 30)       # the tyrant three times beside it doesn't count
        self.assertEqual(around[103], 20)

    def test_nobody_around_is_as_usual_on_that_continent(self):
        around = D.levels_around(world())
        self.assertEqual((around[104], around[105]), (30, 30))      # no enemy near; in no placement file
        self.assertEqual(around[201], 0)                            # and where no site has any

    def test_a_step_of_the_rating_is_ten_levels(self):
        sites = D.sites(world())
        self.assertEqual({s: sites[s] for s in (101, 102, 103, 104, 105, 201)},
                         {101: 50, 102: 30, 103: 50, 104: 30, 105: 30, 201: 10})
        self.assertEqual(set(sites), set(W.SITE_ROWS))

    def test_the_rating_alone_without_the_placement_files(self):
        for w in (world(archive=False), world({})):
            self.assertEqual([D.sites(w)[s] for s in (101, 102, 103, 201)], [20, 0, 30, 10])

    def test_a_damaged_file_is_named(self):
        for kind in ('location', 'enemypop'):
            path = 'gimmick/1601/arrangement_%sdata.gimk' % kind
            err = io.StringIO()
            with self.subTest(kind), self.assertRaises(SystemExit), contextlib.redirect_stderr(err):
                D.sites(world({**files(), path: files()[path][:40]}))
            self.assertIn(path, err.getvalue())


class OrderTest(unittest.TestCase):
    """Further probes: 102, 104 and 105 are alike and the easiest, then 101 and 103."""
    ORDER = [102, 104, 105, 101, 103]

    def made(self, *args):
        with tempfile.TemporaryDirectory() as d:
            game = F.fake_game(Path(d) / 'game', spec(), files())
            with contextlib.redirect_stderr(io.StringIO()):
                savegen.main(['--game', game, 'state', '--after', '2', '--learned', 'off', *args,
                              '--out', d + '/o.txt', '--report', d + '/r.json'])
            return json.loads(Path(d, 'r.json').read_text())['map']['2']

    def placed(self, *args):
        """The sites in the order the zone gives them a probe."""
        order, real = [], W.Zone.add
        with mock.patch.object(W.Zone, 'add', lambda zone, site: (order.append(site), real(zone, site))):
            self.made(*args)
        return order

    def test_the_survey_goes_to_the_easiest_first(self):
        self.assertEqual(self.placed('--survey', 'primordia=100'), self.ORDER)
        self.assertEqual(self.placed('--survey', 'primordia=5'), self.ORDER[:1])

    def test_what_the_story_asks_for_goes_to_the_easiest_first(self):
        zone = world().raised(2)
        while zone.step():
            pass
        self.assertEqual(zone.added, self.ORDER)
        with mock.patch.object(savegen.world, 'finished_asks', lambda *_: [('a mission', W.SHARE, 4)]), \
                mock.patch.dict(WT.SHARES, {4: (2, 1000)}):
            self.assertEqual(self.placed('--level', '1'), self.ORDER[:2])      # 102 alone is 5 points of 60

    def test_sites_asked_for_keep_their_numbers(self):
        self.assertEqual(list(self.made('--fn-sites', 'primordia=2')['probes']), ['101', '102'])
        self.assertEqual(self.placed('--survey', 'primordia=100', '--fn-sites', '104,102=0'), [105, 101, 103])

    def test_a_tyrant_gets_its_probe_by_number(self):
        self.assertEqual(self.placed('--tyrants', str(TYRANT)), [103])

    def test_it_is_worked_out_once_and_only_when_a_probe_needs_it(self):
        with mock.patch.object(D, 'sites', side_effect=D.sites) as sites:
            self.made('--survey', 'primordia=100')
            self.assertEqual(sites.call_count, 1)
        with mock.patch.object(D, 'sites', side_effect=AssertionError):
            self.made('--fn-sites', 'primordia', '--tyrants', 'primordia')
            self.made('--fn-sites', '101', '--survey', 'primordia=5')       # the one asked for is enough
            with self.assertRaises(AssertionError):
                self.made('--survey', 'primordia=5')


if __name__ == '__main__':
    unittest.main()
