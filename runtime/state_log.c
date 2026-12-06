// Game state in the log (state_log.h): enough of where a player is, and what changed since, that a bug report's log
// can rebuild the player's state at that point (tools/state_log.py reads the lines back). Numbers and ids only, no
// names and no game text. On by default; `state_log = 0` in xcx.ini ([diagnostics]) or XCX_STATE_LOG=0 turns it off.
//
// A thread compares the game's flag store every POLL_MS (the store runtime/dev_state.c describes: [[[main+0x1F94DF8]
// + 8]], 1/2/4/8/16/32-bit arrays; its addresses are in flag_store.h). A full snapshot is the base and the changes
// after it carry the state forward:
//   state: <readable summary>          with each full snapshot, at every save commit, and every SUMMARY_MS when a value
//                                      that is not muted changed
//   state-store: v1 <n> <crc> <k>/<parts> <base62>
//                                      the full snapshot, right after its summary: the store and a few game data
//                                      fields, raw deflate (n bytes, CRC-32 crc), in base62 split into parts of PART
//                                      characters (log lines are cut at ~2000). Written once a save has loaded (the
//                                      store quiet and the game clock running, or LOAD_MAX_LOOKS after the load
//                                      began: the clock stands at Day length 0), when a bug report is made (also
//                                      during a load), after a look with more than CHANGE_MAX changes, when
//                                      RING_FULL changes were logged since the last one, at every FULL_SAVES-th save
//                                      commit, and every FULL_MS when a value that is not muted changed
//   state-change: t=<s> <bits>:<index> <old>><new> [...] [t=<s> ...]
//                                      the store values play changed, after the time of the look that saw them,
//                                      gathered into one line for up to FLUSH_MS and written before any state line;
//                                      up to CHANGE_MAX a look (past it, a line says how many were left out and a
//                                      full snapshot follows). A value that changes more than NOISY_MAX times a
//                                      minute is muted (timers), the mute logged once. Its current value is written
//                                      as a change before each summary, and when it has been still for a minute (the
//                                      mute ends then); a full snapshot carries it in the store.
// At a crash, crash_end (main.c) calls state_log_crash: the last summary, the last full snapshot's state-store lines
// and every change logged since that snapshot (the ring holds them: a full snapshot is written before it would
// overflow), among them those still waiting for their line, so the crash report alone rebuilds the state. A
// "state-loading:" line says a load had begun (the state shown is from before it), and "state-gap:" how many changes
// were lost (only when full snapshots keep failing).
//
// The store watch is dev_state.c's (the same pointers, layout and load test), kept apart on purpose: dev_state runs
// only with XCX_DEV_STATE, polls every 20 ms so it writes before the field reads the store, and writes; this one
// reads only, at a rate a player's machine doesn't notice.
//
// Threads: the state thread alone writes every buffer here. Other threads only set want_snapshot and want_why (a
// save commit, a bug report) and read `written` and have_store (state_log_sync). The crash reader takes no lock (the
// crashed thread may be any thread): it reads the published snapshot (its lines and ring position, one pointer), the
// ring up to ring_n and the summary as they are; a summary being rewritten may come out mixed, and a reader checks
// each store's CRC.
//
// state-store payload (before deflate; little endian):
//   "XSL1", u32 store size, the store bytes,
//   then records until the end: u32 game data offset, u32 length, the bytes (per character: level and EXP, class
//   and rank, affinity, roster state; Cross's class table; funds, Miranium, tickets, the party list; division; the
//   stored position; the accepted mission list's count and the list),
//   then one record at offset 0xFFFFFFF0 (not game data): live leader position (3 f32), time of day (f32 minutes),
//   map id (8 chars).
// The offsets are the 2.0.0 game's (build EC4ED46BBC4A9EBB), as dev_state.c's.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "flag_store.h"
#include "host.h"
#include "mod_zip.h"
#include "platform/platform.h"
#include "state_log.h"

extern const char rt_game_name[];

