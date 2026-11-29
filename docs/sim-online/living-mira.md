# Simulated online: Living Mira

> **Status:** Built and running in our test builds.

Living Mira is the default Online world ([settings.md](settings.md)). Classic plays the online as the game shipped
it; Living Mira asks what divisions would have been with a community behind them, and answers with the game's own
systems: your division becomes a home and your squad a group of people you get to know.

## What changes from Classic

| Piece | Classic | Living Mira |
|---|---|---|
| Squad make-up | all divisions mixed | 70-85% your division |
| Follow-backs | an even chance | likelier in your own division |
| Division squads with passcodes, recruiting notices | no | yes ([social-and-notices.md](social-and-notices.md)) |
| Regulars and visitors | no | yes (below) |
| Squad chat | no | yes ([chat.md](chat.md)) |
| Division points, ranks, perks, weekly ranking | no | yes ([divisions.md](divisions.md)) |
| Squad mates fastest at their division's kind of task target | no | yes |
| Global Nemesis | the game's notices | plus the squad's lines around it |
| Squad screen wording | the game's | ours |

Every Living-only piece asks one function, `runtime/sim_online.c` `sim_living()`.

## The regulars

70 of the pool's 512 places hold hand-made characters (the built-in cast, `tools/data/sim-online/cast.txt`), each with
a fixed name, division, level, class, look, outfit, build and schedule. The rest of the pool stays generated, so
meeting a regular feels like running into someone you know.

| Kind | How many | What makes them |
|---|---|---|
| Regulars | 8, one per division | online most of the time you are; your division's familiar faces |
| Roleplayers | 12 | name, look, gear and profile built around one character idea |
| Theme dressers | 8 | a whole outfit with a theme |
| Duos | 4 pairs | come online, join and leave together; now and then one shows up alone and says so |
| Rivals | 5 | another division's ace: met when you visit their division |
| Rookies | 3 | start low and level up over real days |
| Night owls, early birds | 5 | only late at night or early in the morning |
| Returners | 4 | away a week or two in every month or so, then back |
| Size extremes | 4 | the creator's height limits |
| Gear mismatches | 4 | a beginner in endgame gear, a veteran in starter gear |
| Friendly ones | 3 | quick to follow back |
| Visitors | 6 | from outside the divisions (below) |

**Schedules** follow the real clock, by quarter hour: regulars most of the time, others often, sometimes or rarely,
night owls 22:00-04:00, early birds 05:00-09:00, returners away 7-14 days in every 28-45.

**Visitors** belong to no division. One you haven't befriended drops in at most one at a time, about one visit every
5-6 hours at Steady, for an hour or so; befriended ones come on visits of their own, up to three at once. Following a
visitor always ends in friendship within a few minutes.

Regulars are known by a key (`oskar-vant`, say), so friends and the chat's memory follow the character, not a slot.
Content packs can add, change or remove regulars ([packs.md](packs.md)).

## Limits

- The rookies' arcs (scripted climbs with their own milestone lines) are written; some of their triggers don't fire
  yet.
- Regulars and visitors are seen in the squad, the Player List, the notices and Rankings, not in the field.
