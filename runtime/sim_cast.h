// Simulated online's Living Mira cast as data (sim_cast.c): the built-in standouts and echoes, embedded from
// tools/data/sim-online/cast.txt, and the content packs a player turned on, merged over them at start.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { ST_REGULAR, ST_ROLEPLAYER, ST_THEME, ST_DUO, ST_RIVAL, ST_ROOKIE, ST_HOURS, ST_RETURNER, ST_SIZE, ST_GEAR,
       ST_FRIENDLY, ST_ECHO, ST_COUNT };
enum { SC_REGULAR, SC_OFTEN, SC_SOMETIMES, SC_RARELY, SC_EVENING, SC_NIGHT, SC_MORNING, SC_RETURNER, SC_DUO, SC_ECHO,
       SC_COUNT };
enum { G_USUAL, G_STARTER, G_ENDGAME };
#define H_MIN (-1)
#define H_MAX (-2)

#define SIM_CAST_MAX 512        // the pool: no more standouts than BLADEs
#define SIM_CAST_PER_DIV 64     // pool slots per division (sim_roster.c PER_DIV)
#define SIM_CAST_BUILTIN_SLOTS 16   // a division's first slots, kept for the built-in cast; packs place theirs above

// One standout: who they are, when they are online and how they look. Strings belong to sim_cast.c.
typedef struct {
    const char *name;
    uint8_t div, type, lv, cls, sched;
    int16_t partner;   // a duo partner's index in the table, -1 none
    uint8_t sex, hair, beard, scar, freckle;
    int16_t height;
    uint8_t gear, face, style, preset;
    const char *piece[5];
    uint8_t art_lv, skill_lv, skill[5], soul;
    const char *key;   // stable: saves and lines name a standout by it ("oskar-vant", a pack's "<pack>/<key>")
    int16_t place;     // its slot within the division (0..SIM_CAST_PER_DIV-1), the same on every start
    uint8_t numbers_exact;   // "numbers: exact": says numbers exactly in chat (sim_vars.c); else rounds them
    uint8_t typing_lower;    // "typing: lowercase": filled chat values come out lowercase too (sim_vars.c)
} Standout;

const Standout *sim_cast_table(void);   // loaded at the first call (built-in, then the packs)
int sim_cast_count(void);
int sim_cast_find(const char *key);     // the index of a full key, or -1

// The packs that loaded (for the chat engine's [lines] and [exchange] sections): their id and each file's text.
int sim_cast_packs(void);
const char *sim_cast_pack_id(int i);
int sim_cast_pack_files(int i);
const char *sim_cast_pack_file(int i, int f);
// A key as written in pack (NULL: the built-in data) to the full key: a plain key that the cast has is that one,
// else "<pack>/<key>"; a key with a '/' is already full.
void sim_cast_full_key(const char *pack, const char *key, char *out, size_t cap);
// Each pack sim-online-packs.txt lists, in its order, once the cast has loaded (-1 before: the menu doesn't load it):
// on with its counts, or skipped and why (the reason in English, as the log says it). The chat's own count of the
// pack's lines comes from sim_chat_pack_lines once the chat has read them (the first time you are in a squad).
typedef struct {
    char id[65];
    int on, added, changed, removed, problems;
    char why[160];
} SimPackResult;
int sim_cast_pack_results(void);
const SimPackResult *sim_cast_pack_result(int i);
// The chat's count for a pack (sim_chat.c): lines and threads it read, or 0 before the chat has read the packs.
int sim_chat_pack_lines(const char *id, int *lines, int *threads);
