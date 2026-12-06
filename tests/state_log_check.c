// runtime/state_log.c on a fake game: its summary, state-store and state-change lines and its crash block, written
// to stdout for tests/state_log_test.py, which reads them back with tools/state_log.py and compares with the values
// this file put in. No game: guest memory is three buffers (the main module, the game data object, the flag store)
// behind plat_mem_read, the clock is a counter, and the thread is not started: the test runs its looks (look()) and
// moves the clock between them.
// Lines that start with "expect " are the values the reader must find.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/mod_zip.h"   // the real mod_deflate; the test's stands in for it in state_log.c
static int deflate_fails;           // the next deflates fail, as mod_deflate does when its buffers can't be had
static size_t test_deflate(const uint8_t *src, size_t n, uint8_t *dst, size_t cap) {
    return deflate_fails ? 0 : mod_deflate(src, n, dst, cap);
}
#define mod_deflate test_deflate
#include "../runtime/state_log.c"
#undef mod_deflate

// ---- the fake platform and host

#define MAIN 0x100000000ull
#define MAIN_SIZE 0x2000000ull
#define GD 0x200000000ull
#define GD_SIZE 0xB0000ull
#define STORE 0x300000000ull
static uint8_t *mem_main, *mem_gd, *mem_store;
static uint64_t now_ns = 1000000000ull;

static uint8_t *at(uint64_t a, uint64_t n) {
    if (a >= MAIN && a + n <= MAIN + MAIN_SIZE) return mem_main + (a - MAIN);
    if (a >= GD && a + n <= GD + GD_SIZE) return mem_gd + (a - GD);
    if (a >= STORE && a + n <= STORE + STORE_SIZE) return mem_store + (a - STORE);
    return NULL;
}
int plat_mem_read(uint64_t addr, void *out, size_t n) {
    uint8_t *p = at(addr, n);
    if (!p) return 0;
    memcpy(out, p, n);
    return 1;
}
uint64_t plat_now_ns(void) { return now_ns; }
void plat_sleep_ms(uint32_t ms) { now_ns += ms * 1000000ull; }
int plat_thread_spawn(PlatThreadFn fn, void *arg, const char *name, size_t stack) {
    (void)fn, (void)arg, (void)name, (void)stack;
    return 1;
}
int cfg_bool(const char *name) {
    (void)name;
    return 1;
}
const char rt_game_name[] = "2.0.0";
static RtLoaded main_module = {.name = "main", .base = MAIN, .size = MAIN_SIZE};
const RtLoaded *ldr_module(int i) { return i == 0 ? &main_module : NULL; }
void rt_log(const char *fmt, ...) {   // a line as the log writes it: "[host] <msg>"
    char line[2048];   // the log's own cut (host.c's rt_log formats into a buffer of this size)
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("[host] %s\n", line);
}
void plat_file_mkdir_p(const char *path) { (void)path; }   // mod_zip.c's unpacker, not used here
int plat_file_write(const char *path, const void *data, size_t n) {
    (void)path, (void)data, (void)n;
    return 0;
}
static void crash_write(const char *s) { fputs(s, stdout); }
static char kept[1 << 18];   // a crash block kept for later (the one taken while a load is pending)
static void crash_keep(const char *s) { strncat(kept, s, sizeof kept - strlen(kept) - 1); }
static char kept2[1 << 18];   // a crash block taken while a load snapshot fails
static void crash_keep2(const char *s) { strncat(kept2, s, sizeof kept2 - strlen(kept2) - 1); }

static int clock_runs;   // the game clock moves a tick a look (the world is up)

static void looks(int k) {   // what state_thread does: a look, then POLL_MS
    while (k-- > 0) {
        look();
        float tod;
        memcpy(&tod, mem_main + CLOCK + 0x30, 4);
        if (clock_runs) tod += 1, memcpy(mem_main + CLOCK + 0x30, &tod, 4);
        plat_sleep_ms(POLL_MS);
    }
}

static uint32_t colliding(uint32_t bits, uint32_t index) {   // another value of this width on the same mute slot
    uint32_t h = ((bits << 24 | index) * 2654435761u) >> (32 - NOISY_BITS);
    for (uint32_t i = index + 1;; i++)
        if ((((bits << 24 | i) * 2654435761u) >> (32 - NOISY_BITS)) == h) return i;
}

