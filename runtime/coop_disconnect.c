// The main menu's Online > Disconnect: leaves the co-op squad, as the details screen's Leave does, after a question in
// the game's own confirm box (docs/sim-online/addon.md "Disconnect"). The row is the mod menu's (mod_menu.h); the menu
// waits while the box is up, as it does for its own rows' screens, and after a yes until the squad is left. Everything
// here runs on the menu's thread. XCX DE 2.0.0 only, like the row's hooks.
#include "coop_disconnect.h"

#include <string.h>

#include "coop_addon.h"
#include "coop_couch.h"
#include "host.h"
#include "mod_menu.h"
#include "ui_text.h"

#define MAIN 0x7000000000ull
#define UI_MANAGER (MAIN + 0x1dc1410)   // pointer to the object that opens the game's windows and screens
#define F_BOX_INIT (MAIN + 0x5bc920)    // (box): empty
#define F_TEXT_SET (MAIN + 0x9262cc)    // (text, UTF-8): takes a copy, and lets go of what it held
#define F_TEXT_FREE (MAIN + 0x926214)   // (text)
#define F_BOX_OPEN (MAIN + 0x929fdc)    // (manager, box): takes a copy of the box
#define F_BOX_ANSWER (MAIN + 0x92a0d4)  // (manager): 0 while it is up, then the choice from 1 on, or -1 for B
#define F_BOX_CLOSE (MAIN + 0x92a0a4)   // (manager): lets go of it, and of its answer

// The box as the game's code builds it on its stack: up to seven choices, each with two texts of 0x30 bytes (the second
// stays empty here) and the two words main+0x5bc9a8 gives one, then their number, the question and whether B closes it.
enum { BOX_SIZE = 0x330, CHOICES = 8, CHOICE_SIZE = 0x68, CHOICE_BYTE = 0x60, CHOICE_WORD = 0x64, COUNT = 0x2e0, QUESTION = 0x2e8,
       B_CLOSES = 0x328 };
enum { ANSWER_YES = 1 };
static _Alignas(16) uint8_t box[BOX_SIZE];
static int up;          // the box is open, with the words for this squad (COOP_SQUAD_)
static int leaving;     // how often the menu still waits for the squad to be left, so that the row is gray when the list is back
enum { LEAVE_ASKS = 120 };      // the next controller read leaves, so this is only so that no menu waits for ever

// Asked as the list is built, when nothing of an earlier menu's is up.
static int shown(void) {
    up = leaving = 0;
    return coop_addon_squad() != COOP_SQUAD_NONE;
}
// In split screen a room that ends is made again by itself, but not one that was left: the two halves would stay apart.
static int enabled(void) { return coop_addon_squad() != COOP_SQUAD_NONE && !coop_couch_half(); }

// rt_call runs the game's code, which may change every caller-saved register: the hook's are put back.
static uint64_t call(Cpu *c, uint64_t fn, uint64_t a, uint64_t b) {
    uint64_t x[19], lr = c->x[30], nzcv = c->nzcv;
    __uint128_t v[32];
    memcpy(x, c->x, sizeof x);
    memcpy(v, c->v, sizeof v);
    uint64_t r = rt_call(c, fn, 2, a, b);
    memcpy(c->x, x, sizeof x);
    memcpy(c->v, v, sizeof v);
    c->x[30] = lr, c->nzcv = nzcv;
    return r;
}

static void set_text(Cpu *c, uint64_t at, UiTextId text) { call(c, F_TEXT_SET, at, (uint64_t)(uintptr_t)ui_text(text)); }

static void ask(Cpu *c) {
    const int squad = coop_addon_squad();
    const uint64_t manager = LD64(UI_MANAGER), b = (uint64_t)(uintptr_t)box;
    up = leaving = 0;
    if (squad == COOP_SQUAD_NONE || !manager) return;   // it ended since the list was drawn: nothing to ask
    static const UiTextId choices[] = {UI_NATIVE_DISCONNECT, UI_NATIVE_DISCONNECT_NO};   // ANSWER_YES is the first
    enum { N = sizeof choices / sizeof *choices };
    memset(box, 0, sizeof box);     // each text is empty: F_BOX_INIT only makes the question so
    call(c, F_BOX_INIT, b, 0);
    for (int k = 0; k < N; k++) {
        const uint64_t at = b + CHOICES + k * CHOICE_SIZE;
        set_text(c, at, choices[k]);
        ST8(at + CHOICE_BYTE, 0);
        ST32(at + CHOICE_WORD, (uint32_t)-1);
    }
    ST64(b + COUNT, N);
    ST8(b + B_CLOSES, 1);
    set_text(c, b + QUESTION, squad == COOP_SQUAD_ENDS      ? UI_NATIVE_DISCONNECT_ENDS
                              : squad == COOP_SQUAD_GOES_ON ? UI_NATIVE_DISCONNECT_GOES_ON
                                                            : UI_NATIVE_DISCONNECT_JOINED);
    call(c, F_BOX_OPEN, manager, b);
    for (int k = 0; k < N; k++) call(c, F_TEXT_FREE, b + CHOICES + k * CHOICE_SIZE, 0);
    call(c, F_TEXT_FREE, b + QUESTION, 0);
    up = squad;
    rt_log("coop: Disconnect asks (squad %d)", squad);
}

static int ended(Cpu *c) {
    if (leaving) return coop_addon_squad() == COOP_SQUAD_NONE || !--leaving;
    if (!up) return 1;
    const uint64_t manager = LD64(UI_MANAGER);
    const int32_t answer = manager ? (int32_t)call(c, F_BOX_ANSWER, manager, 0) : -1;
    if (!answer) return 0;
    if (manager) call(c, F_BOX_CLOSE, manager, 0);
    const int asked = up, squad = coop_addon_squad();
    up = 0;
    rt_log("coop: Disconnect answered %d", answer);
    if (answer != ANSWER_YES || squad == COOP_SQUAD_NONE) return 1;
    if (squad != asked) return ask(c), !up;     // a yes to other words, such as before the squad became this game's
    coop_addon_ask_leave();
    leaving = LEAVE_ASKS;
    return 0;
}

void coop_disconnect_register(void) {
    static const ModMenuRow row = {
        .text = UI_NATIVE_DISCONNECT, .shown = shown, .enabled = enabled, .open = ask, .ended = ended};
    mod_menu_runtime_row(MOD_MENU_ROW_DISCONNECT, &row);
}
