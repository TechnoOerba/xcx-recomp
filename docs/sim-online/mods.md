# Simulated online's built-in mods

> **Status:** Built and running in our test builds.

Some parts of simulated online are built into the runtime but ship as mods, so a player can turn them off like any
other mod. They are parts of the **Simulated Online** group in the mod library (`group = sim-online` in
`library.ini`). Each one switches its feature on through the mod state's runtime features and keeps its per-save
numbers in its own section of the mod state file ([mod-state.md](../mod-state.md), "Features of the runtime that mods
switch on"), so its progress stays dormant while it is off.

| Part | Mod id | What it turns on |
|---|---|---|
| Division ranks | `sim-online.division-ranks` | Ranks 1-10 on its own curve (rank 6 at 28,000 points, rank 10 at 58,000: about 12 and 25 hours in a division's style), their gifts and rank-up banner, the daily supply, every rank perk and Division Support (`runtime/sim_div.c`). Without it, division points still count, feed the weekly ranking (its results and prizes by place) and Global Nemesis; the division notices and the Change Division card show points and the week only. |

## Installing and keeping them

`runtime/sim_mods.c` installs them from `tools/data/sim-online/mods/` (embedded in the exe) into the mods folder:

- **First start:** each part is installed, switched on, and put last (lowest) in the priority list.
- **After that,** it behaves like any installed mod. The player can turn it off or move it in the priority list.
- **No Remove.** It can't be downloaded again, so it can't be removed. Its `library.ini` says `builtin = 1`; the F1
  Mods tab and XCX Setup grey out Remove and say why.
- **Deleted by hand:** it gets its files back at the next start, on or off as `romfs-enabled.txt` says.
- **Updates:** `mods/sim-online-builtin.txt` records the version of each part's files. A newer build updates the
  files in place and leaves the part on or off as it was.
- **Not installed:** with `XCX_SIM_BUILTIN_MODS=0`, or into a mods folder that is a link (a junction or symbolic link)
  to another game folder's.

## Divisions: what is kept where

- **Per save, in the mod state file:**
  - Section `sim-online` (a runtime owner): each division's points, this week's points and the week, and last week's
    winner.
  - Section `sim-online.division-ranks`: each division's rank and the gifts paid.
- **Per player, in the profile** (`sim-online/divisions-day.txt`): the last daily supply and today's squad share.
  Switching saves never pays a second supply or share on the same day.
- **Migration:** the first save loaded takes over an older build's `sim-online/divisions.txt` (renamed `.migrated`).
- **Mod state off** (`mod_state = 0`): that profile file is the ledger, without ranks.
