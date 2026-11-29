# Simulated online: hooks

> **Status:** Every site listed is built and running in our test builds.

Every place simulated online touches the game's code, for game version 2.0.0. Addresses are offsets in `main`. The
patches live in `recomp/patches-upd.txt`; watch points (calls added at a function's entry that only note what the game
is doing) in `recomp/sim_hooks.py`. Overview: [design.md](design.md).

## How a redirect works

A redirected function's word at the site becomes

```
adrp x16, <patch page>; ldr x16, [x16, #slot]; br x16
```

and at boot the slot gets the synthetic address of a host function (`hostfn_register`). The host function does the
work and returns straight to the game function's caller (x30 is untouched by `br`). Every host function first asks
the owner table (`sim_owns`, [coop.md](coop.md)); an option that isn't ours gets the game's offline answer.

Two sites share entry points with the native UI hook catalog. They sit on the second instruction, after the game's
frame push, so a checked entry hook at the function start runs first; the host function pops the frame itself.
`tests/sim_online_hooks_test.py` checks that our sites and the catalog never overlap.

## Patch sets

| Set | Switch | On when |
|---|---|---|
| `sim_online` | `XCX_SIM_ONLINE` | any Online option is ours (Online mode Simulated or Hybrid) |
| `squad_local` | `XCX_SQUAD_TASKS` | in a simulated squad (turned on at the join, off at the leave) |
| `sim_nemesis` | `XCX_SIM_NEMESIS_SCREEN` | while the Global Nemesis option is ours |
| `nettime` | `XCX_NET_TIME` | always, whatever the Online mode |

## `sim_online`: the online manager and the screens that ask it

| Site | What the game does there | What we do (host function) |
|---|---|---|
| 0xc8864 | "is the online manager up?" (the online page waits on it) | yes (inline, second instruction) |
| 0x4e3ae8 | "logged in?" (network, client library, a game session) | yes while ours (`sim_online.c` `sim_logged_in`, second instruction) |
| 0x4de270 | Quick Assignment's matchmaking request | join our squad (`sim_quick_assignment`) |
| 0x4dd310, 0x4dd3b8 | "connected?", "connected as the same user?" | yes once joined (`sim_connected`, `sim_user_ok`) |
| 0x4dee90 | Accept and Recruit's recruiting request from server matchmaking data | branch to the function's own "not connected" path (no server data to read) |
| 0x88ede4, 0x15caa0 | the Network Console's accept handler; the recruiting sequence's start | Accept and Recruit goes on as This Party after our recruits joined (`sim_recruit.c` `sim_recruit_accept`) |
| 0x4ef090, 0x4f69d4, 0x4f7210 | open a named session; its ready check; its per-frame update | a stand-in session; not ready; nothing to do |
| 0x4dd3f8 | the squad session's seconds left (drives disband warnings) | a week, so the squad never disbands while you play |
| 0x6b1ae0 | the Player List's Followed Players fetch | our records, done at once (`sim_followed_fetch`) |
| 0x6b41e0 | Online > Rankings' fetch | our boards (`sim_rank.c` `sim_ranking_fetch`) |
| 0x6b3c90 | the Scout Console's search (a Player List mode) | the pool's BLADEs (`sim_scout.c` `sim_scout_search`) |
| 0x48c934, 0x48c988 | a scout's cost per hour; the refund at release | the server's figure, from our price (`sim_scout_price`, `sim_scout_refund`) |
| 0x15b6c0 | a hire's scout rank-up, which looks for the server's rental record | name the hire slot (`sim_scout_rankup`) |
| 0x48ce94, 0x48ceb8, 0x48d00c | the hire's three calls to the online side (a notice, the lend-your-avatar upload, the rental report) | skipped; the hire itself stays the game's |
| 0x4e44fc | "is this player a friend?" | BLADEs who followed you back are (`sim_is_friend`) |
| 0x4dfc7c, 0x4deba0 | Play with Friends' join request; joining a session | join a squad with that BLADE at once (`sim_join_friend`, `sim_join_session`) |
| 0x4de770 | Create Private Squad's request | your own private squad (`sim_create_private`) |
| 0x4dd368 | the squad's passcode | your private squad's (`sim_squad_passcode`) |
| 0x4de9b0 | Play in Private Squad's join by passcode | yours, a friend's or a division's squad (`sim_join_passcode`) |
| 0x17dad0 | the enemy-defeated handler (it reports every defeat to the squad tasks) | keep the last enemy's id and a count on the patch page, for the chat (`sim_vars_world.c`) |

## `squad_local`: squad tasks without a server

| Site | What the game does there | What we do |
|---|---|---|
| 0x17c748 | the task manager's "task live" check (a task set and a squad session held) | yes whenever a task is set |
| 0x17d8b0 | the panel's time left gives up without the server's time | use 0 as "now" (we keep the start and end relative to now) |
| 0x17db70, 0x17de2c | the kill and pickup handlers stop without a valid session | always count |
| 0x17c5f0 | the slot counter stops without a valid session | always count |

The task itself is started by `runtime/squad_local.c`, which builds the document the server would have sent and
hands it to the game's own apply function ([squad-tasks.md](squad-tasks.md)).

## `sim_nemesis`: Global Nemesis

| Site | What the game does there | What we do |
|---|---|---|
| 0x7163d4, 0x7163f4, 0x717274, 0x7172a4, 0x717330 | the squad screen asks Nintendo's library for each Nemesis banner's count, and shows "coming soon" when it is down | keep the game's own unlock conditions, skip the library, and give a met condition a count of 1 so the banner shows our countdown or the active Nemesis |
| 0x1ce5fc | damage taken: the HP actually lost | add it to the patch page, by target and by attacker |
| 0x72f20 | every hit's record names its attacker | pass the attacker's handle to the site above |
| 0x4b21d0 | the battle's end reports a Nemesis attempt to the holder (online it went on to the server) | copy the report to the patch page; `sim_nemesis.c` counts the attempt when the count moves |

`runtime/sim_nemesis.c` fills the game's Nemesis holder with our record every 10 seconds while connected, through the
game's own copy function, so the banners, the field hint, the Network Console and the notices all work from it
([nemesis.md](nemesis.md)).

## `nettime`: the game's network clock

| Site | What the game does there | What we do |
|---|---|---|
| 0x4e80d4 | the game's network time, which a hire's hours are counted in (every frame while one is in the party, and at each load); offline the SDK's accuracy check fails | the host's clock (`sim_scout.c` `sim_network_time`) |

A set of its own and always on: a save holding a hire must load with simulated online off.

## Watch points (`recomp/sim_hooks.py`)

| Entry | What it tells us |
|---|---|
| 0x72e460 | the Change Division screen's per-frame update: the screen is open and which division is highlighted (`sim_div_card.c` draws the division card over its panel) |
| 0x5d93d8 | a message window's per-frame update: the card stands aside while one is up |

## Calls into the game

Simulated online also calls the game's own functions rather than writing its data: the table reader (every table it
reads), the squad task apply function, the ticket call, the item call, the add-buff call (Division Support), the hire
slot decoder and party rebuild (Accept and Recruit), the notice function, the portrait functions. Where it writes game
memory directly, it is named on the page of the part that does it.
