// The script of a mod with a page (tests/mod_wasm/check.c, PAGES): it gives what the page left in the store, once.
// OTHER makes a second file of it, as two mods can't run the same one.
#include "mod_api.h"
#ifdef OTHER
void MOD_EXPORT(on_party_wiped)(void) {}
#endif
void MOD_EXPORT(on_page_closed)(void) {
    const uint32_t id = store_get("pick", 0);
    if (id && action_give(21, id, 1)) store_set("pick", 0);
    if (id == 999) for (;;) {}   // never ends: it is stopped as in a game event, and back at the next save load
}
