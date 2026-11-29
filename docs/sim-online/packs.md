# Simulated online content packs

> **Status:** Built and running in our test builds; the built-in cast and lines use this same format.

In simulated online's **Living Mira** world, the squad's named regulars (the standouts) and everything they say in the
squad chat are data, not code. A content pack is a folder of plain text files that adds characters, changes or removes
ours, and adds or rewrites their chat lines. No pack is needed: with none, or with every pack broken, the game shows the
built-in cast and lines (`tools/data/sim-online/cast.txt` and `lines.txt`, which are written in this same format and
are the best examples).

Packs are read once, at start, so turning one on or off applies at the next start. Classic simulated online doesn't
use them.

## Where packs go

In the mods folder (`mods` beside `xcx.exe`, or `XCX_MOD_DIR`):

```text
mods/
  sim-online-packs.txt          the packs that are on, one id per line
  night-market/
    sim-online/
      cast.txt                  any number of .txt files (up to 16, under 1 MB each), read in name order
      lines.txt
```

- **Installing:** XCX Setup's Mods window installs a pack from its zip or RAR (**Add archive...**): any archive with
  a `sim-online` folder of `.txt` files. The folder is named after the pack's `pack:` line, so keep that line the same
  from one version to the next and an update replaces the older copy. Setup and the game's F1 Mods tab both list
  packs and switch them on and off, which writes `sim-online-packs.txt`; or put the folder in `mods` and edit the list
  by hand.
- A game-file mod (a `romfs` folder) may carry a pack in its own `sim-online` folder: the pack goes on and off with
  the mod.
- A pack is on only when its id is listed in `sim-online-packs.txt`. An installed pack that isn't listed stays off.
- `#` starts a comment in the list. A pack id is lowercase letters, digits, `-`, `.` and `_`, up to 64 characters.
- **Order:** packs apply from the bottom of the list up, so when two packs change the same thing, the one higher in the
  list wins.

## The format

Every file starts with a format line, then optional pack info, then sections of `key: value` lines:

```text
format: sim-online 1
pack: night-market
name: Night Market regulars
author: you
version: 1.0.0
requires: 1.0
```

- UTF-8. Blank lines are ignored, and a line starting with `#` is a comment. Put comments on their own line: inside
  line text a `#` is part of the text.
- Text must be printable ASCII or Latin-1 letters (é, ñ, ü and the like), which the game's font can show.
- `requires: 1.<minor>` skips the pack on a build that reads an older format.
- Sections: `[standout <key>]`, `[remove]`, `[registry <key>]`, `[lines <key>]`, `[exchange <id>]` and `[thread <id>]`. A file may hold any
  of them, and a pack may split them over several files.

### Keys