#define LEADER_POS 0x1f97ea0u    // main + this: a copy of the party leader's position, rewritten every frame
#define STATE_BLOCK 0x1f97d90u   // main + this: the game state block; +0x148 the map id ("ma0201")
#define CLOCK 0x1FEFC38u         // main + this: the clock object; +0x30 the time of day, hour * 1800 + minute * 30
#define FUNDS 0x1B5CCu           // game data + this: u32 funds, u32 Miranium, u32 tickets
#define PARTY 0x1B5DCu           // game data + this: four 8-byte party slots (2 | pc_id << 8; Cross's is slot 0)
#define DIVISION 0x79ACCu        // game data + this: u8 division
#define POLL_MS 250
#define QUIET_LOOKS 4            // a save has loaded once this many looks in a row changed less than LOAD_WORDS (1 s)
                                 // and the clock has moved twice since the load began. dev_state.c waits 2 of its
                                 // 20 ms looks; 250 ms looks gather more play changes, so a busy moment that passes
                                 // LOAD_WORDS is taken for a load too
#define LOAD_MAX_LOOKS 60        // 15 s after the load began, the snapshot is written whatever the store and the clock
                                 // do (the clock stands at Day length 0, or while a menu is open)
#define SUMMARY_MS (5 * 60 * 1000)
#define FULL_MS (30 * 60 * 1000)
#define FULL_SAVES 5
#define FLUSH_MS 10000
#define CHANGE_MAX 48
#define NOISY_MAX 6              // changes a minute before a value is muted
#define NOISY_BITS 8
#define NOISY_SLOTS (1 << NOISY_BITS)
#define NOISY_PROBES 4           // slots a value may take, from its hash on
#define STILL_MS 60000           // a muted value this still: its value is written and the mute ends
#define RING 1024                // changes kept for the crash block
#define RING_FULL 400            // logged since the last full snapshot: write one at the end of the look. One look
                                 // adds at most 2 * CHANGE_MAX (its changes and the muted values its evictions write)
                                 // plus 2 * NOISY_SLOTS (still values, a summary's muted values): under RING - RING_FULL
#define RETRY_MS (10 * 60 * 1000)   // a full snapshot whose store line failed: tried again after 1 s, then after
                                    // twice the wait each time, up to this
#define PART 1800                // base62 characters a state-store line carries (a multiple of 6: whole words)
#define CHANGE_LINE 1800         // characters a state-change line gathers before it is written

// Game data fields (offset, length) the store line carries.
#define CHARS 23
#define CHAR_BASE 0xF8u          // character k's entry: CHAR_BASE + k * CHAR_SIZE (k 0 = Cross, then pc id 1..22)
#define CHAR_SIZE 0x7F8u
// u16 level, u32 EXP at +0x7A; u16 class, u16 rank at +0x2F0 (+0x2F4); affinity at +0x7B0; roster state at +0x7F4
static const struct { uint32_t off, len; } char_fields[] = {{0x7A, 8}, {0x2F0, 8}, {0x7B0, 4}, {0x7F4, 4}};
static const struct { uint32_t off, len; } fields[] = {
    {0x1B38C, 16 * 0x24},   // Cross's class table
    {FUNDS, 0x30},          // funds, Miranium, tickets; the party slots at +0x10
    {DIVISION, 4},
    {0x95560, 16},          // the stored (save-time) position
};

typedef struct { uint32_t bits, off, count; } Region;
static const Region regions[] = FLAG_REGIONS;

#define RAW_CAP (STORE_SIZE + 0x8000)               // the store and the records (~41 KB at most)
#define STORE_LINES_CAP ((RAW_CAP + 3) / 4 * 6 + (RAW_CAP * 6 / 4 / PART + 2) * 96)   // base62 of a full packed
                                                    // buffer (fixed Huffman codes expand at most ~1.13x: RAW_CAP is
                                                    // ample) plus each part's head and tail

#define WANT_SAVE 1                // a save commit: a summary, a full snapshot every FULL_SAVES-th
#define WANT_FULL 2                // a bug report: a full snapshot

static uint64_t main_base, t0;
static volatile int32_t want_snapshot;   // WANT_ bits, set by other threads; the thread clears them
static const char *volatile want_why = "";   // a static string; two notes at once may log the other's reason
static volatile int32_t written;         // full snapshots written so far, for state_log_sync
static volatile int32_t have_store;      // the thread sees a store (a save is loaded), for state_log_sync
static char last_summary[512];
// The last full snapshot's state-store lines and the ring position at it, for the crash block: built in the buffer
// not shown, then published by one pointer, so the block never pairs one snapshot's lines with another's position
typedef struct { double t; uint32_t ring_at; char lines[STORE_LINES_CAP]; } Shown;
static Shown shown_buf[2];
static Shown *volatile shown;
typedef struct { double t; uint32_t bits, index, a, b; } Ring;
static Ring ring[RING];
static volatile uint32_t ring_n;           // changes logged (the ring holds the last RING)
static uint32_t ring_snap;                 // ring_n at the last full snapshot (the state thread's own copy)
static volatile double loading_since = -1;   // a load the state thread waits on (for the crash block), else -1

