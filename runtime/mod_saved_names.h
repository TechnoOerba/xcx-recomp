// Old names of what a save keeps for a mod: the parts of "was" in mod.json beside "settings" (those are mod_was.h's).
//
//     "was": { "flags":   { "camp-built": ["camp"] },              the flag "camp-built" was "camp"
//              "rewards": { "reef/cache": ["reef/5"] },
//              "values":  { "kills": ["defeats", "count"] },       a value of the rules: "defeats", and "count" before that
//              "store":   { "best": [{ "values": "record" }] },    a key of a WebAssembly mod's store, once the rules' value "record"
//              "feats":   { "hunts": ["hunted"] } }
//
// Nothing is moved in a save: the mod state looks a value up by these names (runtime/mod_state.c, kept_as). A mistake costs its
// own entry. This file knows no files and no log.
#pragma once
#include "mod_was.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MOD_OLD_FLAG, MOD_OLD_VALUE, MOD_OLD_FEAT };   // where the mod state keeps it; a reward is kept among the flags
enum { MOD_OLD_NAMES = 512 };                         // old names one mod.json may give in all
// One old name. now, old: as the state file has them ("logic/kills", "store/best"; a feat's is its id alone). The old names of
// one value follow each other, the newest first.
typedef struct { uint8_t where; char now[96], old[96]; } ModOldName;

// The old names in a mod.json, malloc'd into *out, and how many (0 and NULL: none; -1 and NULL: it can't be read
// to its end, or no memory). note (or NULL) hears each entry that is
// skipped, as mod_was_parse's does.
int mod_saved_names(const char *json, size_t n, ModOldName **out, ModWasNote note, void *ctx);

#ifdef __cplusplus
}
#endif
