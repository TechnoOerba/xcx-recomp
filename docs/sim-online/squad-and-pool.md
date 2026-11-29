# Simulated online: connecting, the pool and the squad

> **Status:** Built and running in our test builds.

## Connecting

Online in the main menu runs the game's own Connect to Server sequence: its online tutorials (with our wording, see
below), then the squad screen with its four choices:

| Choice | What you join |
|---|---|
| Join Your Division (Quick Assignment) | a squad drawn from the pool, mostly your division in Living Mira |
| Play with Friends | a squad built around the friends you have ([social-and-notices.md](social-and-notices.md)) |
| Create Private Squad | your own squad with a passcode, which grows over time |
| Play in Private Squad | a squad by passcode: yours, a friend's, or (Living Mira) a division's |

Joining unlocks what the game keeps for a squad: Change Squad, the Player List, Rankings and Rewards. The squad never
disbands while you play. You leave it the way the game does, by returning to the title. Online needs the story point
the game itself requires.

**Our wording.** The game's online tutorials and squad screens talk about servers, other people and a membership. While
simulated online is on, the game reads a copy of its text in which those rows are ours: plain sentences for a player
learning how a squad on this computer works. The copy is built in memory at start from the player's own text (the
game's, or a text mod's), so nothing of the game's is shipped. Only English rows are replaced; other languages keep the
game's text. Classic and Living Mira each have their own wording for the squad screen.

## The pool

512 BLADEs, 64 per division, made once per profile from a seed (`<profile>\sim-online\roster.txt`). The same seed
gives the same people, so your squad mates are people you will see again.

- **Names** come from our own lists, in the mix real players' names have: about 40% a first name alone, 14% a first
  name and surname, 4% an initial and surname, 5% a first name with a tag, 37% handles in typing styles (one word,
  CamelCase, lowercase, underscores, dots, a trailing number). Each first name is used once in any form, surnames at
  most twice, at most 15 characters, never a story character's or famous name. Body type follows a clearly male or
  female first name.
- **A habit.** Each BLADE is casual, steady or dedicated. That decides how far they level, how fast, how much they
  play and how carefully they build their character ([builds-and-looks.md](builds-and-looks.md)).
- **Living Mira's regulars** take fixed places in the pool ([living-mira.md](living-mira.md)). Everyone else is
  generated.

## Levels over real time

- When the pool is made, about 8% are level 5-12, 72% level 13-60 and 20% level 61-99, thinning toward 99.
- From then on each BLADE climbs over real calendar days toward a ceiling of their own (casual about 30-50, steady
  50-75, dedicated 75-99), at their own pace. Over weeks you see them climb, some to the top.
- About 15% arrive later, over two years, as beginners at level 1-6, and most beginners barely play, so a few percent
  of the pool always sits at 12 or under. The world never settles into a fixed list of veterans.
- Class, rank, gear and arts follow the level as it grows.

## The squad over the day

The squad is the part of the pool online now. Its size follows the local clock and the Squad activity setting
([settings.md](settings.md)): an overnight floor, an evening peak, busier weekends, Friday evening at 90% of the weekend
peak, weekdays at 80%. Who is in it is drawn again every quarter hour, so people come and go, and the game's own join
and leave notices say so.

The squad is filled in this order: friends who are online, then your division (70-85% of the squad in Living Mira;
mixed evenly in Classic), then the others. While a Global Nemesis is up, the squad runs up to 8 fuller, to the
game's limit of 32.

Private squads and Play with Friends take members within about ten levels of yours.

## The records

Every screen that shows another player reads the same 0x388-byte player block the game's server used to send. One
function builds it for a pool BLADE (`runtime/sim_online.c` `fill_record`): the Player List, Followed Players, the
Status screen, Rankings, the Scout Console and Accept and Recruit all show the same BLADE the same way.

## Cost and limits

- The pool is generated once per run, the first time it is needed, from the seed and the game's tables, and kept in
  memory; records are filled when a screen asks for them.
- The squad's players are never seen in the field: the game's field avatars need data the online service sent, and
  that is not filled yet.
- No real players: the pool's ids sit in a range of their own, so a co-op add-on's real players can join the same
  lists later ([coop.md](coop.md)).
