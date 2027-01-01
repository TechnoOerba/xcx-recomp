// Squad choices carried out (runtime/squad_exec.c): the engine asks a chooser what a squad member does next
// (squad_choice.h) and does it inside the game's own calls. With no chooser, the squad hooks stay off.
#pragma once
#include "squad_ai.h"
#include "squad_choice.h"

// The chooser: who chose, 1 to 255, with *out; 0 to leave the member to the game's own AI; -1: it could not be asked just now, so all stays
// as it is. On the game thread, once per question. s->recent is empty until squad_choice_recent fills in what became of who's own orders:
// their tags mean nothing to another.
typedef int SquadChooser(const SquadFight *f, SquadSelf *s, SquadAnswer *out);
void squad_choice_recent(SquadSelf *s, int who);
void squad_choose(SquadChooser *fn);   // NULL: none. Any thread; it logs nothing, as it may be called inside a question

// squad_view.c: the blocks, filled for the member asked (its position is s->me); 0 when there is nothing to choose on.
int squad_view(struct Cpu *c, const SquadMember *m, const uint8_t weapon[2], SquadFight *f, SquadSelf *s);
void squad_view_weapons(const SquadMember *m, uint8_t out[2]);   // the weapon types worn: ranged, melee
