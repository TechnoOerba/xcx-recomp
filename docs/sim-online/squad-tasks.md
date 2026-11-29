# Simulated online: squad tasks

> **Status:** Built and running in our test builds.

While you are in a squad, a squad task runs each hour on the real clock, through the game's own task manager:

- The Navigation Panel's Squad Tasks tab shows the five targets and the time left; targets get their map marks.
- Your own kills and pickups count down; a cleared target ticks; all five cleared ends the task with the game's
  completion notice. When time runs out, the task ends.
- The next task starts on the hour. A task finished early leaves the rest of its hour free; one that ran out is
  followed at once.
- Leaving the squad (returning to the title) ends the running task. With Online mode Off none of this runs.

## Where the tasks come from

The targets, their counts and the time limit come from the game's squad mission tables, a row picked by the schedule
from the rows with no story condition. `runtime/squad_local.c` builds the task document the server used to send and
hands it to the game's own apply function, which fills the task manager as it did online.

## Squad mates help

Online, the server's next document carried the whole squad's remaining counts. Here `runtime/squad_local.c` plays the
server: every half minute it asks the roster how much the squad mates did (`sim_roster_contribute`), takes your own
counts off, and applies the document again.

- Each online squad mate picks one target and sticks with it until it is done or they go offline. The pick is
  weighted by their division's focus and by how tough the target is.
- A busier squad helps more ([settings.md](settings.md), Squad activity); the squad's pace slows smoothly near the
  end, so a target is rarely finished for you in the last moments.
- In Living Mira, mates are fastest at their own division's kind of target.

## Rewards

- The game's own Material Tickets per count you make, through its own counter.
- On top, the per-target and all-five bonuses the server used to pay, through the game's ticket call.
- In Living Mira, division points for a target you counted on and for all five ([divisions.md](divisions.md)); at
  division rank 4, extra tickets on targets of your division's kind.

## How the panel's clock works

The panel asks the online session for the server's time and uses 0 when there is none. So the task's start and end
are kept relative to now on every controller read, and with "now" at 0 the panel shows the real time left. The patch
sites that let the kill and pickup handlers count without a session are listed in [hooks.md](hooks.md).

## Limits

- Rows with a story condition are left out until the condition is checked.
- Squad missions at the Network Console (the online missions with other players) are not simulated yet.