A character's key is lowercase letters, digits and `-`, up to 32 characters: `oskar-vant`. Saves remember characters
by key (friends, how well they know you, which lines they've said), so keep a key once a pack is out.

Inside a pack, a key the built-in cast has names that character, and any other plain key names the pack's own
character (`kestrel-ash` in pack `night-market` is `night-market/kestrel-ash`). Another pack's character is named in
full, with the pack id and a `/`.

## Characters

### `[standout <key>]`

A new key adds a character. A key the cast already has changes only the fields given. `replace: all` as the section's
first line starts that character from blank: the pack rewrites them completely but they keep their slot and saved
friendship.

| Field | Values |
|---|---|
| `name` | 1-15 characters (required for a new character) |
| `division` | pathfinder, interceptor, harrier, reclaimer, curator, prospector, outfitter, mediator |
| `kind` | regular, roleplayer, theme, duo, rival, rookie, hours, returner, size, gear, friendly, echo |
| `level` | 1-99 |
| `class` | `#<row>` of the game's class table (used only if the game has that class) |
| `schedule` | regular, often, sometimes, rarely, evening, night, morning, returner, duo, echo |
| `partner` | a duo partner's key, `-` for none |
| `body` | male, female |
| `look` | `face=0-7 style=0-40 preset=0-28 hair=0-9 or any beard=0-1 scar=0-1 freckles=0-1 height=0-150, min or max` |
| `gear` | usual, starter, endgame |
| `outfit` | `head= body= arm-r= arm-l= legs=`, each a piece's English name in quotes or `#<row>`, `-` for their usual gear |
| `arts-level`, `skill-level` | 0-5 |
| `skills` | up to five `#<row>` (only those the class can have are kept) |
| `soul-voices` | clutch, support, debuffs, buffs, auras, melee, ranged, balanced |
| `numbers` | how they say numbers in chat: `round` (the default: rounded down, hedged by the line's words) or `exact` |
| `typing` | how they type in chat: `usual` (the default) or `lowercase`, which also lowercases every value their lines fill in (place names, your name, the division) except their own name; write their lines in lowercase to match |

A field the pack leaves out is left to the generator, which builds the rest the way it builds anyone in the pool. A
value out of range is logged and the earlier value kept.

### `[remove]`

`standout: <key>` (one per line, as many as needed), `kind: <kind>` (everyone of that kind, for example `echo`), or
`all` (an empty cast, for a pack that brings its own). Their lines go with them.

### `[registry <key>]`

An avatar for the Scout Console's frozen registry ([scouting.md](scouting.md)): someone not playing now, who never
changes, joins no squad and says nothing in the chat. The built-in registry, `tools/data/sim-online/registry.txt`, is
written this way.

```text
[registry sample-farmer]
name: Sample Scout
level: 99
class: #12
body: female
division: 6
gear: endgame
augments: exp
reward: precious 15
hint: exp_farmer
```

| Field | Values |
|---|---|
| `name` | 1-15 characters; an avatar without one isn't listed |
| `level` | 1-99 |
| `class` | `#1`-`#16`, the game's class number |
| `body` | male, female |
| `division` | `1`-`8`, in the game's division order |
| `gear` | usual, starter, endgame |
| `augments` | a kit: none, light, steady, geared, full, exp, exp-treasure, treasure, tank, healer, with an optional tier 1-20 (`full 18`; 20 if left out) |
| `reward` | `none`, or `precious <1-15>`: the precious resource paid at rank 3, by the game's own number |
| `hint` | a role the chat's `{registry.<role>}` names it for: exp_farmer, bonjelium, treasure, timeattack, lowlevel |

A pack's own key names `<pack>.<key>`; a key the built-in registry has changes only the fields given. Keep a key once
a pack is out, since players follow avatars by it. Rewards are fixed by the entry, the same in every save.

## Chat lines

### `[lines <key>]`

Lines for one character, one per row: `<trigger> [modifiers]: text`. A trigger can have any number of lines. The chat
engine decides when each trigger fires and picks among its lines, so a line written for `join` is said when that
character greets you on joining.

```text
[lines kestrel-ash]
join: Night shift, checking in.
join friend: There you are. Coffee's cold.
idle night: The city hums louder after midnight.
target: Scratch one. Who's counting?
yourlevel 30: Level 30 already? Slow down.
```

Lines added to a built-in character join theirs. To rewrite instead, start the section with `replace:`:
`replace: all` drops all their earlier lines, `replace: join idle` only those triggers' lines.

**Triggers:** join, tasks, target, helped, all5, follow, friend, friendjoin, night, morning, low, high, visit, home,
back, divchange, newdiv, levelup, yourlevel, classrank, ingame, rival, samediv, duo, alone, return, firstfollow, idle,
memory, stage. The built-in `lines.txt` shows what each one is for.

**Modifiers:**
- how well they know you: `new`, `familiar`, `friend`, `old`;
- for memories: `light`, `personal`, `deep`, and a number for their order;
- Mira's time of day: `dawn`, `day`, `sunset`, `night`;
- a number on `yourlevel`, `levelup` and `classrank`: the level the line waits for.

An unknown trigger or modifier skips that line, with a log line.

**Line text:** at most 140 characters, three wrapped lines of a notice card on the narrowest screen. Most lines read
best short, about 45 characters (one card line); go longer only when a line needs the room. One `|` splits a line into
two messages in a row from the same speaker, a deliberate pause (`Wait.|Is that a Tyrant?`); keep it rare, as most
thoughts fit one card. So `|` can't be used as a character. Write each member in their own voice: casual casing,
their own spelling and typing habits are fine, as in a real squad chat.

### `[exchange <id>]`

Two characters, a line each: the first speaks, the second answers a few seconds later.

```text
[exchange kestrel-oskar-1]
with: kestrel-ash oskar-vant
kestrel-ash: You're up late, old man.
oskar-vant: Somebody has to watch you lot.
```

Exchanges are idle chat. One whose characters aren't both in the cast is dropped.

### `[thread <id>]`

A short group chat: an opener and one or more replies, from whoever is around.

```text
[thread wrench]
open oskar-vant: Has anyone seen my wrench?
reply any: Check under your Skell.
reply kestrel-ash: It's always under the Skell.
when: night
```

- `open <key>` or `open any`: who starts it. `reply <key>` or `reply any`: who may answer.
- One to three of the replies are said, 6-12 seconds apart.
- `when: night` keeps it for late at night (the player's local time).
- `needs:` holds a thread back until the player is ready for it. Needs are separated by spaces, and all must hold:
  - `level>=N`: the player's level is N or more;
  - `scout`: the Scout Console's registry is there (a thread that names a registry BLADE needs it).

  Any other need (a story chapter, a Skell, a flag) keeps the thread off, with a log line, so a pack written for a
  later build stays quiet on this one instead of saying something too early.
- A thread needs an opener and at least one reply.

```text
[thread scout-ranks]
needs: level>=20 scout
open any: Scouts pay out tickets every time their rank goes up.
reply any: Hire three, max them, release, hire again.
```

The built-in `tools/data/sim-online/scout-tips.txt` holds the Scout Console tips written this way.

### Variables

Line text can name live things in braces: the player's name, their division, the speaker's own level, the squad's
size, the Global Nemesis up now and more. The full list and how each is said: [chat.md](chat.md), "Variables". Two
rules matter when writing:

- A line whose variables can't all be filled at that moment is skipped, never shown with a gap. Write each line so it
  still reads well with any value.
- An unknown variable name is a load problem: the pack's result lists it and the line is skipped.
- `{lo-hi}`, such as `{23-72}`, is a number picked fresh between the two ends each time the line is said, for a count
  that isn't a live value ("found {23-72} new things"). Both ends are needed and the low end comes first; a range the
  load check can't read is a load problem, like an unknown name.

`{registry.<role>}` names a BLADE from the Scout Console's registry known for that role: `exp_farmer`, `bonjelium`,
`treasure`, `timeattack` or `lowlevel`. The name changes once a day. Without a registry the line is skipped; put
`needs: scout` on the thread.

## When something is wrong

Nothing in a pack can break the game. The F1 menu's Game tab has a **Content packs** row (under Online world): how
many listed packs are on, and in its description each one's result, on with what it changed and how many chat lines
it added, or skipped and why. The log (`xcx.log`) says the same and more:

- `sim cast: pack night-market: on, 1 added, 0 changed, 0 removed` when the characters applied.
- `sim chat: pack night-market: 12 lines added, 3 replaced, 1 exchanges, 2 threads` when the chat read it.
- A pack whose file doesn't parse (a missing `:` after a key, no format line, a newer `requires:`) is skipped whole,
  with the file and line: `sim cast: pack night-market: skipped (cast.txt line 10: no ':' after the key)`. Other packs
  still apply.
- A bad value is logged with its file and line and skipped; the rest of the pack applies.
- Lines, exchanges or threads for a key nobody in the cast has are skipped, with one line saying which key.

**Limits:** 512 characters in all (64 per division), and room for about four times the built-in lines, exchanges and
threads. Rows past the limit are skipped, with a log line.