static const Region *region_at(uint32_t off) {
    const Region *r = &regions[0];
    for (size_t i = 0; i < sizeof regions / sizeof regions[0]; i++)
        if (off >= regions[i].off) r = &regions[i];
    return r;
}

static int read_ptr(uint64_t at, uint64_t *out) {
    return plat_mem_read(at, out, 8) && *out && *out < RT_ADDRESS_LIMIT;
}

static uint64_t store_address(void) {   // the store read itself fails cleanly when it is not mapped
    uint64_t p;
    if (!read_ptr(main_base + STORE_PTR, &p) || !read_ptr(p + 8, &p) || !read_ptr(p, &p)) return 0;
    return p;
}

static uint64_t game_data(void) {
    uint64_t p;
    return read_ptr(main_base + GAME_DATA, &p) ? p : 0;
}

static double secs(void) { return (plat_now_ms() - t0) / 1000.0; }

static float clock_now(void) {
    float tod = 0;
    plat_mem_read(main_base + CLOCK + 0x30, &tod, 4);
    return tod;
}

// ---- the summary line

static uint32_t field(const uint32_t *store, uint32_t bits, uint32_t index) {
    uint32_t off = 0;
    for (size_t i = 0; i < sizeof regions / sizeof regions[0]; i++)
        if (regions[i].bits == bits) off = regions[i].off;
    uint32_t per = 32 / bits, word = off / 4 + index / per;
    if (word >= STORE_SIZE / 4) return 0;
    return bits == 32 ? store[word] : (store[word] >> ((index % per) * bits)) & ((1u << bits) - 1);
}

static void summary(const uint32_t *store, char *out, size_t cap) {
    uint64_t gd = game_data();
    uint16_t level = 0, cls = 0, rank = 0;
    uint32_t funds = 0, party[4] = {0}, accepted = 0;
    uint8_t division = 0;
    float pos[3] = {0}, tod = clock_now();
    char map[9] = {0};
    if (gd) {
        plat_mem_read(gd + CHAR_BASE + 0x7A, &level, 2);
        plat_mem_read(gd + CHAR_BASE + 0x2F0, &cls, 2);
        plat_mem_read(gd + CHAR_BASE + 0x2F4, &rank, 2);
        plat_mem_read(gd + FUNDS, &funds, 4);
        for (int i = 0; i < 4; i++) plat_mem_read(gd + PARTY + 8u * i, &party[i], 4);
        plat_mem_read(gd + DIVISION, &division, 1);
        plat_mem_read(gd + ACCEPTED_COUNT, &accepted, 4);
    }
    plat_mem_read(main_base + LEADER_POS, pos, 12);
    for (int i = 0; i < 3; i++)   // a garbage value (NaN, 1e38) would print as up to 39 digits: keep the line short
        if (!(pos[i] >= -1e7f && pos[i] <= 1e7f)) pos[i] = 0;
    plat_mem_read(main_base + STATE_BLOCK + 0x148, map, 8);
    for (int i = 0; i < 8; i++) if (map[i] < 0x20 || map[i] > 0x7E) map[i] = 0;
    int minutes = (int)(tod / 30.0f);
    char members[64] = "";
    for (int i = 1; i < 4; i++)
        if ((party[i] & 0xFF) == 2) {
            size_t used = strlen(members);
            snprintf(members + used, sizeof members - used, "%s%u", used ? "," : "", party[i] >> 8);
        }
    // story: 16-bit value 1 (the story's progress, dev_state.c); flight: 1-bit value 35344, Skells can fly (a field
    // script sets it after the story gives the Skells flight)
    snprintf(out, cap, "story %u, map %s, pos %.0f %.0f %.0f, time %02d:%02d, Cross Lv %u class %u rank %u, party %s, "
             "funds %u, division %u, accepted %u, flight %u",
             field(store, 16, 1), map[0] ? map : "?", pos[0], pos[1], pos[2], (minutes / 60) % 24, minutes % 60, level,
             cls, rank, members[0] ? members : "solo", funds, division, accepted, field(store, 1, 35344));
}

// ---- the store line

