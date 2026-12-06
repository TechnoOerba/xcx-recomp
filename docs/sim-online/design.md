# Simulated online: design overview

> **Status:** Built and running in our test builds; this page describes the code as it is.

How simulated online ([README.md](README.md)) hooks the game, where its data comes from and goes, and which parts
are code and which are content. Every patch site: [hooks.md](hooks.md). Saves: [saves.md](saves.md).

## The idea in one paragraph

The game's online layer is an online manager that sits above Nintendo's online library and answers the game's
questions: am I logged in, am I in a squad, who is in it, what is the squad task, what is the Nemesis doing. Simulated
online answers those questions from the host and leaves the library asleep. Every screen the player sees stays the
game's own: we fill the same records and queues the server's replies would have filled. Nothing is sent anywhere;
sockets, name lookups and TLS still fail on the host as before.

## How it hooks the game

- **Patch sets.** The hooks are code patches in `recomp/patches-upd.txt`, grouped in sets that the runtime switches on
  at start:
  - `sim_online`: a few functions of the online manager and of the screens that ask it (logged in, joined, the
    squad request, the followed players and search fetches, friend checks, the ranking fetch, the scout search, the
    Accept and Recruit entry). Each redirected function begins with a jump through a slot on the patch page; at boot
    the slot gets the address of a host function (`hostfn_register`), which does the work and returns to the game's
    caller.
  - `squad_local`: the squad task manager's checks for a server session, so a task started on this computer
    drives the Navigation Panel and counts kills and pickups.
  - `sim_nemesis`: the squad screen's Global Nemesis banners skip their library request and keep the game's own
    unlock conditions; three small sites count damage and attempts while a Nemesis fight is on.
  - `nettime`: the game's network clock, which the hire timers count in. It is its own set and stays on whatever the
    Online mode says, so a save that holds a hire loads with simulated online off.
- **Hook order with other hooks.** Our two sites that share entry points with the native UI hook catalog sit one
  instruction into the function, after its frame push, so a checked entry hook at the function start runs first.
  `tests/sim_online_hooks_test.py` checks that our sites and the catalog never overlap.
- **Our wording.** `runtime/sim_text.c` builds, in memory at start, a copy of the game's text file in which a few
  rows of the online tutorials and squad screens are our own sentences (keyed by table and row id). Nothing of the
  game's text is shipped. Other languages keep the game's text.
- **Our notices.** In simulated online every notice of the feed is drawn by the overlay as a card
  (`runtime/sim_cards.c`, `ui/menu.cpp` `sim_cards_draw`); portraits are built from the game's own face sheets by a
  compute pass (`runtime/vk_portrait.c`, `shaders/portrait.comp`). With Online mode Off the game's own notices stay.

## Who owns each Online option

The Online mode row (`online_mode`) fills an owner table at start (`runtime/online_route.c`, `online_route_apply`):
each Online option (connect, quick join, friends, create, passcode, members, social, feed, tasks, Nemesis) belongs to
the game, to simulated online, or to an external add-on such as a co-op mod. Every host function starts with
`sim_owns(option)`; an option that isn't ours gets the game's offline answer (a failed request, a "no"), so an add-on
hooking the screens above can take it. Simulated: every option is ours. Hybrid: the options a co-op add-on registers
(`online_addon_register`, [coop.md](coop.md)) are its, except Connect and Join Your Division, which stay ours
like the rest. Co-op: the registered ones are the add-on's,
the rest the game's. Without an add-on, Co-op and Hybrid fall back to Simulated with a log line. `online_session()` is the one answer to "is the player in a squad, and whose".

Ids are namespaced so real players can join a simulated world later: simulated BLADEs use one id range, real players
another, and the player's own leaderboard entry a third.

## Data flow

```
 clock + Squad activity + profile seed
        |
        v
 sim_roster.c  pool of 512 BLADEs (64 per division), the squad online now, friends, private squads
        |  sim_build.c (level, class, gear, arts, skills, soul voices), sim_looks.c (looks)
        |  sim_cast.c (Living Mira's regulars: built-in cast + content packs)
        v
 sim_online.c  fill_record: one 0x388-byte player block per BLADE, the game's own format
        |
        +--> Player List, Followed Players, Friend List, Squad Details
        +--> sim_rank.c        Online > Rankings (the pool placed against your play statistics)
        +--> sim_scout.c       Scout Console search, price, hires and scout ranks (the game's own hire slots),
        |                      with sim_registry.c's frozen registry
        +--> sim_recruit.c     Accept and Recruit (hire slots for one Nemesis attempt, restored after)

 squad_local.c   squad tasks: a task document built locally each hour, squad mates' progress from sim_roster.c
 sim_nemesis.c   Global Nemesis: schedule and pool as functions of the clock, handed to the game's Nemesis holder
 sim_div.c       division points ledger: your play statistics, squad tasks, squad share and Nemesis feed it
                 (sim_div_points); ranks and perks; the weekly ranking; sim_div_support.c (Division Support)
 sim_chat.c      squad chat: talkers, lines, exchanges and threads; sim_vars.c fills {variables} from the above

 every notice --> sim_online.c sim_notice_queue / sim_notice_pump --> sim_cards.c (cards) or the game's feed
```

