# Simulated online: divisions

> **Status:** Points, ranks, gifts, the weekly ranking and Division Support are built and running in our test
> builds. Still being designed: the rank 8 Nemesis perk and five of the eight rank 10 signatures (see Perks), and
> the balance factors are estimates to be checked against real play.

The game kept divisions as a badge. Living Mira gives them a job: your division becomes something you rise in. The
system is not invented: the game still ships the data of the original release's division system (a points table per
activity with a multiplier per division, ten rank thresholds, each division's daily item, Division Support's rates
and buffs). Simulated online reads those tables at run time, so the numbers are the game's own and a table mod that
edits them edits ours. Classic keeps divisions as the game has them: the daily Division Rewards and a badge.

Code: `runtime/sim_div.c` (the ledger, ranks, perks, weekly ranking, supply), `runtime/sim_div_support.c` (Division
Support), `runtime/sim_div_card.c` (the Change Division card).

## Points

What you do earns points for the division you are in at that moment. Points count only in Living Mira, while in a
simulated squad, after the game's own division unlock.

| Source | How |
|---|---|
| Your play | once a second the ledger reads the game's own play statistics (enemies defeated, missions, collectibles, areas found, probes, treasure, mining, characters spoken to, achievements, manufacturer levels) and credits the change by the game's points table: a base per activity times your division's multiplier |
| Squad tasks | +50 when a target you counted on is cleared, +150 when all five are |
| Squad share | 1 point per online division mate in your squad per 5 minutes in which you played; at most 300 a day |
| Global Nemesis | 1,000 for your first finished attempt of an appearance, 150 for each further one, 500-1,500 at the fall by your share; at most 4,000 an appearance ([nemesis.md](nemesis.md)) |

**The division is a choice of play style.** The game's table pays 3-5 times as much for the activities that fit a
division:

| Division | Earns most from |
|---|---|
| Pathfinders | planting data probes; also missions, new areas, treasure |
| Interceptors | defeating enemies; also missions |
| Harriers | named enemies; also enemies, missions |
| Reclaimers | treasure; also data probes, new areas |
| Curators | collectibles; also new areas, achievements |
| Prospectors | rare resources; also new areas, collectibles, probes |
| Outfitters | gear upgrades and manufacturers; also enemies, probes |
| Mediators | missions; also enemies |

**Balance:** the game's multipliers favor divisions whose activities never run out. A factor per division on your own
play (`runtime/sim_div.c` `balance`, on top of the game's own per-division factors) brings every division to about the
same points an hour for a player who plays its style, so rank 10 takes about 25 hours whichever you pick. A save
loading, or a jump of more than 400 events in a statistic at once, only moves the baseline: it earns nothing.

**Classic BLADE** is a separate mod, not part of simulated online, that can build on this ledger. When it is
installed and on, the points your own play earns (play statistics, squad tasks, Global Nemesis) also count toward
its BLADE level; the squad share doesn't. Play statistics then count even while simulated online is off, and never
twice. Without the mod, the ledger counts as described above.

**Each division keeps its points.** Change division and you start where you left that one. Perks always follow the
division you are in now, at that division's rank. Changing division stays free.

## Ranks and gifts

| Rank | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|
| Points | 1,000 | 3,500 | 8,000 | 16,000 | 28,000 | 36,000 | 44,000 | 51,000 | 58,000 |

About half an hour to rank 2, 12 hours to rank 6, 25 to rank 10 in a division's style. Each rank-up pays a one-time
Material Ticket gift from the game's own table (rank 10's capped at 2,500) and shows a banner mid-screen for a few
seconds: the new rank, the division, the perk it unlocks and the gift. A notice keeps the record.

Ranks, gifts and perks belong to the **Division ranks** built-in mod ([mods.md](mods.md)), on by default. With it off,
points still count and feed the weekly ranking; the notices and the card show points only. Ranks reached before the
mod was on count as reached, gifts as paid: turning it on gives no back pay.

## Perks

Every even rank unlocks one perk of your division.

| Rank | Perk | State |
|---|---|---|
| 2 | **Daily supply:** once a day, your division's own battle item from the game's table (1 + rank/2 of them) and 20 Material Tickets a rank, through the game's own item call | built |
| 4 | **Squad task tickets:** +10% Material Tickets on targets of your division's kind (Mediators +5% on every target, Pathfinders +10% on the all-five bonus) | built |
| 6 | **Division Support** (below) | built |
| 8 | **Global Nemesis:** a small Nemesis bonus per division (an extra attempt, material or tickets) | in design: shown as unlocked, no effect yet |
| 10 | **Signature:** a lasting bonus of the division's own | built for Pathfinders (+5% probe revenue as credits), Prospectors (+5% Miranium), Mediators (+10% mission credits); the other five are still in design |

**Division Support** is the original release's own support system, still in the game's data. With division mates in
your region during a fight, every few seconds the game's chance for that many mates is rolled (none alone, up to 12%
with thirty). A hit gives the party leader your division's own support buff through the game's add-buff call, for the
rest of the fight (HP and TP support for their own 10 seconds), then a cooldown. Its level (1-5) follows your rank, by
the game's table. A third of your online division mates count as near you, picked per half hour. Mates of other
divisions near you give their own division's buff.

**Mastery:** rank 10 masters a division. Its signature stays with you: full strength in that division, half in any
other. The mastery banner suggests a division to try next, picked from your save's own lifetime statistics (the
division that pays most for what you do most). After 5 hours in a mastered division, at most once a week, a squad
mate nudges you toward it in the notices.

## The weekly ranking

- A week runs Monday 00:00 to Sunday 24:00 local time. Each division's total is its simulated members' week (from the
  squad curve, their pace and a weekly swing of about 15%) plus your points in your division.
- A Steady player's week is about a tenth of their division's total, so a good week of yours lifts it a place or two;
  each division wins now and then without you.
- **Results:** when the week turns (the first moment in a squad), a results panel shows the eight places, your share
  and your prize. Prizes by your division's place: 1st 3,000 Material Tickets and 30,000 credits, 2nd 1,500 and 15,000,
  3rd 750 and 8,000, 4th-8th 250 and 3,000. Once a week per player, and only with points of yours that week.
- The winner's members earn 10% more points the next week.

## Where it shows

- **Notices:** where you stand on joining, rank-ups, the daily supply, the week's results, the winner.
- **The Change Division card** (Customization Center, Change Division): your rank and points in each division as you
  move through the list, mastered divisions, and the week's standings. With ranks off: the place this week, the gap to
  the place above, your share.
- **Online > Rankings:** a Division Points board ([rankings.md](rankings.md)).
- **The Player List:** squad mates' division icons are the game's.
- The game's own daily Division Rewards keep working in both worlds, untouched.

## Saves

The ledger is kept per save in the mod state file; once-a-day payments per player in the profile ([saves.md](saves.md)).

## Limits

- Five rank 10 signatures and the rank 8 perk are still in design.
- Named enemies have no play statistic found yet, so Harriers' best activity counts as an ordinary kill.
- Trading, last words and scouting earn nothing offline.
- The balance factors and the curve are our estimates, to be checked against real play.