typedef struct { uint8_t *b; size_t n, cap; int full; } Buf;

static void put(Buf *b, const void *p, size_t n) {
    if (b->n + n > b->cap) {
        b->full = 1;
        return;
    }
    memcpy(b->b + b->n, p, n);
    b->n += n;
}

static void put_record(Buf *b, uint64_t gd, uint32_t off, uint32_t len) {   // a field the read fails on: no record
    if (b->n + 8 + len > b->cap) {
        b->full = 1;
        return;
    }
    if (!plat_mem_read(gd + off, b->b + b->n + 8, len)) return;
    memcpy(b->b + b->n, &off, 4);
    memcpy(b->b + b->n + 4, &len, 4);
    b->n += 8 + len;
}

// The store lines of a full snapshot, written to the log and built in the buffer the crash block doesn't show: that
// buffer, or NULL when they could not be written.
static Shown *store_line(const uint32_t *store, const char *why, double t) {
    static uint8_t raw[RAW_CAP], packed[RAW_CAP];
    Buf b = {raw, 0, sizeof raw, 0};
    uint32_t size = STORE_SIZE;
    put(&b, "XSL1", 4);
    put(&b, &size, 4);
    put(&b, store, STORE_SIZE);
    uint64_t gd = game_data();
    if (gd) {
        for (uint32_t k = 0; k < CHARS; k++)
            for (size_t i = 0; i < sizeof char_fields / sizeof char_fields[0]; i++)
                put_record(&b, gd, CHAR_BASE + k * CHAR_SIZE + char_fields[i].off, char_fields[i].len);
        for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) put_record(&b, gd, fields[i].off, fields[i].len);
        uint32_t count = 0, rec[3] = {ACCEPTED_COUNT, 4, 0};   // the count read once, for its record and the list's
        if (plat_mem_read(gd + ACCEPTED_COUNT, &count, 4)) {
            if (count > ACCEPTED_MAX) count = ACCEPTED_MAX;
            rec[2] = count;
            put(&b, rec, sizeof rec);
            if (count) put_record(&b, gd, ACCEPTED, count * 2);
        }
    }
    struct { uint32_t off, len; float pos[3], tod; char map[8]; } live = {0xFFFFFFF0u, 24, {0}, 0, {0}};
    plat_mem_read(main_base + LEADER_POS, live.pos, 12);
    plat_mem_read(main_base + STATE_BLOCK + 0x148, live.map, 8);
    live.tod = clock_now() / 30.0f;
    put(&b, &live, sizeof live);
    if (b.full) rt_log("state-store: the payload passed %u bytes; records left out", (unsigned)sizeof raw);
    size_t n = mod_deflate(raw, b.n, packed, sizeof packed);
    if (!n) {   // mod_deflate's buffers could not be had, or its output passed RAW_CAP (it can't: see RAW_CAP)
        rt_log("state-store: not written (deflate failed, %zu bytes) (%s, t=%.1f)", b.n, why, t);
        return NULL;
    }
    // base62: each 4 bytes (a little-endian u32, the last one padded with zeros) as 6 digits, most significant first.
    // Letters and digits only: the bug report's masker (pii_mask.c) rewrites paths ("/...") and whole words that are
    // the player's names, and a line of base62 is one word with no separator; the CRC lets a reader skip a damaged
    // snapshot. Hex would be a third longer, base64 has '/' and '+'.
    static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    uint32_t crc = mod_crc32(packed, n);
    size_t chars = (n + 3) / 4 * 6, parts = (chars + PART - 1) / PART, at = 0;
    Shown *back = shown == &shown_buf[0] ? &shown_buf[1] : &shown_buf[0];
    char *out = back->lines;
    char *line[RAW_CAP * 6 / 4 / PART + 2];
    for (size_t k = 0; k < parts; k++) {
        line[k] = out + at;
        at += (size_t)snprintf(out + at, STORE_LINES_CAP - at, "state-store: v1 %zu %08x %zu/%zu ", n, crc, k + 1, parts);
        for (size_t i = k * PART / 6 * 4; i < n && i < (k + 1) * PART / 6 * 4; i += 4) {   // the part's whole words
            uint32_t v = 0;
            for (size_t j = 0; j < 4 && i + j < n; j++) v |= (uint32_t)packed[i + j] << (8 * j);
            for (int d = 5; d >= 0; d--) out[at + (size_t)d] = digits[v % 62], v /= 62;
            at += 6;
        }
        at += (size_t)snprintf(out + at, STORE_LINES_CAP - at, " (%s, t=%.1f)\n", why, t);   // STORE_LINES_CAP holds it
    }
    for (size_t k = 0; k < parts; k++) {   // the log takes lines of about 2000 characters (rt_log)
        const char *end = strchr(line[k], '\n');
        rt_log("%.*s", (int)(end - line[k]), line[k]);
    }
    return back;
}

