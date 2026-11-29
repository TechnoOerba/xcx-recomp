# Simulated online

Xenoblade X was built around being online. Squads, hourly squad tasks, the Player List, followed players and
friends, Global Nemesis, scouting other players' avatars, leaderboards, and the eight divisions that tied it
together all assumed a server. The recomp can't reach that server, so without help all of it sits empty: Connect to
Server fails, and a large part of the game's design goes unused.

Simulated online fills that gap. The game believes it is online, and its own screens fill with BLADEs generated on
this computer: a pool of players with names, looks, levels, classes, gear and habits of their own, who come and go
with the real clock and grow over real weeks. Nothing connects to the internet. The game's screens stay the game's;
we only answer the questions its server used to answer.

It works with game version 2.0.0, is on by default, and does nothing until the player chooses to go online in the
game. One setting turns it off.

> **Status:** this folder writes up simulated online as it stands, for the proposal in issue #248. Much of it is
> built and running in our test builds; other parts are still being worked out. Each page opens with a status line
> that says which is which, and the pages will change as the open parts settle. It is meant
> to land in a series of small pull requests, each bringing the pages for the parts it adds.
>
> Still being designed: squad missions (the Network Console's other online missions), the division rank 8 perk and
> five of the rank 10 signatures, an RP bar that moves during a Global Nemesis attempt, the pace and rewards of being
> scouted, squad BLADEs' augment kits, the co-op add-on's side of [coop.md](coop.md), and a test that proves the save
> safety [saves.md](saves.md) is designed for.

## Two worlds

- **Living Mira** (the default) makes your division a home. Most of your squad shares your division, a cast of
  recurring regulars talks in the squad chat, division squads have passcodes you can visit, and divisions earn
  points, ranks and perks, racing each other every week.
- **Classic** is online as the game shipped it: mixed squads, divisions as a badge, no chat.

## Pages

| Page | For | What it covers |
|---|---|---|
| [settings.md](settings.md) | players | every setting, its `xcx.ini` key and what it changes |
| [squad-and-pool.md](squad-and-pool.md) | players, reviewers | connecting, the BLADE pool, the squad over the day, levels and pace |
| [builds-and-looks.md](builds-and-looks.md) | players, reviewers | how each BLADE's class, gear, arts, skills, soul voices and look are chosen |
| [squad-tasks.md](squad-tasks.md) | players, reviewers | hourly squad tasks without a server |
| [social-and-notices.md](social-and-notices.md) | players, reviewers | following, friends, private squads, passcodes, the notices |
| [living-mira.md](living-mira.md) | players, reviewers | the regulars, visitors, schedules, what Living Mira changes |
| [chat.md](chat.md) | players, reviewers, writers | the squad chat: who speaks, when, triggers, variables |
| [divisions.md](divisions.md) | players, reviewers | division points, ranks, perks, the weekly ranking, Division Support |
| [nemesis.md](nemesis.md) | players, reviewers | Global Nemesis: schedule, the shared pool, attempts, rewards, recruits |
| [rankings.md](rankings.md) | players, reviewers | Online > Rankings from the pool |
| [scouting.md](scouting.md) | players, reviewers | the BLADE Scout Console: the registry, prices, scout ranks and the strategies it supports |
| [coop.md](coop.md) | co-op authors, reviewers | plugging co-op in beside simulated online: the four modes, the routing table, the session, the proposed registration call, the overlap check |
| [design.md](design.md) | reviewers, contributors | how the layer hooks the game, data flow, generators, code vs content |
| [hooks.md](hooks.md) | reviewers, contributors | every patch site and watch point, what it replaces and why |
| [saves.md](saves.md) | everyone | what is written where, and how saves are meant to stay safe |
| [packs.md](packs.md) | content authors | content packs: the format for regulars and their lines |
| [mods.md](mods.md) | players, mod authors | the parts that ship as built-in mods |

## What it is not

- **Not a server.** There is no networking, no shared world between computers, no accounts. Two players on the same
  date see the same Global Nemesis because its schedule follows the calendar, not because anything is exchanged.
- **Not co-op.** Playing with real people is a separate add-on's job. Simulated online is built to live beside one:
  see [coop.md](coop.md).
- **Not a rewrite of the game's systems.** Where the game still ships the data of a system (the division points
  table, Division Support's rates, the squad mission tables), simulated online reads it at run time, so the numbers
  are the game's own and a table mod changes them.
