// The squad's choices given to mods: choose_squad (mod_choice.h), asked by the squad executor (squad_exec.h). The blocks are squad_choice.h's:
// 0 the fight, 1 the member asked, whose place in the party is the key; the answer is a SquadAnswer, from which a mod may leave off the orders it
// doesn't use.
#include "mod_choice.h"
#include "squad_exec.h"
#include <stddef.h>

static void to(int who, void *self) { squad_choice_recent((SquadSelf *)self, who); }

static int from_mods(const SquadFight *f, SquadSelf *s, SquadAnswer *out) {
    WasmQuestion q = {.key = s->me, .nblocks = 2, .block = {{f, sizeof *f}, {s, sizeof *s}}, .answer = out, .cap = sizeof *out};
    return mod_choice_ask(MOD_CHOICE_SQUAD, &q, to, s);
}

static void changed(int any) { squad_choose(any ? from_mods : NULL); }

void squad_question_init(void) {
    squad_choose(NULL);   // the hooks are there before a mod asks for them on another thread
    mod_choice_listen(MOD_CHOICE_SQUAD, changed);
}
