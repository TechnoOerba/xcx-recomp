# Simulated online: Rankings

> **Status:** Built and running in our test builds. Two gaps are still open (see Limits).

Online > Rankings (in a squad) lists the game's 45 leaderboards: eight time attacks, then 37 statistic boards. A board
opens a range picker with four views (Top 100 and Your Ranking, each for the world and for friends), then the game's
own table: rank, the avatar (face, level, division icon), class, weapons and the result. Offline the table was always
empty. Code: `runtime/sim_rank.c`.

## What fills it

- **The world** is the pool: every board lists the pool's BLADEs as full records, the same ones the Player List shows.
- **You** appear as yourself (your face, class and weapons), placed by your real play statistic for that board, read
  from the game's own statistics. Your entry has an id of its own, apart from the pool's and a co-op add-on's.
- **Friends views** show the BLADEs you follow, with the friend icon, plus you.
- **Time attacks** read as times, lowest first.
- **A BLADE's value** comes from a typical value for an active level 60 player on that board (our estimate), scaled by
  the BLADE's level and how much they play, with a spread of its own; counts grow 50% a year.
- **Your Ranking** shows the 50 places above you to the 49 below.

## Boards of our own

- **Division Points** (Living Mira): the board the game used for an obscure online statistic becomes your division's
  board, listing its BLADEs by their points in it and you by your ledger points ([divisions.md](divisions.md)). It
  counts with or without the Division ranks mod. In Classic the board keeps its own name and data.
- **Global Nemesis:** the game's Nemesis board lists the BLADEs' RP over the events and places you by yours, recruits
  credited under their names ([nemesis.md](nemesis.md)).

## How it hooks the game

Online, the screen's fetch asks Nintendo's leaderboard service and its reply fills a global list of 0x398-byte
entries (a rank, a result, and the same player block as the Player List). `sim_rank.c` `sim_ranking_fetch` answers the
fetch itself: it fills that list from the pool and you and reports the fetch done, so the game builds its own table
([hooks.md](hooks.md)).

## Limits

- Your own time attack bests aren't read yet, so you aren't on the time attack boards; boards with no statistic of
  yours (the weapon manufacturer boards, among others) leave you out of Your Ranking.
- Your Ranking puts the cursor on the first row rather than on yours.