- **One generator, many screens.** The pool and `fill_record` are the only source of BLADEs. The Player List, the
  Rankings, the Scout Console and Accept and Recruit all show the same BLADE the same way.
- **Deterministic.** The pool comes from a seed made once per profile; who is online is drawn per quarter hour from
  the clock. The same profile at the same time sees the same people, and a member says the same numbers about
  themselves in every line.
- **The clock drives the world.** Squad size, arrivals, levels, squad tasks, the weekly ranking and the Nemesis
  schedule are all functions of the computer's clock, so nothing needs to run while the game is closed. A clock set
  back never refills a Nemesis pool or returns attempts.
- **The game pays.** Tickets, items and rewards go through the game's own calls (the ticket call, the Nemesis rewards
  claim, the hire), so the save holds them exactly as the game would.

## The generators

| What | Where | From |
|---|---|---|
| Names | `runtime/sim_roster.c` | our own name lists and styles (first names, full names, handles) |
| Levels and pace | `runtime/sim_build.c` `level_now` | a pace and a ceiling per BLADE, real days on Mira |
| Class, weapons, armor, arts, skills, soul voices | `runtime/sim_build.c` | the game's class, weapon, armor and art tables, read through the game's own table reader |
| Looks | `runtime/sim_looks.c` | the creator's faces, hairstyles, voices and presets |
| Squad size over the day | `runtime/sim_roster.c` | Squad activity and the local clock |
| Nemesis pool | `runtime/sim_nemesis.c` | the crowd curve (`sim_roster_crowd`), Squad activity over the event |
| Division weekly totals | `runtime/sim_div.c` | a modeled total per division, with a weekly swing |
| Leaderboard values | `runtime/sim_rank.c` | a typical value per board, scaled by level and pace |

Nothing generated is stored except the seed: the generators are pure functions of the seed, the BLADE's id and the
clock.

## Code and content

Every mechanic is code: schedules, the ledger and ranks, each kind of perk, the chat engine, the loaders. Content is
data in a plain text format of our own ([packs.md](packs.md)):

- `tools/data/sim-online/cast.txt`: who Living Mira's regulars are, their looks and habits.
- `tools/data/sim-online/lines.txt`: what they say, by trigger, with exchanges and threads.
- `tools/data/sim-online/scout-tips.txt`: the squad's Scout Console tips, threads held back by `needs:`.
- `tools/data/sim-online/mods/`: the built-in mods ([mods.md](mods.md)).

The built-in content is embedded in the exe and parsed at start in the same format a pack uses, so no pack is needed
for anything to work; a pack only adds or overrides, and a broken pack falls back to the built-in content.

Where the code makes a choice that could be data later (the rank perks' numbers, the division points table), it reads
the game's own tables, so a table mod can tune it through the table merge.

## Files

| File | Role |
|---|---|
| `runtime/sim_online.c` | host functions at the online manager, session, records, the notice pump |
| `runtime/online_route.c` | the owner table and the co-op add-on's registration (`online_addon_register`) |
| `runtime/sim_text.c` | our wording in the game's text |
| `runtime/sim_roster.c` | the pool, the squad over time, friends, private squads, passcodes |
| `runtime/sim_build.c`, `runtime/sim_looks.c` | what each BLADE has played to, and how they look |
| `runtime/sim_cast.c` | the cast as data, content packs |
| `runtime/sim_chat.c`, `runtime/sim_vars.c`, `runtime/sim_vars_world.c` | squad chat and its variables |
| `runtime/sim_cards.c`, `runtime/vk_portrait.c` | the notice cards and their portraits |
| `runtime/squad_local.c` | squad tasks without a server |
| `runtime/sim_div.c`, `runtime/sim_div_support.c`, `runtime/sim_div_card.c` | divisions: ledger, ranks, perks, Division Support, the Change Division card |
| `runtime/sim_mods.c` | the built-in mods |
| `runtime/sim_rank.c` | Online > Rankings |
| `runtime/sim_nemesis.c`, `runtime/sim_recruit.c` | Global Nemesis and Accept and Recruit |
| `runtime/sim_scout.c`, `runtime/sim_registry.c`, `runtime/sim_scout_owner.c` | the Scout Console, its registry, being scouted |
| `runtime/mod_state.c` | per-save values for runtime features ([mod-state.md](../mod-state.md)) |

Test knobs that drive the feature (a day offset, a forced division week, points) live in files of their own where
they can (`runtime/sim_div_test.c`); the others are `XCX_SIM_*` keys read next to the code they drive, each declared
as a settings key of its own. The probes used while building it (`runtime/sim_lab.c` and others) stay in our
development builds and are not part of the pull requests.
