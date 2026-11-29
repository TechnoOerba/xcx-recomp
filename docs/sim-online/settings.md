# Simulated online: settings

> **Status:** Built and running in our test builds.

All of them are in the F1 menu, **Game** tab, **Online** group, and in `xcx.ini`, section `[game]`. Rows that can't
be used right now stay visible, grayed, with the reason in their description.

| Row | `xcx.ini` | Values | Default | Applies |
|---|---|---|---|---|
| Online mode | `online_mode` | `off`, `simulated`; `coop`, `hybrid` once a co-op add-on is installed | `simulated` | at the next start |
| Online world | `sim_world` | `living` (Living Mira), `classic` | `living` | at the next start |
| Squad activity | `sim_activity` | `quiet`, `steady`, `lively` | `steady` | at once |
| Content packs | `mods/sim-online-packs.txt` | the packs that are on | none | at the next start |

## Online mode

- **Simulated:** Connect to Server works and every Online option is simulated on this computer.
- **Off:** online play as the game has it. Connect to Server says it can't connect, no simulated squad exists, and
  none of simulated online's files is read or written. The one patch that stays on is the game's network clock, so a
  save that holds a hired BLADE still loads ([saves.md](saves.md)).
- **Co-op** and **Hybrid** are for a co-op add-on that plays with real people ([coop.md](coop.md)). They are listed
  only once such an add-on is installed; until then the description says so. Hybrid keeps your division's squad
  simulated while friends and private squads go to the add-on.
- The mode is read once at start: switching mid-session would leave the game's text and its online state half one way
  and half the other. The row is grayed while you are in a squad.
- An older `xcx.ini` with only `sim_online = 0` or `1` still works: 0 means Off, 1 Simulated.

## Online world

- **Living Mira:** your division is your home ([living-mira.md](living-mira.md)): squads mostly of your division,
  division squads with passcodes, recruiting notices from the other divisions, regulars and visitors, the squad chat,
  division points, ranks and perks, the weekly division ranking.
- **Classic:** the online as shipped: squads mix all divisions, only your own private squad has a passcode, no chat,
  no division points. The game's own wording for Quick Assignment and the squad screens stays.
- Grayed while Online mode is Off.

## Squad activity

How many squad mates are online, following this computer's clock: quietest overnight, busiest in the evenings and at
weekends, weekdays at about 80% of the weekend peak and Friday evening at 90%.

| Value | Overnight | Weekend evening |
|---|---|---|
| Quiet | about 3 | about 14 |
| Steady | about 7 | about 24 |
| Lively | about 12 | the full 32 most evenings |

A busier squad finishes squad tasks faster, talks more often in the squad chat and wears a Global Nemesis down
sooner. It applies at once; a Global Nemesis already up changes pace from that moment, without a jump.

## Content packs

Shows how many listed packs are on ("N of M on"). Its description lists each pack: on, with what it adds, changes or
removes, or skipped, with the reason. Switch packs in the F1 Mods tab or XCX Setup's Mods window; both write
`mods/sim-online-packs.txt`. Living Mira only reads packs; the row is not grayed in Classic so packs can be prepared.
The format: [packs.md](packs.md).

## Built-in mods

Some parts of simulated online ship as mods in the **Simulated Online** group of the mod library, on by default, which
can be turned off like any mod (F1 Mods tab, XCX Setup). Today that is **Division ranks** ([mods.md](mods.md)).
