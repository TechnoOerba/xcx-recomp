# Simulated online and co-op: a guide for co-op authors

> **Status:** The four modes and the routing table are built and running in our test builds; Co-op and Hybrid fall
> back to Simulated until a co-op add-on exists. The registration call and everything marked proposed are still
> being designed, with co-op authors. "Looking ahead: a shared world" is an idea only, not designed.

Simulated online and co-op serve two kinds of players. Simulated online is for someone playing alone who wants Mira to
feel lived in. Co-op is for people who want to play together. One setting, **Online mode**, gives each player the
experience they want. Co-op and simulated online also work together in one session (Hybrid): your division's squad
is simulated while friends and private squads are real players.

This page is for the co-op mod's author and anyone else building real-player online for the recomp. It covers how the
two plug in side by side today, what is still missing, which files belong to whom, and how to check that the two
never collide. Start from the branch `sim-online` on [TechnoOerba/xcx-recomp](https://github.com/TechnoOerba/xcx-recomp/tree/sim-online):
upstream master, the open mod state pull request (jmars125/xcx-recomp#291) and simulated online on top, with no other
work mixed in.

## The four modes

One row in the F1 menu, **Game > Online > Online mode**, read at start:

| Mode | What the player gets | Today |
|---|---|---|
| Off | the game's online as shipped (it can't connect offline) | as described |
| Simulated (default) | every Online option served by simulated online | as described |
| Co-op | every Online option served by the co-op add-on | runs as Simulated, with a log line |
| Hybrid | Join Your Division simulated; Play with Friends and the private squads served by co-op | runs as Simulated, with a log line |

To pick a mode for testing:

- `xcx.ini`, section `[game]`: `online_mode = off | simulated | coop | hybrid`. An `xcx.ini` without the key follows the
  older `sim_online` switch (1 = Simulated, 0 = Off).
- or the environment variable `XCX_ONLINE_MODE` with the same values, which wins over `xcx.ini`.

Co-op and Hybrid need the co-op add-on to be present. Until it can say so, `online_coop_available()`
(`runtime/sim_online.c`) returns 0, and both modes fall back to Simulated with this log line:
`sim online: online mode coop needs the co-op add-on, which is not present: simulated`. The F1 row lists all four
values; Co-op and Hybrid show "Coming soon" under the value.

At every start the log prints the mode in effect and who serves each option, for example:

```text
sim online: online mode hybrid: connect=sim quick=sim friends=ext create=ext passcode=ext members=sim social=sim ...
```

## The routing table

The mode fills one table that routes each Online option to `game` (the shipped offline answer), `sim` (simulated
online) or `ext` (an add-on such as co-op). The code calls it the owner table (`online_owners_init`, `online_owner`,
`sim_owns`, in `runtime/sim_online.c`; options `OPT_*` in `runtime/host.h`).

| Option | What it covers | Off | Simulated | Co-op | Hybrid |
|---|---|---|---|---|---|
| `connect` | Connect to Server, the "logged in" answer | game | sim | ext | sim |
| `quick` | card 1, Join Your Division (Quick Assignment) | game | sim | ext | sim |
| `friends` | card 2, Play with Friends | game | sim | ext | ext |
| `create` | card 3, Create Private Squad | game | sim | ext | ext |
| `passcode` | card 4, Play in Private Squad; the Squad Passcode and Squad Recruiting notices; friends' codes | game | sim | ext | ext |
| `members` | the squad's member records (Player List, Squad Details) | game | sim | ext | sim |
| `social` | Followed Players, "is this player a friend" | game | sim | ext | sim |
| `feed` | the notice queue | game | sim | ext | sim |
| `tasks` | squad tasks | game | sim | ext | sim |
| `nemesis` | Global Nemesis | game | sim | ext | sim |
| `scout` | the Scout Console | game | sim | ext | sim |

How the table is used:

- **Each of our answers checks first.** A host function of simulated online starts with `sim_owns(option)`. When the
  option is routed elsewhere it gives the game's own offline answer: a request that fails, a reply that times out, a
  "no". So a hook on the screens above it (the layer #142 works at) sees the game behave as shipped and can step in.
- **Our patch sets follow the table.** The `sim_online` patch set is on only while some option is routed to `sim`, so
  in Off and Co-op the game's online code runs exactly as shipped. The Global Nemesis set follows the `nemesis` option.
  The squad task set is on only while you are in a simulated squad. One set is always on: `nettime`, the game's network
  clock, which hired avatars' hours are counted in (it answers with the computer's clock and touches nothing else).
- **The Hybrid split** as proposed: Join Your Division stays simulated; Play with Friends, Create
  Private Squad and Play in Private Squad go to co-op, the whole card each. Living Mira's division passcodes (visiting
  another division's squad by code) belong to Simulated only, so in Hybrid a code typed into card 4 always goes to
  co-op, and our passcode and recruiting notices stay off.
- **Testing a single option.** The test switch `XCX_ONLINE_OWNERS` overrides options one by one, as `option:route`
  pairs: `XCX_ONLINE_OWNERS=friends:game,create:ext`. It is how our own units check that an option routed away gives
  the offline answer.

Not every option is consulted by our code yet. `quick`, `connect`, `friends`, `create`, `passcode`, `social`, `feed`,
`nemesis` and `scout` are. `members` and `tasks` are routed in the table, but the code serving them doesn't ask yet: in
every mode the four modes produce, they go together with options that do (`sim` in Simulated and Hybrid, and the
patch set is off in Co-op), so nothing differs today. They will ask once a mixed squad can exist.

## Where co-op plugs in

### The session: who holds the squad

`online_session()` answers whether the player is in a squad, and whose: `SESSION_NONE`, `SESSION_SIM` (joined through
an option simulated online serves) or `SESSION_EXT` (an add-on's session). An add-on says its session began or ended
with `online_ext_session(1)` / `online_ext_session(0)`; the log shows `sim online: external session began` and
`... ended`.

Today our own features read it: the division points ledger and Division Support count only in a simulated session,
so a co-op squad never pays simulated division points. The game-facing answers (the online manager's "connected" and
"same user" queries) still read simulated online's own joined state. That is fine in Simulated and in Co-op, where only
one side is ever in a squad. For Hybrid, the next step on our side is to have those answers read `online_session()`
too, so the game sees "in a squad" whichever side holds it. #142's session answer and this one should end up as one
answer; see "Proposed: a registration call".

### Leaving

A squad is left through the side that holds it. A simulated squad lasts until you join another through an option
simulated online serves, or go back to the title, which clears our session. A co-op session ends when co-op calls
`online_ext_session(0)`; nothing in simulated online ends it for you.

### The roster: real players next to BLADEs

A squad holds up to 32 players, a party up to four. In Hybrid the natural mix is real players first, BLADEs filling
the rest. The groundwork for that is the player ids:

| Ids | Who |
|---|---|
| `10.77.x.x` (made-up private addresses) | simulated BLADEs; `x.x` is the pool index |
| `10.78.0.0/16` | kept free for real players an add-on brings |
| anything else | the game's own (an id of neither kind is treated as the game would) |

The game keeps the follow list in the save by id, so a followed player whose side is gone (co-op not installed, a
BLADE no longer in the pool) must read as an offline player, never as garbage. Both sides keep that rule: an unknown id
is an offline player.

The member records (Player List, Squad Details, the followed fetch) are filled from one list in simulated online. Real
players would join that list through one call rather than a second fill (`roster_add` / `roster_remove`, proposed
below), so the game's screens show one mixed squad.

### Wording

Our wording on the squad screen (card names and descriptions) applies only to cards simulated online serves
(`runtime/sim_text.c`, `card_option`). A card routed to co-op keeps the game's own text or co-op's, so a real-player
card never says "simulated".

## Proposed: a registration call

**Proposed, not built.** This is the missing piece: a way for co-op to tell simulated online it is present and which
options it serves. Its shape is for the co-op author and us to decide together; the sketch below is a starting point for
that discussion.

What it would do:

1. Co-op registers at start, before the mode is applied, with the options it can serve.
2. `online_coop_available()` then answers yes, so Co-op and Hybrid stop falling back to Simulated.
3. The table routes to `ext` only options co-op registered. An option co-op doesn't serve yet goes to `sim` in Hybrid
   and to `game` in Co-op, where #142's offline toast covers a card co-op hasn't built (the game's own code for
   cards 1 and 2 doesn't survive offline).
4. Co-op reports its session through the same call family, and the game-facing "in a squad" answers read
   `online_session()`.

From C, a sketch:

```c
// Proposed, not built. Called by the co-op add-on at start, before the Online mode is applied.
typedef struct {
    const char *name;   // shown in the log and the F1 row's description
    unsigned options;   // one bit per OPT_* option the add-on can serve
} OnlineAddon;

int  online_addon_register(const OnlineAddon *addon);   // 1 = accepted; online_coop_available() then says yes
void online_ext_session(int on);                          // exists today: the add-on's squad began or ended
void online_roster_add(const OnlineMember *m);            // a real player into the squad's member list (ids 10.78/16);
                                                          // OnlineMember: id, name, level, class, look, to agree
void online_roster_remove(uint32_t id);
void online_notice(int kind, uint32_t who, const char *text);   // a real player's event as one of our notices
```

From co-op's Lua layer, over #142's registration (also a sketch; the names are placeholders):

```lua
-- Proposed, not built. The Lua mod that already registers for the native Online screens (#142)
-- would also say which Online options it serves; the runtime passes that to online_addon_register.
online.register_addon { name = "co-op", options = { "friends", "create", "passcode" } }

-- set_session(true) from #142 and online_ext_session(1) become one answer:
native_ui.set_session(true)     -- the runtime also calls online_ext_session(1)
```

Things to settle together:

- **One door or two.** #142 registers one Lua mod per process for the native screens. A C entry point beside it lets
  the add-on's game-facing code (already moving to C) and simulated online share one routing table, with Lua as a thin
  layer over the same call.
- **A "game's own code" route for a card**, beside "mapped to a mod action" and "unmapped: offline toast". Hybrid needs
  it: card 1 must run the game's own path, which simulated online's answers make work.
- **Timing.** The table is filled once at start, and the mode applies at the next start. Registration must come first,
  or the table is filled again when it arrives.
- **One player-facing switch.** Co-op's planned on/off row in the Mods tab and the Online mode row should agree on
  which one wins, so a player never has to set two rows to get one experience.

## Who works on which files

So the two never step on each other:

| Area | Files | Who changes it |
|---|---|---|
| Simulated online | `runtime/sim_*.c` and `.h`, `runtime/squad_local.c`, `runtime/vk_portrait.c`, `shaders/portrait.comp`, `tools/data/sim-online/`, `docs/sim-online/` | simulated online |
| Its patch sets | `recomp/patches-upd.txt`, sets `sim_online`, `squad_local`, `sim_nemesis`, `nettime` | simulated online |
| The routing table | `runtime/sim_online.c` (`online_owners_init`, `online_session`, `online_ext_session`, `online_coop_available`), the `OPT_*` / `OWN_*` / `SESSION_*` enums in `runtime/host.h`, `runtime/cfg.c` row `ONLINE_MODE` | shared: changed together |
| The overlap check | `tests/sim_online_hooks_test.py` | simulated online; reads co-op's catalogue |
| Native screen hooks (#142) | `recomp/native_ui.py`, `runtime/mod_native_ui.c` and `.h`, `runtime/native_ui_adapter.c`, `docs/mods/05-native-ui-hooks.md` and their tests | co-op |
| Co-op's add-on | its own folder, its native provider and Lua mod | co-op |

Before changing the other side's files, ask first. That goes for:
- adding an option to the table (both sides read the enum);
- a new patch site near the online manager or the squad screen;
- text rows either side writes over in memory;
- anything in the shared row above.

A short note in the pull request or the discussion is enough.

Text rows: simulated online rewrites a few rows of the online tutorials and squad screens in memory (keyed by table and
row id, `runtime/sim_text.c`), and #142 borrows a few rows for its failure windows, toast and timer label. The two lists
should be compared once, so neither side writes over a row the other shows (Friend Online notices are one candidate).

## The overlap check with #142

#142 adds checked entry hooks: its generator stops when a code patch sits on a hooked function's first instruction or
on one of the instruction words it checks. Simulated online patches some of the same functions, so its sites sit one
instruction in, after the function's frame push: the hook at the entry runs first, and our patch answers only when the
hook doesn't. Two sites moved for this: the squad screen's idle "online available?" (main+0xc8864) and the online
manager's "logged in" (main+0x4e3ae8).

`tests/sim_online_hooks_test.py` keeps it that way. It reads #142's catalogue from `recomp/native_ui.py` when that file
is in the tree; otherwise it uses #142's hook entries and checked words as a built-in list. It fails when a `sim_online`
site is a hooked entry or a checked word. No game files needed:

```text
python tests/sim_online_hooks_test.py
ok: 28 sim_online sites clear of 11 hook entries (recomp/native_ui.py)
```

Checked on 2026-11-28 against #142's current catalogue (11 hooks): all 28 sites are clear. The test covers the
`sim_online` set. The other sets were checked by hand the same day, and none sits on a hooked entry or a checked word.
`sim_nemesis`'s squad screen banner sites lie inside the squad screen's state handler, which #142 hooks at its entry.
Whenever co-op's hook answers that handler without running its body, our banner sites don't run either. That is the
intended order (the hook first), and worth keeping in mind when both are on.

## Open

- Hybrid's game-facing "in a squad" answers reading `online_session()` (our side, small).
- `members` and `tasks` asking the table (our side, with the mixed roster).
- The registration call, `roster_add` and notices for real players (together, shape to agree).
- Real players' Global Nemesis damage into the same pool, so it shows on the ranking (later).
- A save-safety test per mode change: a save made in Hybrid loads in Off and Co-op with nothing lost.

## Looking ahead: a shared world

An idea only, not designed: a co-op add-on could go further than the game's online ever did and let players meet in
one world, each playing their own story, with a server keeping them in step. That is a different thing from the
game's online and from simulated online, which both work through squads and menus. It fits Online mode Co-op,
where simulated online already steps aside (only the game's network clock stays on); the points below matter only
if BLADEs and real players are wanted in one world:

- **It is a layer of its own, outside the routing table.** The table routes the game's Online menu: connecting,
  squads, followed players, the feed, squad tasks, Global Nemesis, scouting. Seeing other players in the field and
  keeping their places in step touches none of those. A shared world can route none of our options (simulated online
  keeps serving the squad screens), some of them, or all of them.
- **Avatars in the field are where the two would meet.** Simulated BLADEs walking around the field is an idea on our
  side too (not built). If both exist, real players come first and BLADEs only fill an empty world, under one limit
  on how many avatars are drawn, agreed before either is built.
- **Missions, enemies and story progress are the add-on's.** Simulated online doesn't touch them. Each player's save
  stays their own, and nothing from a server lands in it except through the game's own calls ([saves.md](saves.md)),
  so losing the server means what going offline means today.
- **What could still be shared through a server:** Global Nemesis's pool, worked out from the time
  (`RP(t) = 1,000,000 - crowd(t) - your attempts`, [nemesis.md](nemesis.md)), so real players' damage would come off
  the same pool and the simulated crowd fill only the rest; and the weekly division race, which each computer works
  out on its own today ([divisions.md](divisions.md)).
- **Ids have room.** `10.78.0.0/16` holds about 65,000 real players, and an id of neither kind still reads as an
  offline player, so a follow list survives the server going away.
