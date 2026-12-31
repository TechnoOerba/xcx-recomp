# Mods that decide

Some choices the game makes can be a mod's: today which art a squad member uses next. The game asks a question, a module answers from what
it is told, and the game carries the answer out by its own rules. Anything the mod leaves open stays the game's.

```json
{"id": "my-mod", "decide": "decide.wasm", "requires": ["mod-choices"]}
```

[examples/mods/heal-first](../examples/mods/heal-first) is a whole one: a member with a healing art that is ready uses it when somebody in the party is under half their HP.

## A question

The module exports a function for each kind of question it answers, and nothing calls it but the game. It is built like any other
([wasm-mods.md](wasm-mods.md#a-module)).

```c
#include "mod_api.h"
#include "squad_choice.h"

void MOD_EXPORT(choose_squad)(void) {
    static SquadFight fight;
    static SquadSelf self;
    static SquadAnswer answer;
    ask_block(0, &fight, sizeof fight), ask_block(1, &self, sizeof self);
    // ... fill answer ...
    answer_block(&answer, sizeof answer);
}
```

| Call | Does |
|---|---|
| `ask_key()` | which one of its kind the question is about |
| `ask_block(which, to, len)` | copies a block of the question into the module's memory and gives its size, 0 when there is none |
| `answer_block(from, len)` | the answer; the last one counts, and what it leaves off at its end is 0. 0: empty or longer than the game takes, and not taken |
| `pass()` | no answer. The same as returning without one |

- **Nothing is kept.** The module's memory is as in its file in every question: a global set in one is not set in the next, and `init` is the script's,
  so a table has to be there from the start (`static const`). What a choice needs to know from before is in the question. All of that memory is put back after each question, so keep it small.
- **No other call.** Those four are all it may use. Any other, the log's and the settings' too, stops it.
- **Several mods.** They are asked in the order of the **Load order** tab, and the first that does not pass has decided. `SquadSelf.recent` shows a mod its own orders only.
- **Co-op.** Nobody is asked for another player's character, or for the companions of the room's owner in a game that joined it: those are chosen for in their own game. Say `"coop": "shared"`
  in `mod.json` when your mod changes how the squad fights, so the mod catalog compares it between the players.
- **Limits.** 10,000 steps a question, 40,000 for all questions of a kind in one frame (past them the question is left out, and what was decided before stays), 256 KB of memory
  that can't grow, 16 mods that decide. Putting the memory back counts for the frame too: a step for every 64 bytes, so many large
  modules in line can use a frame up before the last of them is asked.
- **A module that breaks** a limit, traps or makes a call it may not is stopped until a save loads, and the game's own choice is back. The mod's page in
  the Mod Catalog says so, and the log has the reason. Its script and box go on.

It runs in the middle of the game's frame, on the game's thread, so an answer is there at once.

## `choose_squad`

Asked for each squad member on foot who fights, about six times a second, and before the first art the game's own AI would use in a fight. The character the player controls is never asked for.
`tools/wasm_mod/squad_choice.h` has the blocks: 0 is the fight (`SquadFight`: the party and up to 16 foes), 1 the member asked (`SquadSelf`: their arts and what stands in each one's
way, their last orders and how those ended). The key is the member's place in the party, 1 to 3.

The answer (`SquadAnswer`) is up to 40 orders, the most wanted first. The game goes down the list to the first it can carry out now.

| Order | Does |
|---|---|
| `ORDER_ART` | uses the first of the palette slots in `slots` whose art can go off now, on the member's own target |
| `ORDER_ATTACK` | auto-attacks only. It ends the list |

- **`tag`** is a number of the mod's own, 1 to 255. `SquadSelf.recent` tells under it what became of the last orders: used, or thrown away.
- **`foe`** is -1 for the member's own target, or the index of a foe the order is for. The game doesn't change targets for a mod yet: such an order is passed over while
  the member is on another one.
- **An art's rules stay.** Its recharge, TP, range and the game's other rules count as they do for the player, so an order can't use an art that isn't ready.
- **An answer holds the game's own arts back** until the next question, also when none of its orders can be carried out and when `n` is 0: "do nothing for now". Pass
  to leave the choice to the game.
- **Nobody is asked while an art waits.** An order for an art goes into the game's queue; until the art starts, something takes its place or four seconds are over, the member gets no
  other order, and what the game's own AI asks for is left out. Only a revive or Overdrive goes before it.
- **What stays the game's:** where members walk, whom they fight, revives and Overdrive. A revive or Overdrive takes the place of an art that waits.
- **The `zero` fields** are for what comes later and must be 0. An order with something in one, or of a kind the game doesn't know, is passed over; an answer with something
  in its own counts as a pass, and the log says so once.

`XCX_SQUAD_PERF=2` with the [test hooks](testing.md) logs each new answer, what became of each order, each request of the game's own AI and what the questions cost.