// ---- changes in play

// The changes waiting for their line: " t=<s>" whenever the look's time differs from the one before it, then
// " <bits>:<index> <old>><new>" each. Written before any state line, when it is FLUSH_MS old, when it is full, and
// when the store goes (a load, the title screen).
static char batch[CHANGE_LINE + 64];
static size_t batch_len;
static uint64_t batch_since;
static double batch_t = -1;

static void flush_changes(void) {
    if (!batch_len) return;
    rt_log("state-change:%s", batch);
    batch_len = 0, batch_t = -1;
}

static void add_change(double t, uint32_t bits, uint32_t index, uint32_t a, uint32_t b) {
    char one[48];
    int k = snprintf(one, sizeof one, " %u:%u %u>%u", bits, index, a, b);
    ring[ring_n % RING] = (Ring){t, bits, index, a, b};
    __atomic_store_n(&ring_n, ring_n + 1, __ATOMIC_RELEASE);   // the entry first, for the crash block
    if (batch_len + (size_t)k + 16 > CHANGE_LINE) flush_changes();
    if (!batch_len) batch_since = plat_now_ms();
    if (t != batch_t) batch_len += (size_t)snprintf(batch + batch_len, sizeof batch - batch_len, " t=%.1f", t), batch_t = t;
    batch_len += (size_t)snprintf(batch + batch_len, sizeof batch - batch_len, "%s", one);
}

typedef struct { uint32_t key, count; uint64_t since, last; int muted; uint32_t logged; } Noise;
static Noise noise[NOISY_SLOTS];   // key 0: free (a real key has bits >= 1 in its top byte); logged: the value the
                                   // log last gave this key (what a reader has)

// A muted value's current value into the changes, when the log's is older.
static void settle(Noise *n, const uint32_t *store, double t) {
    uint32_t bits = n->key >> 24, index = n->key & 0xFFFFFF, v = field(store, bits, index);
    if (v != n->logged) add_change(t, bits, index, n->logged, v), n->logged = v;
}

// 1 when the value is muted. A value takes one of NOISY_PROBES slots from its hash on: a free one, else the one whose
// value changed longest ago among those not muted (or muted but still a minute). When they are all held by values
// muted and still changing, it is logged (not counted).
static int noisy(uint32_t key, uint32_t value, uint64_t now, const uint32_t *store, double t) {   // key: bits << 24 | index
    uint32_t h = (key * 2654435761u) >> (32 - NOISY_BITS);
    Noise *n = NULL, *spare = NULL;
    for (int p = 0; p < NOISY_PROBES && !n; p++) {
        Noise *s = &noise[(h + (uint32_t)p) % NOISY_SLOTS];
        if (s->key == key) n = s;
        else if (!s->key) { if (!spare || spare->key) spare = s; }
        else if ((!s->muted || now - s->last > STILL_MS) && (!spare || (spare->key && s->last < spare->last))) spare = s;
    }
    if (!n) {
        if (!spare) return 0;
        if (spare->key && spare->muted) settle(spare, store, t);   // still a minute: its last value, then the slot
        *spare = (Noise){key, 0, now, now, 0, value};
        n = spare;
    }
    if (n->muted && now - n->last > STILL_MS) n->muted = 0, n->count = 0, n->since = now;
    n->last = now;
    if (now - n->since > 60000) n->since = now, n->count = 0;
    if (n->muted) return 1;
    if (++n->count > NOISY_MAX) {
        n->muted = 1;
        rt_log("state-change: %u:%u changes often, no longer logged", key >> 24, key & 0xFFFFFF);
        return 1;
    }
    n->logged = value;
    return 0;
}

// Muted values still for STILL_MS: their value into the changes, and the mute ends (the real event: the timer
// stopped). Returns 1 when one was written.
static int settle_still(const uint32_t *store, uint64_t now, double t) {
    int wrote = 0;
    for (int i = 0; i < NOISY_SLOTS; i++)
        if (noise[i].key && noise[i].muted && now - noise[i].last > STILL_MS) {
            uint32_t before = ring_n;
            settle(&noise[i], store, t);
            wrote |= ring_n != before;
            noise[i] = (Noise){0};
        }
    return wrote;
}