// ---- the fake game

static void put32(uint8_t *m, uint64_t off, uint32_t v) { memcpy(m + off, &v, 4); }
static void put16(uint8_t *m, uint64_t off, uint16_t v) { memcpy(m + off, &v, 2); }
static void put64(uint8_t *m, uint64_t off, uint64_t v) { memcpy(m + off, &v, 8); }

static void set_value(uint32_t bits, uint32_t index, uint32_t v) {   // the store's packing (dev_state.c)
    uint32_t base = 0;
    for (size_t i = 0; i < sizeof regions / sizeof regions[0]; i++)
        if (regions[i].bits == bits) base = regions[i].off;
    uint32_t per = 32 / bits, o = base + index / per * 4, w;
    memcpy(&w, mem_store + o, 4);
    if (bits == 32) w = v;
    else {
        uint32_t sh = index % per * bits, m = (1u << bits) - 1;
        w = (w & ~(m << sh)) | ((v & m) << sh);
    }
    memcpy(mem_store + o, &w, 4);
}

int main(void) {
    mem_main = calloc(1, MAIN_SIZE), mem_gd = calloc(1, GD_SIZE), mem_store = calloc(1, STORE_SIZE);
    if (!mem_main || !mem_gd || !mem_store) return 2;
    // [[[main + STORE_PTR] + 8]] -> the store; [main + GAME_DATA] -> the game data object
    put64(mem_main, STORE_PTR, MAIN + 0x10000);
    put64(mem_main, 0x10000 + 8, MAIN + 0x10100);
    put64(mem_main, 0x10100, STORE);
    put64(mem_main, GAME_DATA, GD);
    float pos[3] = {-3853.25f, 95.5f, 6239.0f}, tod = 13 * 1800 + 58 * 30;
    memcpy(mem_main + LEADER_POS, pos, 12);
    memcpy(mem_main + CLOCK + 0x30, &tod, 4);
    memcpy(mem_main + STATE_BLOCK + 0x148, "ma9990\0\0", 8);

    uint32_t x = 2463534242u;   // 2 KB of 1-bit values that don't compress, as a played store's, so the line comes in parts
    for (uint32_t o = 0x100; o < 0x900; o++) x ^= x << 13, x ^= x >> 17, x ^= x << 5, mem_store[o] = (uint8_t)x;
    set_value(16, 1, 8023);   // the story
    set_value(1, 35344, 1);   // flight
    set_value(2, 3957, 1), set_value(2, 4000, 2), set_value(2, 12, 3);
    set_value(32, 700, 0xDEADBEEF), set_value(8, 5, 200), set_value(4, 77, 9);
    for (uint32_t k = 0; k < CHARS; k++)
        if (k < 5) {
            put16(mem_gd, CHAR_BASE + k * CHAR_SIZE + 0x7A, (uint16_t)(30 + k));
            put32(mem_gd, CHAR_BASE + k * CHAR_SIZE + 0x7C, 1000u * (k + 1));
            put16(mem_gd, CHAR_BASE + k * CHAR_SIZE + 0x2F0, (uint16_t)(k + 1));
            put16(mem_gd, CHAR_BASE + k * CHAR_SIZE + 0x2F4, 10);
        }
    put32(mem_gd, 0x1B5CC, 97220);
    put32(mem_gd, 0x1B5DC + 8, 2 | 11 << 8), put32(mem_gd, 0x1B5DC + 16, 2 | 12 << 8);
    put32(mem_gd, 0x1B5DC + 24, 2 | 14 << 8);
    mem_gd[0x79ACC] = 4;
    uint16_t acc[] = {101, 2050, 3};
    for (int i = 0; i < 3; i++) put16(mem_gd, ACCEPTED + 2u * i, acc[i]);
    put32(mem_gd, ACCEPTED_COUNT, 3);

    state_log_start();   // main_base, t0; the thread is a stub: the test runs its looks
    // the load: the store appears and goes quiet, but the clock stands (the world is not up yet): no snapshot; once the
    // clock runs, the load snapshot is written
    looks(QUIET_LOOKS + 8);
    printf("expect t_noworld %.1f\n", secs());
    clock_runs = 1;
    looks(2);
    clock_runs = 0;
    printf("expect story 8023\nexpect flight 1\nexpect funds 97220\nexpect division 4\nexpect party 11,12,14\n"
           "expect accepted 101,2050,3\nexpect map ma9990\nexpect minutes 838\nexpect mission 3957 1\n"
           "expect mission 4000 2\nexpect mission 12 3\nexpect value 32:700 3735928559\nexpect value 8:5 200\n"
           "expect value 4:77 9\nexpect level 0 30\nexpect level 4 34\nexpect exp 2 3000\n");
    printf("expect t_load %.1f\n", secs());

    // play: a mission taken, a story step; then one value changes eight times (a timer: muted after NOISY_MAX)
    looks(4);
    set_value(2, 5000, 1), set_value(16, 1, 8024);
    looks(1);
    for (uint32_t i = 1; i <= 8; i++) set_value(8, 9, i), looks(1);
    printf("expect t_play %.1f\n", secs());
    printf("expect story_after 8024\nexpect mission_after 5000 1\nexpect value_after 8:9 %d\n", NOISY_MAX);
    looks(FLUSH_MS / POLL_MS + 1);   // the changes wait FLUSH_MS for their line
    printf("expect t_flushed %.1f\n", secs());

    // a save: a summary only, with the muted value's current value written as a change before it
    state_log_note("save");
    looks(1);
    printf("expect t_save1 %.1f\nexpect value_saved 8:9 8\n", secs());

    // many values in one look: CHANGE_MAX of them logged, a line for the rest, and a full snapshot
    looks(2);
    for (uint32_t i = 0; i < 100; i++) set_value(1, 1000 + i, 1);
    looks(1);
    printf("expect t_changes %.1f\nexpect change_max %d\nexpect left_out %d\n", secs(), CHANGE_MAX, 100 - CHANGE_MAX);

    // changes under the cap look by look: once the crash block's ring would overflow, a full snapshot
    for (uint32_t k = 0; k < RING_FULL / 40 + 1; k++) {
        for (uint32_t i = 0; i < 40; i++) set_value(1, 20000 + k * 40 + i, 1);
        looks(1);
    }
    printf("expect t_ring %.1f\n", secs());

    // the timer goes on, muted; saves 2 to 4 are summaries, the 5th a full snapshot
    for (uint32_t i = 9; i <= 10; i++) set_value(8, 9, i), looks(1);
    for (int k = 2; k <= FULL_SAVES; k++) {
        set_value(2, 6000 + (uint32_t)k, 1);
        looks(1);
        state_log_note("save");
        looks(1);
    }
    printf("expect t_save5 %.1f\nexpect value_final 8:9 10\nexpect mission_final %d 1\n", secs(), 6000 + FULL_SAVES);

    // idle past the summary and full times alike: only the muted timer ticks, and nothing is written
    for (uint32_t i = 0; i < (FULL_MS + 1000) / POLL_MS; i++) set_value(8, 9, 100 + i % 50), looks(1);
    printf("expect t_idle %.1f\n", secs());

    // two timers on one mute slot: both muted
    uint32_t c1 = 300, c2 = colliding(8, c1);
    for (uint32_t i = 1; i <= NOISY_MAX + 3; i++) set_value(8, c1, i), set_value(8, c2, 50 + i), looks(1);
    printf("expect collide 8:%u 8:%u\nexpect value_still 8:%u %d\nexpect value_still 8:%u %d\n", c1, c2, c1,
           NOISY_MAX + 3, c2, 50 + NOISY_MAX + 3);
    // a minute still: the muted values' last values are written and the mutes end; the next change is logged again
    plat_sleep_ms(61000);
    looks(4);
    set_value(8, 9, 11);
    looks(1);
    printf("expect value_unmuted 8:9 11\n");

    // a busy look in play (as many words as a load) while a timer ticks every look and the clock stands (Day length
    // 0): taken for a load. A bug report meanwhile is answered at once, a crash block says a load is pending, and the
    // load snapshot comes LOAD_MAX_LOOKS after the busy look whatever the timer does
    looks(2);
    for (uint32_t i = 0; i < LOAD_WORDS; i++) set_value(32, 900 + i, 7 + i);
    printf("expect t_busy %.1f\n", secs());
    looks(1);
    for (uint32_t i = 0; i < 10; i++) set_value(8, 9, 20 + i), looks(1);
    note("bug report", WANT_FULL);
    set_value(8, 9, 40), looks(1);
    printf("expect t_report_pending %.1f\n", secs());
    state_log_crash(crash_keep);
    for (uint32_t i = 0; i < LOAD_MAX_LOOKS; i++) set_value(8, 9, 50 + i % 20), looks(1);
    printf("expect t_busy_load %.1f\nexpect value_busy 32:963 70\nexpect value_end 8:9 %d\n", secs(),
           50 + (LOAD_MAX_LOOKS - 1) % 20);

    // a full snapshot whose store line fails: no snapshot, and it is tried again after a second
    deflate_fails = 1;
    note("bug report", WANT_FULL);
    looks(1);
    deflate_fails = 0;
    printf("expect t_failed %.1f\n", secs());
    looks(QUIET_LOOKS + 2);
    printf("expect t_retried %.1f\n", secs());

    // a busy look again, the clock running and a timer still ticking every look: the load snapshot comes a second or
    // two later (the timer's small changes don't hold it up)
    for (uint32_t i = 0; i < LOAD_WORDS; i++) set_value(32, 900 + i, 200 + i);
    printf("expect t_busy2 %.1f\n", secs());
    clock_runs = 1;
    for (uint32_t i = 0; i < 12; i++) set_value(8, 9, 70 + i % 5), looks(1);
    clock_runs = 0;
    printf("expect t_busy2_end %.1f\nexpect value_end 8:9 %d\n", secs(), 70 + 11 % 5);

    // a busy look with the clock stood, then the store gone for a look partway through the wait (the title screen, a
    // load) and back: the new store waits its own 15 s, not what was left of the old wait
    for (uint32_t i = 0; i < LOAD_WORDS; i++) set_value(32, 900 + i, 400 + i);
    looks(LOAD_MAX_LOOKS - 10);
    put64(mem_main, 0x10100, 0);
    looks(1);
    put64(mem_main, 0x10100, STORE);
    printf("expect t_store_back %.1f\n", secs());
    // and that load's snapshot fails: a crash block then still says a load began, and the retry writes it later
    deflate_fails = 1;
    looks(LOAD_MAX_LOOKS + 2);
    state_log_crash(crash_keep2);
    deflate_fails = 0;
    looks(12);
    printf("expect t_store_back_end %.1f\n", secs());

    // a bug report, with a position read as huge floats: a full snapshot whose summary is long; the crash block keeps
    // the whole summary line
    float big[3] = {-3.0e38f, 3.0e38f, -3.0e38f};
    memcpy(mem_main + LEADER_POS, big, 12);
    note("bug report", WANT_FULL);
    looks(1);
    printf("expect t_report %.1f\n", secs());
    // changes after it that wait for their line when the game crashes, more than the old 64-entry ring: only the
    // crash block has them
    set_value(2, 7000, 2);
    for (uint32_t k = 0; k < 3; k++) {
        for (uint32_t i = 0; i < 40; i++) set_value(1, 30000 + k * 40 + i, 1);
        looks(1);
    }
    printf("expect mission_crash 7000 2\nexpect value_crash 1:30119 1\n");
    // the log's FATAL line, then crash.txt as main.c's crash_begin and crash_end write it: its head, the FATAL line,
    // the log's last lines (an old change among them) and the state block
    printf("[host] FATAL: a fake one\n");
    printf("=== crash.txt\nXCX crash report (fake)\nFATAL: a fake one\n\nThe last lines of the log before the crash:\n");
    printf("[host] state-change: t=0.1 2:1 0>1\n[host] FATAL: a fake one\n");
    state_log_crash(crash_write);
    printf("expect crash_summary_len %zu\n", strlen(last_summary));
    printf("=== crash-loading.txt\n%s", kept);
    printf("=== crash-load-failed.txt\n%s", kept2);
    return 0;
}
