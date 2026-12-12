// The game's loaded characters (party members, their Skells, enemies) and who each one targets, read from game memory
// (battle_actors.c). XCX DE 2.0.0 only: everything returns 0 on another version. Plain reads, any thread.
#pragma once
#include <stdint.h>

// The sides, as the game's actor registry marks its groups.
enum { ACTOR_PARTY = 0x04, ACTOR_SKELL = 0x10, ACTOR_ENEMY = 0x20 };
typedef struct {
    uint64_t act;      // the actor object
    uint32_t handle;   // the game's name for it; targets are handles too
    uint32_t side;     // ACTOR_*
    uint32_t target;   // the handle of its current target, 0 none
    int fighting;      // in a fight
    float pos[3];      // its feet
} BattleActor;

int battle_actors_available(void);               // this game build has the addresses
uint64_t battle_actor_of(uint32_t handle);       // handle -> actor, 0 when it is gone
uint64_t battle_actor_leader(void);              // who the player drives: the leader on foot, or the Skell they pilot
int battle_actor_fights(uint64_t act);
// Every actor of the three sides (fighting: only those in a fight), at most max. Reads every loaded actor.
int battle_actors(BattleActor *out, int max, int fighting);
// Reads the n actors of an earlier list again and drops the ones that are gone or no longer fight; the new count.
int battle_actors_refresh(BattleActor *list, int n);
