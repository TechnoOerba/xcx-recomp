// Simulated online's own notices: the cards the overlay draws in
// place of the game's top-left notices. sim_online.c's feed and sim_chat.c post them from the game thread;
// ui/menu.cpp takes a snapshot every frame on the present thread. C, also included by the C++ overlay.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SIM_CARD_CHAT, SIM_CARD_JOINED, SIM_CARD_LEFT, SIM_CARD_FRIEND, SIM_CARD_ACHIEVEMENT, SIM_CARD_TASK,
    SIM_CARD_NEMESIS, SIM_CARD_DIVISION, SIM_CARD_SQUAD, SIM_CARD_SCOUTED, SIM_CARD_KINDS
} SimCardKind;

enum { SIM_CARDS_MAX = 8 };

typedef struct {
    uint32_t id;
    int kind;              // SimCardKind
    int who;               // the BLADE of the pool it is about (portrait, division, friend), or -1
    uint32_t parent;       // a reply: the card it answers (0: none)
    int typing;            // the replier is still typing: no text yet
    int division;          // 0..7, -1 none
    int friend_;
    int own_logo;          // no face: the player's own division logo instead of the BLADE emblem
    char name[64];         // the speaker, or the card's title
    char sub[64];          // a dim second line (Joined squad: level and class)
    char text[400];        // the line (wrapped to three lines by the overlay)
    uint64_t shown_ms;     // when it went up (plat_now_ms)
    uint64_t until_ms;     // when it starts to leave
} SimCard;

// Post a card; returns its id. who >= 0 fills name, division and friend from the roster (name may override).
uint32_t sim_card_post(int kind, int who, uint32_t parent, const char *name, const char *sub, const char *text);
// A typing card for BLADE who under parent (once; it stays until said, dropped, or 20 s), and the reply that replaces
// it (sim_card_post with the same who and parent turns the typing card into the line). sim_card_drop_typing: the
// reply won't come (they left).
void sim_card_typing(int who, uint32_t parent);
void sim_card_drop_typing(int who);
// The cards to draw now (newest last) and how far each has come or gone: in_t 0..1 while sliding in, out_t 0..1 while
// leaving. Hidden (cutscene, movie, our menu, hidden HUD) the clocks stop.
int sim_cards_snapshot(SimCard *out, float *in_t, float *out_t, int cap, uint64_t now_ms);
// Whether the cards are drawn instead of the game's notices: simulated online, unless test knob XCX_SIM_CARDS=0.
int sim_cards_on(void);
// While hidden (cutscene, movie, menu, hidden HUD): new chat cards are dropped, others wait.
void sim_cards_hidden(int hidden);
// 2 while a cutscene or movie plays (cards hide, new chat is dropped), else 0.
int sim_cards_scene(void);

#ifdef __cplusplus
}
#endif
