# Simulated online and your saves

> **Status:** The files and rules below are what the code does in our test builds. That a save loads and plays
> normally with simulated online off, or on a build without it, is what they are designed for; a test that proves it
> comes with the first code pull request.

The goal: turning simulated online off, or going back to a build without it, is designed to leave a save that loads
and plays normally. This page lists everything simulated online writes, where, and what happens to it in each case. Paths are
shown for a game in `E:\XCX\`; `<profile>` is the game's profile folder and `<save>` its save folder.

## The rules

1. **Nothing of ours goes into the game's save data.** What simulated online needs to remember lives in files of its
   own: per save in the mod state file beside each save slot, or per player in the profile. The game's flags and
   marks are never borrowed, because every one of them already means something to the game.
2. **What lands in the save, the game writes itself.** Rewards (Material Tickets, items, Nemesis materials), a hire, a
   follow and a division change go through the game's own calls, so the save holds them exactly as an online session
   would have left them, and a build without simulated online reads them as the game's own.
3. **Missing or broken files of ours mean a fresh start, never a broken game.** Each file is read with checks; one
   that fails them is ignored and the part it belongs to starts over.
4. **Off means off.** With Online mode Off, none of our files is read or written, and none of our patches is active
   except the game's network clock (below).

## Per save: the mod state file

`<save>\mods\state-<slot>.json`, one file per save slot ([../mod-state.md](../mod-state.md)). It is written into the
save's working copy right before each game save, so it is committed, backed up and copied with the save files. It
records the save's own time and is applied only when the loaded save carries that same time, so a file left over from
an older save in the same slot never lands on a newer one. A checksum guards it.

| Section | Holds |
|---|---|
| `sim-online` (always read) | each division's points, this week's points and the week, last week and its winner, the squad share; Global Nemesis: the event, your attempts and amounts with their times, attempts used and the last reset, Squad activity changes during the event, the last RP tenth posted, the events claimed, the latest clock time seen |
| `sim-online.division-ranks` (only while the Division ranks mod is on) | each division's rank, the gifts paid, mastery time and the last nudge |

A section whose mod is off is kept untouched in every later file, so turning the mod on again brings its progress
back. The values are read again at every load and reach the file only at the game's own save: loading another save
brings that save's divisions and Nemesis state, and quitting without saving forgets an attempt, as the game forgets
any unsaved progress.

**Each save is its own player for Global Nemesis.** A save claims an event's reward set once: both our claimed list
and the game's own last-claimed index, which the game keeps in its save, say so. Another save that took part claims
its own set. Loading an older copy of a save brings back that copy's own claims.

## Per player: the profile

`<profile>\sim-online\`. These belong to the player rather than to one playthrough:

| File | Holds | Why per player |
|---|---|---|
| `roster.txt` | the pool's seed and when it was made | the same people in every save, as online |
| `friends.txt` | the BLADEs and regulars who followed you back | friends are people, not save data |
| `private.txt` | your private squad's passcode and when it was made | one passcode per player, as online |
| `chat.txt` | the squad chat's memory: when you last met each regular, how well they know you, lines already said | the regulars remember you, not a save |
| `divisions-day.txt` | the last daily supply, today's squad share, the last weekly prize | once a day per player: switching saves never pays twice |
| `nemesis-clock.txt` | the latest clock time any save has seen during a Global Nemesis | setting the clock back and loading another save never refills a pool |

## In the mods folder

| What | Where |
|---|---|
| The built-in Division ranks mod and the record of built-in parts | `mods\sim-online.division-ranks\`, `mods\sim-online-builtin.txt` ([mods.md](mods.md)) |
| Which content packs are on | `mods\sim-online-packs.txt` ([packs.md](packs.md)) |

## In the game's save, written by the game

| What | Online mode Off | A build without simulated online |
|---|---|---|
| Rewards paid: tickets, items, credits, Nemesis materials | ordinary items, kept | kept |
| Followed BLADEs (ids in the game's follow list) | kept; like any followed player offline, the game can't fetch their records | the same |
| A hired BLADE (the game's hire slot and its start time) | loads; its hours keep running and it is released when they run out | see "Known limits" |
| Your division | the game's own choice, unchanged | unchanged |

One exception to rule 2: the rank 10 perks that pay credits or Miranium add to those two totals in the game data
directly, as the recomp's money cheat does, because the game has no call for them that we know of. Afterwards they are
ordinary totals.

## Edge cases

- **The clock set back:** the latest time seen is kept, so a Nemesis pool never refills, attempts never come back and
  no daily supply is paid twice. **Set forward:** the world moves on, as it would online.
- **A New Game** starts an empty mod state for that slot.
- **Mod state off** (`mod_state = 0`): the division points and the Nemesis state fall back to one file each in the
  profile, and there are no ranks (features that ship as mods need the mod state).
- **Older builds' profile files** (`divisions.txt`, `nemesis.txt` in `<profile>\sim-online\`) are taken over by the
  first save loaded and renamed `.migrated`.
- **A deleted or broken file of ours:** that part starts over. For a Global Nemesis this means your share of the event
  up now is 0 and you have today's ten attempts; the crowd's part follows the clock, so the RP bar is still right. Rewards
  already claimed stay in the save.
- **Changing division** keeps every division's points apart; each attempt or activity counts for the division you were
  in when it happened.

## Known limits

- A save holding a hired BLADE on a build without simulated online: that build has no network clock offline, and the
  game counts the hire's hours in it. Not checked yet.
- Friends, the private squad and the chat's memory are shared by every save in a profile, by design (table above).
