"""How hard a FrontierNav site is to get to: what world.py places its own probes by, the easiest first.

All of it is read at run time from the player's own game files; none of it is stored here.
- FnetVeinList has a rating from 1 to 4 per site: the level the field skill needed in the original release. This edition
  locks no site by it, but it still says how late in the game a site was meant for.
- A site is at the place of its name (visited.py), and the enemies around it are those with a spawn point nearby
  (enemies.py). Tyrants the survey map has don't count: a player walks around those.

A site's difficulty is the median level of the enemies around it (each at its highest), and ten levels more for each
step of its rating above 1. That is our own rule. Checked against real saves of players still on foot, within a
continent, it puts a site with a probe before one without in about four of five pairs, and the sites' numbers do no
better than chance. Once Skells fly hardly any site is out of the way, and the numbers do a little better.
"""
import math

from enemies import placed as spawns, placement
from gameconst import ZONES
from missions import TEXT_COL
from visited import MAPS, placed
from world import SITE_ROWS

RATING = 'BE82AACE'     # FnetVeinList
STEP = 10               # levels a step of the rating counts for
AROUND = 150.0          # meters


def median(values):
    """The middle one, the upper of two; 0 for none."""
    return sorted(values)[len(values) // 2] if values else 0


def levels_around(world):
    """{site: median level of the enemies around it}. A site without any has the median of its continent's others."""
    archive, label = world.t.archive, {p['_id']: (p[TEXT_COL] or '').upper() for p in world.places}
    out = {}
    for zone in sorted(set(world.site_zone.values()) & set(ZONES)):
        at = {name: spot for name, spot, _, _ in placement(archive, MAPS[zone], 'location', placed) or ()}
        spawned = placement(archive, MAPS[zone], 'enemypop', spawns) or {}
        enemies = [(spot, world.level(row)) for row, spots in spawned.items() if row not in world.tyrant_zone
                   for spot in spots]
        near = {}
        for site in (s for s, z in world.site_zone.items() if z == zone):
            here = at.get(label[world.site_place[site]])
            near[site] = here and median([level for spot, level in enemies if math.dist(spot, here) < AROUND])
        usual = median([n for n in near.values() if n])
        out.update({site: n or usual for site, n in near.items()})
    return out


def sites(world):
    """{site: difficulty}. The rating alone where only the table file is there (--bdat): it has no spawn points."""
    veins = world.t.by_id('FnetVeinList')
    around = levels_around(world) if world.t.archive else {}
    return {site: around.get(site, 0) + STEP * (veins[row][RATING] - 1) for site, row in SITE_ROWS.items()}
