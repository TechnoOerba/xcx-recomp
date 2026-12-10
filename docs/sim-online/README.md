# Simulated online

Xenoblade X was built around being online. Squads, hourly squad tasks, the Player List, followed players and
friends, Global Nemesis, scouting other players' avatars, leaderboards, and the eight divisions that tied it
together all assumed a server. The recomp can't reach that server, so without help all of it sits empty: Connect to
Server fails, and a large part of the game's design goes unused.

Simulated online fills that gap. The game believes it is online: simulated online answers the questions its server used
to answer, on this computer. Nothing connects to the internet, and the game's screens stay the game's.

It works with game version 2.0.0 and is off by default. One setting turns it on: Online mode, Simulated. Its cost and
limits are in [design.md](design.md#cost-and-limits).

This first part is the online shell: Connect to Server works and Join Your Division puts you in a squad, with nobody
in it yet. One Online mode row decides who serves each Online option, so a co-op add-on can take over any of them.
The squad's people, squad tasks and the rest arrive in the parts that follow, each with its own pages.

## Pages

| Page | For | What it covers |
|---|---|---|
| [settings.md](settings.md) | players | the Online mode row, its `xcx.ini` key and what it changes |
| [coop.md](coop.md) | co-op authors, reviewers | the four modes, the routing table, the session, the answer table for the online checks, held party entries, the overlap check |
| [wire.md](wire.md) | co-op authors, reviewers | the co-op datagram: its 16-byte header, splitting a message over datagrams and joining it |
| [hub.md](hub.md) | co-op authors, reviewers | the co-op hub: a room's seats, what it forwards and drops, its control messages |
| [design.md](design.md) | everyone | how simulated online hooks the game, who owns each Online option, what is code |
| [hooks.md](hooks.md) | reviewers, contributors | every patch site, what it replaces and why |
| [saves.md](saves.md) | everyone | what is written where, and why a save stays safe |

## What it is not

- **Not a server.** There is no networking, no shared world between computers, no accounts.
- **Not co-op.** Playing with real people is a separate add-on's job. Simulated online is built to live beside one:
  see [coop.md](coop.md).
