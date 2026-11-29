// The division card (simulated online, Living Mira): the game's Change Division screen (Customization Center) gets a card for the highlighted division over its
// right panel: rank (ring), points and the gauge to the next rank, Division Support's level, this week's place and the
// perk ladder. runtime/sim_div_card.c keeps what the game shows; runtime/ui/menu.cpp (division_card_draw) draws it.
#pragma once
#include <stdint.h>

typedef struct {
    int division;        // 0..7, the game's order (Pathfinders .. Mediators)
    int current;         // the player's own division
    int ranks_on;        // the Division ranks mod is on (else points only)
    int rank;            // 1..10 (0 with ranks off)
    double points;       // the player's points in this division
    double from, to;     // the points of this rank and of the next one (to = from at the top rank)
    int week_place;      // this week's place of the division, 1..8
    double week_mine;    // the player's points in this division this week
    double week_total;   // the division's total this week so far
    double week_above;   // the total of the division one place above (0 when it leads)
    int week_days_left;  // days left in the week, 1..7
    int last_winner;     // this division won last week (its +10% points this week)
    int support_level;   // Division Support's usual level at this rank (0 below rank 6)
    const char *name;    // "Reclaimers"
    const char *perks[5];   // the perks of ranks 2, 4, 6, 8, 10 (our text)
    int perk_live[5];       // 1 the perk acts in game, 0 not built yet (the card says "coming")
    int mastered;           // rank 10: mastered (its signature stays with the player)
    int masteries;          // how many divisions the player has mastered
} SimDivCard;

// Moments over play (no input, play goes on): the rank-up banner and the weekly results. The game's
// thread queues them, the overlay draws the one at the front for its length.
enum { SIM_MOMENT_RANKUP = 1, SIM_MOMENT_WEEK = 2 };
typedef struct {
    int kind;
    uint64_t start_ms, length_ms;   // set when it reaches the front
    int division, rank;             // the rank-up: the division and its new rank
    unsigned gift;                  // the rank-up gift (Material Tickets)
    const char *perk;               // the perk this rank unlocks (even ranks), else NULL
    int perk_live;                  // 0 the perk is not built yet ("coming")
    char next[96];                  // rank 10: the division to try next, else empty
    int order[8];                   // the week: the divisions by place
    double totals[8];               // their totals, in place order
    int me, place;                  // the player's division and its place (-1 / 0 none)
    double mine;                    // the player's points in that division that week
    unsigned tickets, credits;      // the player's prize (0 none)
} SimDivMoment;
void sim_div_moment_rankup(int division, int rank, unsigned gift, const char *next);
void sim_div_moment_week(const int order[8], const double totals[8], int me, int place, double mine, unsigned tickets,
                         unsigned credits);
// The moment to draw now: 1 and it, with t = seconds since it started.
int sim_div_moment_now(SimDivMoment *out, float *t);

// The screen is open (seen in the last few frames): 1 and the highlighted division's card.
int sim_div_card_now(SimDivCard *out);
const char *sim_div_name(int d);   // sim_div.c: "Reclaimers" (0..7)
// Generated C, at the entry of the screen's per-frame update (recomp/sim_hooks.py): x0 = the screen object.
void sim_div_card_screen(uint64_t screen);
// Generated C, at the entry of the game's message window's per-frame update: a dialog is up (the card stands aside).
void sim_div_card_dialog(void);
