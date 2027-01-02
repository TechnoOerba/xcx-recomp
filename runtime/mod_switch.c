// A feature's switch and choices from its mod's folder (mod_switch.h). The choices are those of the
// settings page in its mod.json (mod_data_pages.c).
#include "mod_switch.h"
#include "cfg.h"
#include "mod_boot.h"
#include "mod_carry.h"   // mod_carry_one_of
#include "mod_data_pages.h"
#include "mod_state.h"
#include <stdio.h>
#include <string.h>

int mod_switch_on(ModSwitch *s) {
    // Read before asking: a change in between makes the next call ask again. + 1: 0 is a switch never asked. The state and the
    // answer are one word, so two threads asking at once can't leave an old answer under a new state.
    const uint64_t now = (uint64_t)mod_state_features_version() + 1;
    const uint64_t had = __atomic_load_n(&s->answer, __ATOMIC_ACQUIRE);
    if (had >> 1 == now) return (int)(had & 1);
    const char *v = s->env && cfg_from_env(s->env) ? cfg_get(s->env) : NULL;
    const int on = v ? mod_carry_one_of(s->on_words, v) : !mod_boot_without_mods() && mod_state_feature(s->feature, NULL, 0);
    __atomic_store_n(&s->answer, now << 1 | (uint64_t)(on != 0), __ATOMIC_RELEASE);
    return on != 0;
}

int mod_switch_choice(const ModSwitch *s, const char *field, const char *env, const char *options, const char *def,
                      char *out, size_t cap) {
    char option[128] = "";
    const char *v = env && cfg_from_env(env) ? cfg_get(env) : NULL;
    if (!v || (options && !mod_carry_one_of(options, v))) {
        int type = 0, value = 0;
        char folder[65];
        v = NULL;
        // the page of the mod that has the feature on, which may be somebody else's; with none on, our own folder's
        if (!mod_state_feature_folder(s->feature, folder, sizeof folder)) snprintf(folder, sizeof folder, "%s", s->feature);
        if (mod_data_page_value(folder, field, &type, &value, option, sizeof option)) {
            if (type != MOD_ENUM) snprintf(option, sizeof option, "%d", value);
            v = option;
        }
    }
    const int ok = v && (!options || mod_carry_one_of(options, v));
    snprintf(out, cap, "%s", ok ? v : def);
    return ok;
}

// Either number only grows, so the sum changes with each: another mod may have the feature now, with a page of its own.
uint32_t mod_switch_choices_version(void) { return mod_data_pages_version() + mod_state_features_version(); }
