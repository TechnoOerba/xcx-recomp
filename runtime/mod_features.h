#pragma once
// The features of the game's code that a mod switches on by naming them in its mod.json ("features", docs/mod-state.md), and whether each
// follows its mod's switch while the game runs. Code that asks for a feature (mod_switch.h, mod_state_feature) has its line here:
// tests/mod_features_test.py looks for each. A new feature says 1 only when its code asks again after the enabled mods changed.
#include <stddef.h>
#include <string.h>

typedef struct { const char *name; int live; } ModFeature;
static const ModFeature MOD_FEATURES[] = {
    {"battle-spoils", 1},
    {"creator-facial-hair", 1},
    {"creator-hairstyles", 1},   // from the next time the character creator opens
    {"enemy-index-stages", 1},
    {"feats", 1},
    {"positioning", 1},
    {"stack-size", 1},
    {"target-lines", 1},
};

// 1: it switches while the game runs, 0: it needs a start, -1: this game has no such feature.
static inline int mod_feature_live(const char *name, size_t n) {
    for (size_t i = 0; i < sizeof MOD_FEATURES / sizeof *MOD_FEATURES; i++)
        if (strlen(MOD_FEATURES[i].name) == n && !memcmp(MOD_FEATURES[i].name, name, n)) return MOD_FEATURES[i].live;
    return -1;
}