// The values that changed in the words listed (indices into the store), into the changes. Returns CHANGES_LOGGED
// when one was written (a muted value is not: a timer alone leaves an idle game quiet) and CHANGES_CAP when more
// changed than CHANGE_MAX: a line says how many were left out, and the caller writes a full snapshot so the reader has
// them (the cap counts as logged even when every value it logged was muted, so the timers wait for that snapshot).
#define CHANGES_LOGGED 1
#define CHANGES_CAP 2
static int changes(const uint32_t *before, const uint32_t *after, const uint32_t *words, int count, double t,
                   uint64_t now) {
    int n = 0, left = 0;
    for (int w = 0; w < count; w++) {
        uint32_t k = words[w];
        const Region *r = region_at(k * 4);
        uint32_t per = 32 / r->bits, first = (k * 4 - r->off) * 8 / r->bits;
        for (uint32_t j = 0; j < per; j++) {
            uint32_t a = r->bits == 32 ? before[k] : (before[k] >> (j * r->bits)) & ((1u << r->bits) - 1);
            uint32_t b = r->bits == 32 ? after[k] : (after[k] >> (j * r->bits)) & ((1u << r->bits) - 1);
            if (a == b) continue;
            if (n >= CHANGE_MAX) {
                left++;
                continue;
            }
            if (noisy(r->bits << 24 | (first + j), b, now, after, t)) continue;
            add_change(t, r->bits, first + j, a, b);
            n++;
        }
    }
    if (left) {
        flush_changes();
        rt_log("state-change: t=%.1f %d more values changed in this look, not logged: a snapshot follows", t, left);
    }
    return (n ? CHANGES_LOGGED : 0) | (left ? CHANGES_CAP | CHANGES_LOGGED : 0);
}

// ---- state lines

// The summary line, and its copy for the crash block (read there without a lock: a line being rewritten may come
// out mixed, and the store lines carry the state).
static void state_line(const uint32_t *store, const char *why, double t) {
    char s[512];
    flush_changes();
    summary(store, s, sizeof s);
    rt_log("state: %s (%s, t=%.1f)", s, why, t);
    snprintf(last_summary, sizeof last_summary, "%s (%s, t=%.1f)", s, why, t);
}

static void summary_line(const uint32_t *store, const char *why, double t) {
    for (int i = 0; i < NOISY_SLOTS; i++)   // muted values as they are now, in the changes before the line
        if (noise[i].key && noise[i].muted) settle(&noise[i], store, t);
    state_line(store, why, t);
}

// A full snapshot: the summary and the store. 1 when the store lines are in the log; when they are not, the muted
// values go out as changes (the reader keeps the snapshot before and the changes after it) and the caller retries.
static int snapshot(const uint32_t *store, const char *why, double t) {
    state_line(store, why, t);
    Shown *lines = store_line(store, why, t);
    if (!lines) {
        for (int i = 0; i < NOISY_SLOTS; i++)
            if (noise[i].key && noise[i].muted) settle(&noise[i], store, t);
        flush_changes();
        return 0;
    }
    for (int i = 0; i < NOISY_SLOTS; i++)   // the store carries every muted value as it is now
        if (noise[i].key && noise[i].muted) noise[i].logged = field(store, noise[i].key >> 24, noise[i].key & 0xFFFFFF);
    ring_snap = lines->ring_at = ring_n, lines->t = t;
    __atomic_store_n(&shown, lines, __ATOMIC_RELEASE);   // the crash block shows these lines from here on, whole
    __atomic_add_fetch(&written, 1, __ATOMIC_RELEASE);
    return 1;
}

// ---- the thread

