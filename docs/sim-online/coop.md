# Simulated online and co-op: a guide for co-op authors

> **Status:** The four modes, the routing table and the add-on registration call (`online_addon_register`) are built
> and running in our test builds; Co-op and Hybrid fall back to Simulated until an add-on registers. The mixed roster
> and real players' notices (`online_roster_add`, `online_notice`) are still proposed, to design with co-op authors.
> "Looking ahead: a shared world" is an idea only, not designed.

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
| Co-op | the options the co-op add-on registered served by it, the rest the game's | with an add-on registered; without one, runs as Simulated with a log line |
| Hybrid | the options the co-op add-on registered (Play with Friends and the private squads, as planned) served by it, the rest simulated | with an add-on registered; without one, runs as Simulated with a log line |

To pick a mode for testing:

- `xcx.ini`, section `[game]`: `online_mode = off | simulated | coop | hybrid`. An `xcx.ini` without the key follows the
  older `sim_online` switch (1 = Simulated, 0 = Off).
- or the environment variable `XCX_ONLINE_MODE` with the same values, which wins over `xcx.ini`.

Co-op and Hybrid need the co-op add-on to be present: it says so with `online_addon_register` ("The registration
call" below). Until one has registered, `online_coop_available()` (`runtime/online_route.c`) returns 0, and both modes
fall back to Simulated with this log line:
`sim online: online mode coop needs the co-op add-on, which is not present: simulated`. The F1 row lists all four
values; Co-op and Hybrid show "Coming soon" under the value.

At every start the log prints the mode in effect and who serves each option, for example:

```text
sim online: online mode hybrid: connect=sim quick=sim friends=ext create=ext passcode=ext members=sim social=sim ...
```

## The routing table

The mode fills one table that routes each Online option to `game` (the shipped offline answer), `sim` (simulated
online) or `ext` (an add-on such as co-op). The code calls it the owner table (`online_route_apply`, `online_owner`
in `runtime/online_route.c`, called at start by `sim_online.c`'s `online_owners_init`; `sim_owns` in
`runtime/sim_online.c`; options `OPT_*` in `runtime/host.h`).

`ext` in the Co-op and Hybrid columns below means: when the add-on registered that option. An option it didn't
register goes to `game` in Co-op (#142's offline toast covers a card co-op hasn't built) and to `sim` in Hybrid. In
Hybrid, Connect and Join Your Division stay simulated even when the add-on registers them; the other options it
registers are its.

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
- **The Hybrid split** as planned: Join Your Division stays simulated; Play with Friends, Create
  Private Squad and Play in Private Squad go to co-op, the whole card each, once co-op registers those three. Living Mira's division passcodes (visiting
  another division's squad by code) belong to Simulated only, so in Hybrid a code typed into card 4 always goes to
  co-op, and our passcode and recruiting notices stay off.
- **Testing a single option.** The test switch `XCX_ONLINE_OWNERS` overrides options one by one, as `option:route`
  pairs: `XCX_ONLINE_OWNERS=friends:game,create:ext`. It is how our own units check that an option routed away gives
  the offline answer.

Not every option is consulted by our code yet. `quick`, `connect`, `friends`, `create`, `passcode`, `social`, `feed`,
`nemesis` and `scout` are. `members` and `tasks` are routed in the table, but the code serving them doesn't ask yet: in
every mode the four modes produce, they go together with options that do (`sim` in Simulated and Hybrid, and the
patch set is off in Co-op), so nothing differs as long as an add-on doesn't register them. They will ask once a mixed
squad can exist; until then an add-on registering `members` or `tasks` in Hybrid would see them routed to it while
our code still serves them.

## Where co-op plugs in

### The session: who holds the squad

`online_session()` answers whether the player is in a squad, and whose: `SESSION_NONE`, `SESSION_SIM` (joined through
an option simulated online serves) or `SESSION_EXT` (an add-on's session). An add-on says its session began or ended
with `online_ext_session(1)` / `online_ext_session(0)`; the log shows `sim online: external session began` and
`... ended`.

Our own features read it: the division points ledger and Division Support count only in a simulated session, so a
co-op squad never pays simulated division points. The game-facing answers read it too: the online manager's
"connected" and "same user" queries and the squad's time left (`sim_connected`, `sim_user_ok`,
`sim_squad_seconds_left` in `runtime/sim_online.c`) answer for either side's squad, so in Hybrid the game sees "in a
squad" whichever side holds it, and doesn't post "squad will be disbanded" notices to a co-op squad. #142's
`native_ui.set_session` feeds `online_ext_session`, so there is one answer.

### Leaving

A squad is left through the side that holds it. A simulated squad lasts until you join another through an option
simulated online serves, or go back to the title, which clears our session. A co-op session ends when co-op calls
`online_ext_session(0)`; nothing in simulated online ends it for you.

### The hire slots: a joining player in the party

The game keeps three hired avatars at game data `G + 0xb840` (`G = *(main+0x1dc1408)`), `0x3b8` bytes each: `+0` in
use, `+4` the name. The party is four 8-byte entries at `G + 0x1b5dc`, byte 0 the kind (3 = a hired avatar) and byte 1
its slot. `main+0x34c570` rebuilds the live party from the entries. Simulated online fills the slots two ways: Scout
Console hires (`OPT_SCOUT`, `runtime/sim_scout.c`) and Global Nemesis recruits (`OPT_NEMESIS`, `runtime/sim_recruit.c`).
A co-op add-on can put a joining player's character in a slot the same way.

- **In Co-op** neither of ours runs, so the slots are the add-on's. A hire from earlier simulated play is saved with the
  game and can still be in a slot: check `+0` before taking one, and treat a used slot like a taken NPC place.
- **The rebuild** is the game's own function. We call it on the game thread from a hooked call, after writing the
  party entries, and save and restore the guest registers around it (`rt_call` leaves caller-saved registers changed).
- **A hire's hours.** The game's run-out check (`main+0x15db60`, at load and later) reads the slot's start at `+0x378`
  (bit 63 set = known, then POSIX seconds) against the seconds bought at `+0x358`. Without bit 63 it takes the start
  as 0, so the hire has run out and is released at once, with no time left to refund. Set both for a joining player:
  the start to now and the seconds to cover the session. The network clock it counts in is ours in every mode (the
  `nettime` patch set), so it works in Co-op too.
- **The host's save.** If the host saves during a session, the joining players are saved in its hire slots. At the next
  load they are still in the party as hires until their seconds run out, and releasing one early refunds the unused
  time. Clear the slots in `leave` and when the session ends.
- **In Hybrid, simulated online stands down.** Scouting and recruits stay ours in Hybrid unless the add-on registers
  them, so both sides could want the slots. From `online_ext_session(1)` to `online_ext_session(0)` (whatever
  `online_session()` says, which reports a simulated squad first):
  - the Scout Console lists nobody, so nothing new is hired, and we leave hire starts alone and pay no scout rank-up
    rewards (a joining player in a slot would earn them otherwise);
  - Accept and Recruit fields nobody;
  - recruits already in the party head home at `online_ext_session(1)`: their slots and party entries go back at once,
    and the party is rebuilt at our next poll.
  So call `online_ext_session(1)` on the game thread before writing a slot. A Scout Console hire the player already
  has stays in its slot; we never move it, so treat it as taken, as in Co-op.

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
(`runtime/sim_text.c`, `card_options`). A card routed to co-op keeps the game's own text or co-op's, so a real-player
card never says "simulated". Two lines of the squad screen are not one card's: "join a squad from Connect to Server"
follows `connect`, and "your squad and its members are simulated" is written only while all four cards are
simulated online's, so in Hybrid it keeps the game's words.

<a name="proposed-a-registration-call"></a>

## The registration call

**Built.** A co-op add-on tells simulated online it is present, and which options it serves, with one call at start
(`runtime/online_route.c`, declared in `runtime/host.h`):

```c
typedef struct {
    unsigned size;                                     // sizeof(OnlineAddon) as the add-on built it, so the struct can grow
    const char *name;                                  // for the log and the Online mode row
    unsigned options;                                  // 1u << OPT_* for each Online option served
    int  (*create)(char *passcode, int passcode_cap);  // Create Private Squad: 1 = created, passcode filled in
    int  (*join)(const char *passcode);                // Play in Private Squad: 1 = joined, 0 = failed, 2 = pending
    int  (*friends)(void);                             // Play with Friends: 1 = session started
    void (*leave)(void);                               // the player left the add-on's squad
} OnlineAddon;

int  online_addon_register(const OnlineAddon *addon);  // at start, before the Online mode applies; 1 = accepted
const OnlineAddon *online_addon(void);                 // the registered add-on, for #142's card hooks; NULL without one
void online_ext_session(int on);                       // the add-on's squad began (1) or ended (0)
int  online_session(void);                             // SESSION_NONE / SESSION_SIM / SESSION_EXT
```

What it does:

1. **When.** The Online mode is applied once, in `sim_online_init` (`rt_boot`). An add-on registers before that: from
   its mod's load (`main` starts the mods with `rt_mods_start` and waits for them before `rt_boot`) or from native code
   before `rt_boot`. A call after the mode applied is logged (`online: <name> registered after the Online mode
   applied: ignored`) and returns 0.
2. **What is kept.** A copy of the struct, read up to `size`: an add-on built with a shorter struct gets the fields it
   lacks as zero (NULL handlers), one built with a longer struct (a later version) is read up to the fields this build
   knows. `size` must cover `options`, or the call is refused. `name` is kept as a pointer, so it must outlive the run.
   Option bits this build doesn't have are left out, with a log line. One add-on at a time: a second call returns 0.
3. **Then.** `online_coop_available()` says yes, so Co-op and Hybrid apply. The table routes to `ext` the options the
   add-on registered (in Hybrid, all but Connect and Join Your Division): the rest go to `sim` in Hybrid and to `game` in Co-op. In Simulated and Off the add-on serves
   nothing. The log line at start shows the routes, and `online: add-on <name> registered, serving friends create
   passcode` shows what it registered.
4. **The handlers.** #142's card hooks read `online_addon()` and call `create`, `join`, `friends` or `leave` for a card
   routed to `ext`; the hooks and the Lua side (`online.register_addon` filling the same struct) are #142's.
   `create` writes the squad's passcode into the card hook's buffer, `passcode_cap` bytes long (the buffer's size, not
   a player count: the party size stays the add-on's own). `join` answers 1 (joined), 0 (failed) or 2 (pending: still
   connecting to the host). After a 2, the add-on calls `online_ext_session(1)` once the handshake is done, so the game
   sees the squad from that moment, and reports a failure through #142's own report call; nothing on our side waits
   for a second answer. Only #142's card hooks call the handlers, so the routing doesn't change with this.

Tested on the host with a fake add-on (`python tests/online_route_test.py`: accepted, late, one at a time, sizes, each
mode's routes); in the game, the existing Online mode units check that nothing changes without an add-on.

### Proposed: a mixed roster and real players' notices

**Proposed, not built.** For Hybrid's real players next to BLADEs in one squad:

```c
void online_roster_add(const OnlineMember *m);            // a real player into the squad's member list (ids 10.78/16);
                                                          // OnlineMember: id, name, level, class, look, to agree
void online_roster_remove(uint32_t id);
void online_notice(int kind, uint32_t who, const char *text);   // a real player's event as one of our notices
```

Things to settle together:

- **One door.** Settled: one C call, `online_addon_register`, with Lua as a thin layer over it.
- **A "game's own code" route for a card**, beside "mapped to a mod action" and "unmapped: offline toast". Hybrid needs
  it: card 1 must run the game's own path, which simulated online's answers make work.
- **Timing.** Settled: the table is filled once at start; a registration after it is ignored with a log line.
- **One player-facing switch.** Co-op's planned on/off row in the Mods tab and the Online mode row should agree on
  which one wins, so a player never has to set two rows to get one experience.

## Who works on which files

So the two never step on each other:

| Area | Files | Who changes it |
|---|---|---|
| Simulated online | `runtime/sim_*.c` and `.h`, `runtime/squad_local.c`, `runtime/vk_portrait.c`, `shaders/portrait.comp`, `tools/data/sim-online/`, `docs/sim-online/` | simulated online |
| Its patch sets | `recomp/patches-upd.txt`, sets `sim_online`, `squad_local`, `sim_nemesis`, `nettime` | simulated online |
| The routing table | `runtime/online_route.c` (the table, `online_addon_register`, `online_addon`, `online_coop_available`), `runtime/sim_online.c` (`online_owners_init`, `online_session`, `online_ext_session`, `online_ext_on`), the `OnlineAddon` struct and the `OPT_*` / `OWN_*` / `SESSION_*` enums in `runtime/host.h`, `runtime/cfg_rows/sim_online.inc` row `ONLINE_MODE` | shared: changed together |
| The overlap check | `tests/sim_online_hooks_test.py` | simulated online; reads co-op's catalogue |
| Native screen hooks (#142) | `recomp/native_ui.py`, `runtime/mod_native_ui.c` and `.h`, `runtime/native_ui_adapter.c`, `docs/mods/05-native-ui-hooks.md` and their tests | co-op |
| Co-op's add-on | its own folder, its native provider and Lua mod | co-op |

Before changing the other side's files, ask first. That goes for:
- adding an option to the table (both sides read the enum);
- a new patch site near the online manager or the squad screen;
- text rows either side writes over in memory;
- the hire slots and the party entries (see "The hire slots" above);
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
site is a hooked entry or a checked word.

It also checks the text rows, one owner per row. #142 borrows five rows of the game's text in memory: the main message
table (`0xD4EE20D2`) rows `0x12ea`-`0x12ec` and `0x12f1`, and the notice table (`0x65CE551F`) row `0x23e`
(`runtime/message_text.h` there). Simulated online rewrites 22 rows at start, in four tables (`runtime/sim_text.c`),
plus five under a layout test switch that is off by default. The test fails when a `sim_text.c` line lands on a
borrowed row. `sim_text.c` keys rows by their id hash and #142 by row id, so the test records the id of each of our
lines (read once from the game's English text file); a line it has no id for fails until its id is added. It reads the
borrowed rows from `runtime/message_text.h` when that file is in the tree. No game files needed:

```text
python tests/sim_online_hooks_test.py
ok: 28 sim_online sites clear of 11 hook entries (the list as of #142 on 2026-11-22)
ok: 35 sim_text.c lines clear of 5 borrowed rows (the rows as of #142 on 2026-11-29)
```

Checked on 2026-11-28 against #142's current catalogue (11 hooks): all 28 sites are clear. The test covers the
`sim_online` set. The other sets were checked by hand the same day, and none sits on a hooked entry or a checked word.
`sim_nemesis`'s squad screen banner sites lie inside the squad screen's state handler, which #142 hooks at its entry.
Whenever co-op's hook answers that handler without running its body, our banner sites don't run either. That is the
intended order (the hook first), and worth keeping in mind when both are on.

## Open

- `members` and `tasks` asking the table (our side, with the mixed roster).
- `roster_add` and notices for real players (together, shape to agree).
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
