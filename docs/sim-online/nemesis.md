# Simulated online: Global Nemesis

> **Status:** The schedule, the pool, the fight, rewards, the ranking and Accept and Recruit are built and running
> in our test builds. Still being designed: an RP bar that moves during an attempt, the division rank 8 perk, and
> squad missions (see Limits).

Online, the game's two world bosses were fought by everyone at once: a shared pool of resurrection points (RP) that
every player's attempts wore down, with rewards at the fall. The game gets the bosses from the server, so offline its
banners say the Nemesis is not available. Simulated online plays the server. Code: `runtime/sim_nemesis.c` (schedule,
pool, attempts, share, rewards, ranking), `runtime/sim_recruit.c` (Accept and Recruit).

## The schedule

- One Nemesis at a time, the two taking turns by calendar week.
- Each appears **Friday 18:00 local time** and stays until its pool is empty; then the squad screen counts down to the
  next Friday. Friday evening is when the squad curve peaks, so the crowd and the boss arrive together.
- It always falls before the next one: if the pool isn't empty by Thursday 18:00, the crowd's pace doubles for the
  last day.
- Which one is up depends only on the calendar, so two players on the same date see the same boss.

## The pool

- 1,000,000 RP, as online. The pool is a function of time, not a running counter:
  `RP(t) = 1,000,000 - crowd(appearance .. t) - your attempts`.
- The crowd's part is the squad curve's online count integrated over the event for your Squad activity, scaled so it
  empties the pool in about 72 hours at Steady, 36 at Lively, 120 at Quiet from a Friday start. The last 5% goes at
  half pace, so there is always a window to land the last blows yourself.
- Nothing runs while the game is closed, and nothing is lost: connecting days later gives the right number at once.
  Changing Squad activity mid-event changes the pace from then on, without a jump.
- While a Nemesis is up, the squad runs up to 8 fuller.

## Fighting

- The squad screen shows the Nemesis up as active, with its attempts, and points to the Network Console in the
  barracks; the other's banner counts down to its appearance. A banner whose story condition your save hasn't met stays
  as the game shows it.
- **Accept with This Party** at the Network Console starts the fight with your party: the arena, the boss's RP bar at
  our pool's value, the timer.
- **Accept and Recruit** brings in up to three squad BLADEs, at their own levels and gear, as party members through the
  game's own hire slots and party rebuild. Each posts a notice with their portrait when they answer. After the attempt
  your own party comes back and the hire slots are restored; recruits head home if no attempt ends within 12 minutes
  of their arrival and the boss hasn't been hit for 5.
- **An attempt counts at its end**, when the game reports it (a wipe counts too). Your share is the damage you dealt
  yourself: every hit is credited to its attacker, so recruits' damage counts as theirs (it joins the crowd's and shows
  on the Rankings board under their names).
- **10 attempts a day** while it is up, reset at 04:00 local time. The notices show how many are left.

## Notices and rewards

- The game's own Nemesis notices at their moments: active (on appearing, or when you connect while one is up), each
  tenth of the pool gone (after a long absence only the latest, not a burst), defeated, rewards available.
- Living Mira adds the squad's lines around them through the chat ([chat.md](chat.md)), and `{nemesisrp}` and
  `{attempts}` for lines that name them.
- **At the fall** you are placed among the BLADEs who fought it (about 120 of the pool, more at Lively), each with a
  share from their level and habit. With at least one finished attempt, a set waits in **Online > Rewards > Global
  Nemesis Rewards**: one of the boss's materials by your RP tier, plus 240 Material Tickets (+120 in the top quarter,
  +120 in the top ten). It is paid when you claim, once per appearance. Without an attempt you get the news, not the
  set, as online.
- The fight's own result screen pays its own materials, through the game's tables, unchanged.
- In Living Mira the event also earns division points ([divisions.md](divisions.md)).

## Rankings

Online > Rankings' Nemesis board lists the BLADEs' RP over the events and places you by yours
([rankings.md](rankings.md)).

## Co-op and Hybrid

Global Nemesis is an option of its own in the owner table ([coop.md](coop.md)): ours in Simulated and Hybrid, the
add-on's in Co-op, the game's in Off. Because the schedule follows the calendar, two partners in Hybrid always see the
same Nemesis on the same day, each game keeping its own pool; real players' amounts could join through one call later.

## Saves

The event, your attempts and amounts, claimed events and the latest clock time seen are kept per save in the mod state
file ([saves.md](saves.md)). Each save is its own player: its own share, attempts and claims. A clock set back never refills the pool or
returns attempts, in any save (the profile keeps the latest time any save has seen). A lost file means your
share of the event up now starts at 0 with today's ten attempts; the crowd's part follows the clock, so the bar stays right.

## Limits

- The RP bar in the fight stays at its starting value during an attempt; the attempt's damage is counted at its end.
- The division rank 8 Nemesis perk is still in design.
- Squad missions (the Network Console's other online missions) share the fight launch built here; simulating them is
  still in design.