// One look at the store: what state_thread does every POLL_MS.
static void look(void) {
    static uint32_t buf[2][STORE_SIZE / 4], *prev = buf[0], *cur = buf[1];
    static uint32_t changed[LOAD_WORDS];
    static uint64_t last_addr, next_summary, next_full, looks, retry_at, retry_ms;
    static int have_prev, pending, pending_looks, quiet, clock_moves, saves, since_summary, since_full, retry;
    static float clock_last;
    static const char *retry_why = "";
    uint64_t store = store_address();
    if (!store || !plat_mem_read(store, cur, STORE_SIZE)) {   // the title screen, a load: nothing to write
        flush_changes();
        if (have_prev) loading_since = secs();   // the state is going; the next store starts its own wait
        have_prev = 0, last_addr = 0, pending = 0;
        __atomic_store_n(&have_store, 0, __ATOMIC_RELEASE);
        plat_xchg32(&want_snapshot, 0);   // a note made now would otherwise land on the next save's load
        return;
    }
    __atomic_store_n(&have_store, 1, __ATOMIC_RELEASE);
    int words = 0;   // the changed words, up to LOAD_WORDS (a load: the rest need no list); memcmp first, the fast path
    if (have_prev && store == last_addr && memcmp(prev, cur, STORE_SIZE))
        for (uint32_t k = 0; k < STORE_SIZE / 4 && words < LOAD_WORDS; k++)
            if (prev[k] != cur[k]) changed[words++] = k;
    uint64_t now = plat_now_ms();
    double t = secs();
    looks++;
    int loading = !have_prev || store != last_addr || words >= LOAD_WORDS;
    if (loading) {
        flush_changes();   // the changes before the load belong to the state that is going
        if (!have_prev || store != last_addr) saves = 0;   // a new store; a busy look in play keeps the count
        if (!pending) pending = 1, pending_looks = 0, clock_moves = 0, clock_last = clock_now(), loading_since = t;
        quiet = 0;
    }
    if (pending) {   // a save loads: its state once the store is quiet and the clock runs (the world is up)
        pending_looks++;
        float c = clock_now();
        if (c != clock_last) clock_moves++, clock_last = c;
        if (!loading) quiet++;   // changes smaller than a load (timers) don't hold the load up; the snapshot has them
        if ((quiet >= QUIET_LOOKS && clock_moves >= 2) || pending_looks >= LOAD_MAX_LOOKS) {
            // a save or a bug report during the load: answered by this snapshot
            if (plat_xchg32(&want_snapshot, 0) & WANT_SAVE) saves++;
            retry = !snapshot(cur, "load", t), retry_why = "load", retry_at = now + 1000, retry_ms = 1000;
            if (!retry) loading_since = -1;   // failed: the crash block still says the shown state is from before
            pending = 0, since_summary = since_full = 0;
            next_summary = now + SUMMARY_MS, next_full = now + FULL_MS;
        } else if (__atomic_load_n(&want_snapshot, __ATOMIC_ACQUIRE) & WANT_FULL) {   // a bug report: it doesn't wait
            if (plat_xchg32(&want_snapshot, 0) & WANT_SAVE) saves++;
            snapshot(cur, want_why, t);
        }
    } else {
        int got = words ? changes(prev, cur, changed, words, t, now) : 0, more = got & CHANGES_CAP;
        if (looks % 4 == 0 && settle_still(cur, now, t)) got |= CHANGES_LOGGED;
        if (got & CHANGES_LOGGED) since_summary = since_full = 1;   // the summary and full timers wait for a real change
        int want = plat_xchg32(&want_snapshot, 0);
        if (want & WANT_SAVE) saves++;
        int ring_full = ring_n - ring_snap >= RING_FULL;   // the crash block's ring would overflow
        int full = retry ? now >= retry_at || (want & WANT_FULL)   // after a failed one: at its time, or a report's
                         : (want & WANT_FULL) || more || ring_full || ((want & WANT_SAVE) && saves % FULL_SAVES == 0) ||
                               (now >= next_full && since_full);
        const char *why = (want & WANT_FULL) ? want_why : retry && full ? retry_why
                          : (more || ring_full) ? "changes" : want ? want_why : "timer";
        if (full) {
            if (snapshot(cur, why, t)) {
                retry = since_summary = since_full = 0;
                loading_since = -1;   // a load whose snapshot failed: this one is after it
                next_summary = now + SUMMARY_MS, next_full = now + FULL_MS;
            } else {   // tried again after 1 s, then after twice the wait each time, up to RETRY_MS
                if (!retry) retry_why = why, retry_ms = 1000;
                else retry_ms = retry_ms * 2 > RETRY_MS ? RETRY_MS : retry_ms * 2;
                retry_at = now + retry_ms, retry = 1;
            }
        } else if (want || (now >= next_summary && since_summary)) {
            summary_line(cur, why, t);
            since_summary = 0, next_summary = now + SUMMARY_MS;
        } else if (batch_len && now - batch_since >= FLUSH_MS) {
            flush_changes();
        }
    }
    if (!have_prev || store != last_addr || words) {   // cur becomes prev; the next look reads into the old prev
        uint32_t *swap = prev;
        prev = cur, cur = swap;
    }
    have_prev = 1, last_addr = store;
}

