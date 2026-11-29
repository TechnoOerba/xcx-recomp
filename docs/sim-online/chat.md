# Simulated online: the squad chat

> **Status:** The engine, triggers and variables are built and running in our test builds. The lines themselves are
> being rewritten, and the parts under "Not yet" are still to come.

In Living Mira the regulars and visitors who talk ("talkers") say lines in the squad chat, shown as notice cards
([social-and-notices.md](social-and-notices.md)). Classic has no chat. Code: `runtime/sim_chat.c` (the engine),
`runtime/sim_vars.c` and `runtime/sim_vars_world.c` (variables). Lines: `tools/data/sim-online/lines.txt` and content
packs ([packs.md](packs.md)). All of it is our own writing.

## Who speaks

- Only talkers in your squad, with a few exceptions: when you visit another squad, come home, or come back after days
  away, people you know in your division who are online elsewhere (friends, or an hour or more together) may say so,
  and a division welcome comes from everyone of the division who is on.
- Lead talkers weigh double when four or more talkers are here; visitors weigh more, and more again when something
  happens in the squad (they react). Anyone who spoke in the last 20 minutes weighs a quarter.
- No voice twice in a row while another talker is here, except a friend or a visitor.

## How often

- An ambient chat every 7-12 minutes at Steady (10-16 at Quiet, 4-8 at Lively) when five or more talkers are in the
  squad, stretched when fewer are (one talker at Steady: 35-60 minutes). One gap in eight is a longer lull.
- An **exchange** (a line and a reply 4-8 seconds later) and a **thread** (an opener and one to three replies, 6-12
  seconds apart, from whoever is here) each count as one chat. About three ambient chats in ten start a thread when its
  opener is here and someone can reply.
- A thought that needs room is a two-part line: two cards from the same speaker, one chat.

## Triggers

Events get a line 5-20 seconds later, but only when the last chat was three or more minutes ago; otherwise they pass.
An important event about to come due holds back a lesser one.

| Trigger | When |
|---|---|
| join | you join: every friend in the squad welcomes you, plus one or two others |
| tasks | squad task news; all five done gets a cheer |
| follow, friend | you follow a talker; they follow back |
| with, arrival | a talker arrives in the squad |
| level milestones | your level passes a milestone (high and low lines) |
| visit, home | you visit another division's squad by passcode, and come back |
| back | you return after three or more days away |
| newdiv, divchange | you pick a division: everyone of it who is on welcomes you, one after another; a friend from the old division says goodbye |
| idle | ambient lines, by stage, time of day on Mira, the speaker's own level and yours |

**Stages:** each talker knows you as new, familiar (after an hour in a squad together), a friend (followed and
followed back) or an old friend (ten hours together as friends). Greetings pick the stage's lines, and a line for a
stage plays once.

**Repeats:** a speaker plays all their lines for a trigger before repeating one, and none twice in a session. What has
been said is remembered in `<profile>\sim-online\chat.txt`.

## Variables

A line can name live things: `{you}`, `{yourdiv}`, `{yourlevel}`, `{area}`, `{daytime}`, the speaker's own kills,
tyrants, days on Mira and rank, `{tasks}` (your kills and pickups toward squad tasks this session), `{taskleft}`, `{online}`, `{topdiv}` (this week's leading division),
`{nemesisrp}` and `{attempts}` (the Global Nemesis up now), `{yourlast}` (the last notable enemy you defeated),
`{friend}` and `{other}` (someone here), `{their.name}` (the speaker a reply answers), and `{registry.<role>}` (a
Scout Console registry BLADE known for a role, changing daily: `exp_farmer`, `bonjelium`, `treasure`, `timeattack`,
`lowlevel`).

- `{lo-hi}` (such as `{23-72}`) is a number picked fresh in that range each time, for counts that aren't live values. It
  doesn't count as a number line for the rationing below.
- A talker who types in lowercase (the `typing` cast key, [packs.md](packs.md)) says the values too in lowercase, apart
  from their own name.
- A line whose variables can't all be filled right now is skipped, never shown with a hole.
- A speaker's own numbers come from their seed, level and time on Mira, so they say the same number in every line and
  it grows between meetings. Tallies are said the speaker's own way: exact, or rounded down so the line's words hedge
  them ("past {kills}").
- Rationed: a line with your name at most once in 20 minutes, a line with a number at most one in six.
- An unknown variable in a pack is a load problem: the pack check lists it and the line is skipped.

## Writing lines

Lines are data in the content pack format: `[lines <key>]` for one talker's lines by trigger, `[exchange <id>]` for
a line and its reply, `[thread <id>]` for openers and replies (`open <key|any>`, `reply <key|any>`, optional
`when: night` and `needs: level>=N scout`). The built-in lines are `lines.txt` and `scout-tips.txt`. The format and its checks: [packs.md](packs.md).

## Not yet

- `needs:` knows your level and whether the Scout Console's registry is there; the region you are in, the story
  chapter and a Skell are later needs (a thread asking for one stays off).
- The registry arrives with the Scout Console ([scouting.md](scouting.md)); until then the tips that name its BLADEs
  (`scout-tips.txt`) stay quiet.
- Some triggers are written but don't fire yet: helping a rookie, and a rookie's level-up and class rank (they
  wait for the rookies' arcs).
- `{weather}`, a task target's name, the Nemesis's name and weapon names are not read yet; lines using them skip.
