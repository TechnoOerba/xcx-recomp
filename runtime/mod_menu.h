// Copied menu registrations and requests. No guest/controller pointer enters the registry.
#pragma once
#include <stdint.h>
#include "ui_text.h"
struct Cpu;
typedef struct {char owner[65],entry[65],page[65],label[33];uint64_t epoch;} ModMenuEntry;
void mod_menu_reset(void);
void mod_menu_support(int available);
int rt_mod_menu_capable(void);   // mod_menu_adapter.c: this build has the menu's hooks and runs the game they are for
const char *mod_menu_register(const ModMenuEntry *entry);
int mod_menu_snapshot(ModMenuEntry *entry);
int mod_menu_request(void);
int mod_menu_take(ModMenuEntry *entry);
uint64_t mod_menu_epoch(void);
void mod_menu_invalidate(void);
// The runtime's own rows in the main menu's Online list, after the mod's row: co-op's Return to Squad Leader
// (coop_game.c), then its Disconnect, the list's last (coop_disconnect.c). The adapter (mod_menu_adapter.c) asks a row's
// callbacks on the menu's thread: shown (0 leaves the row out of the list), enabled (0 greys it, as the game greys a row it
// refuses) and choose (the row was pressed while enabled; the list stays open). A row with `ended` opens something of the
// game's instead: its press is `open`, and the menu waits, as for its own rows' screens, until `ended` answers 1; then the
// list asks `enabled` again. The text is `label`, or when that is NULL the catalog's `text` in the game's language.
typedef struct {
 const char *label;UiTextId text;
 int (*shown)(void);int (*enabled)(void);void (*choose)(void);
 void (*open)(struct Cpu *);int (*ended)(struct Cpu *);
} ModMenuRow;
enum {MOD_MENU_ROW_RETURN,MOD_MENU_ROW_DISCONNECT,MOD_MENU_RUNTIME_ROWS};   // in the list's order
void mod_menu_runtime_row(int at,const ModMenuRow *row);   // the row, or NULL for none; kept, so a static row
const ModMenuRow *mod_menu_runtime_row_get(int at);