static void state_thread(void *arg) {
    (void)arg;
    for (;; plat_sleep_ms(POLL_MS)) look();
}

void state_log_start(void) {
    if (!cfg_bool("XCX_STATE_LOG")) return;
    if (strcmp(rt_game_name, "2.0.0")) {   // the addresses are 2.0.0's
        rt_log("state_log: off on game %s (2.0.0 only)", rt_game_name);
        return;
    }
    main_base = ldr_module(0)->base;
    t0 = plat_now_ms();
    // the default stack (reserved, touched pages only): on Linux glibc takes the program's thread-locals (about 117 KB)
    // out of each thread's stack; that leaves about 7 KB of 128 KB, very little for rt_log (a 2 KB buffer) and printf
    if (!plat_thread_spawn(state_thread, NULL, "state_log", 0)) {
        rt_log("state_log: no thread");
        main_base = 0;   // nothing will write: notes, syncs and the crash block do nothing
    }
}

static void note(const char *why, int32_t bits) {
    want_why = why;
    __atomic_fetch_or(&want_snapshot, bits, __ATOMIC_SEQ_CST);
}

void state_log_note(const char *why) {
    if (main_base) note(why, WANT_SAVE);
}

// A snapshot already being written when the request comes answers it too; the request's own follows on the next look.
int state_log_sync(const char *why, uint32_t max_ms) {
    if (!main_base || !__atomic_load_n(&have_store, __ATOMIC_ACQUIRE)) return 0;
    int32_t before = __atomic_load_n(&written, __ATOMIC_ACQUIRE);
    note(why, WANT_FULL);
    for (uint64_t end = plat_now_ms() + max_ms; plat_now_ms() < end; plat_sleep_ms(20))
        if (__atomic_load_n(&written, __ATOMIC_ACQUIRE) != before) return 1;
    return 0;
}

// Takes no lock: the crashed thread may be any thread, the state thread too. The store lines and their ring
// position are one published buffer (whole); the summary and the ring entry being written as it stopped may come out
// mixed (a reader checks each store's CRC).
void state_log_crash(void (*write)(const char *line)) {
    if (!main_base) return;
    char line[sizeof last_summary + 16];
    write("\nGame state (state_log): the last summary, the last full snapshot and the changes since it\n");
    snprintf(line, sizeof line, "state: %s\n", last_summary[0] ? last_summary : "(none yet)");
    write(line);
    Shown *s = __atomic_load_n(&shown, __ATOMIC_ACQUIRE);
    double loading = loading_since;
    if (loading >= 0 && (!s || s->t < loading)) {   // the snapshot shown is from before a load that has begun
        snprintf(line, sizeof line,
                 "state-loading: a load (or a burst of changes as large as one) began at t=%.1f; the state below is "
                 "from before it\n", loading);
        write(line);
    }
    if (!s) return;
    // The state thread fills the buffer shown is not pointing at, then publishes it, so this one stays whole while it
    // is written out unless two more snapshots are published during the write (the thread keeps running while another
    // thread crashes). The second would refill this buffer. The thread looks every POLL_MS and writes at most one
    // snapshot a look, so that needs a crash write of a few KB stalled for half a second or more; the lines may then
    // mix two snapshots, and tools/state_log.py, which checks each snapshot's length and CRC-32, rejects them rather
    // than misreading them.
    write(s->lines);   // the whole store as of the last full snapshot, so crash.txt is enough
    uint32_t end = __atomic_load_n(&ring_n, __ATOMIC_ACQUIRE), first = s->ring_at;
    if (end - first > RING) {   // more since the snapshot than the ring holds (only when snapshots keep failing)
        snprintf(line, sizeof line, "state-gap: %u changes since the snapshot were lost\n", end - first - RING);
        write(line);
        first = end - RING;
    }
    for (uint32_t i = first; i != end; i++) {
        const Ring *c = &ring[i % RING];
        snprintf(line, sizeof line, "state-change: t=%.1f %u:%u %u>%u\n", c->t, c->bits, c->index, c->a, c->b);
        write(line);
    }
}
