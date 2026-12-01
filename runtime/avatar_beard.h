// Facial-hair styles for the verified 2.0.0 executable (docs/character-creator-beards.md; the game side is recomp/avatar_beard.py).
#pragma once
#include <stdint.h>
#include "cpu.h"

// Entry of the setter of one named head component's float (main+0x962e24): decides which facial-hair components draw.
void avatar_beard_component(Cpu *c);
// Entry of the model controller's facial-hair loop (main+0x32c8a4): notes the controller whose components are set next.
void avatar_beard_ctl(Cpu *c);
// Entry of the creator UI's per-frame update (main+0x768d50, UI object in x0): grid cursor, preview, state reset.
void avatar_beard_tick(Cpu *c);

// The Mustache (kind 7) and Beard (kind 8) grids' item loop (main+0x76dd90, UI object ui): the number of items the grid gets
// (real is the game's own, 2), and the id of an item past the id vector (the vector's begin and end are at vec and vec + 8).
uint32_t avatar_beard_count(uint64_t ui, int kind, uint32_t real);
uint32_t avatar_beard_item(uint64_t ui, int kind, uint32_t index, uint32_t cur, uint64_t vec);

// The player picked item index of the Mustache (upper = 1) or Beard grid (main+0x778b90).
void avatar_beard_pick(uint64_t ui, int upper, uint32_t index);
// The creator's words were just loaded from a record (main+0x769ee0): the picked items are put back.
void avatar_beard_loaded(uint64_t ui, uint64_t record);

// The overlay (runtime/ui/menu.cpp): the numbers on the Mustache and Beard grid's items. Returns the number of items shown
// (0: nothing to draw); the grid's cursor, its first visible row and the number of the item the check mark is on.
int avatar_beard_labels(int *kind, int *cursor, int *checked, int *first_row);
const char *avatar_beard_shot_tag(void);   // test: name of a wanted overlay shot, once

// What the creator's avatar wears, for a later per-style Modify window (the hair side keys its fits by row * 2 + wearer; here the key is style * faces + face).
// upper = 1 is the Mustache, 0 the Beard; a style is 0 (none) or its number in the lists of tools/beard_mod.py.
#define AVATAR_BEARD_FACES 7          // the male faces 0 to 6
#define AVATAR_BEARD_KIND_MUSTACHE 8  // the creator's category kinds (the word at +0xa of a category item): 6 Style, 8 Mustache, 9 Beard
#define AVATAR_BEARD_KIND_BEARD 9
int avatar_beard_face(void);                // the face (0 to 6) of the avatar the creator edits, -1 while the creator does not show a male avatar
uint32_t avatar_beard_worn(int upper);      // the picked style (what a confirm keeps)
uint32_t avatar_beard_shown(int upper);     // the style on show (the cursor's, else the picked one)
uint32_t avatar_beard_key(int upper);       // style * AVATAR_BEARD_FACES + face of the picked style, 0 when none or no avatar
int avatar_beard_last_kind(void);           // the category kind (8 or 9) of the last pick in this creator visit, 0 before any

// The fit: Modify for facial hair (runtime/avatar_hair.c draws the window; the vertices are moved in runtime/avatar_beard.c).
int avatar_beard_fit_target(void);                    // what Modify edits now: 8 Mustache, 9 Beard (the last style picked, still worn), 0 the hair
void avatar_beard_fit_to_hair(void);                  // the player confirmed a hairstyle: Modify edits the hair again
double *avatar_beard_fit_values(void);                // the target's [change of the scale factor, left/right, up/down, back/forward (metres), tilt (degrees)]; NULL when none
void avatar_beard_fit_title(char *out, size_t cap);   // "Beard 3"
void avatar_beard_fit_changed(void);                  // a value changed: the vertices move now, the values are written to <profile>/facial-hair-fit.txt a moment later
int avatar_beard_fit_ready(void);                     // the head's vertex stream was found in memory (the style moves with the values)
