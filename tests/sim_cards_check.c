// Host check of runtime/sim_cards.c (simulated online's own notices): the feed's rules with a fake clock and a fake
// roster. Run by tests/sim_cards_test.py. No game files.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/platform/platform.h"   // first, so the fake clock below replaces plat_now_ms in sim_cards.c
static uint64_t fake_ms = 1000000;
static uint64_t fake_plat_now_ms(void) { return fake_ms; }
#define plat_now_ms fake_plat_now_ms

#include "../runtime/sim_cards.c"

// ---- stubs for what sim_cards.c reaches
const char *cfg_get(const char *key) { (void)key; return NULL; }
void rt_log(const char *fmt, ...) { (void)fmt; }
int sim_roster_member(int id, const char **name, int *div) {
    static const char *const names[] = {"Ruth", "Rook", "Juno", "Oskar"};
    if (id < 0 || id > 3) return 0;
    *name = names[id], *div = id;
    return 1;
}
int sim_roster_is_friend(int id) { return id == 0; }
const RtLoaded *ldr_module(int i) { (void)i; return NULL; }
int movie_playing(void) { return 0; }
void plat_mutex_lock(PlatMutex *m) { (void)m; }   // one thread here
void plat_mutex_unlock(PlatMutex *m) { (void)m; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int shown(void) {   // cards on screen now, not leaving
    SimCard c[16];
    float a[16], b[16];
    int n = sim_cards_snapshot(c, a, b, 16, fake_ms), k = 0;
    for (int i = 0; i < n; i++) k += b[i] == 0;
    return k;
}

static const SimCard *card(uint32_t id) {
    for (int i = 0; i < nring; i++)
        if (ring[i].id == id) return &ring[i];
    return NULL;
}

int main(void) {
    // a line, its typing card, then the reply turns the typing card into the line under it
    uint32_t a = sim_card_post(SIM_CARD_CHAT, 0, 0, "Ruth", NULL, "ROOK! Say hello, sweetheart!");
    CHECK(a && card(a)->friend_ && card(a)->division == 0, "a line from a friend: star and division filled");
    sim_card_typing(1, a);
    sim_card_typing(1, a);   // asked again: still one
    int typing = 0;
    for (int i = 0; i < nring; i++) typing += ring[i].typing;
    CHECK(typing == 1, "one typing card, got %d", typing);
    fake_ms += 3000;
    uint32_t r = sim_card_post(SIM_CARD_CHAT, 1, a, "Rook", NULL, "...Hello.");
    CHECK(r && card(r)->parent == a && !card(r)->typing && !strcmp(card(r)->text, "...Hello."), "the reply took the typing card");
    CHECK(nring == 2, "two cards (the line and its reply), got %d", nring);
    CHECK(card(a)->until_ms >= card(r)->until_ms, "the line stays as long as its reply");
    // reading time: short and long lines
    CHECK(card(r)->until_ms - card(r)->shown_ms == 4500 || card(r)->until_ms - card(r)->shown_ms >= 4500, "a short line stays at least 4.5 s");
    char longt[400];
    memset(longt, 'x', 300), longt[300] = 0;
    uint32_t l = sim_card_post(SIM_CARD_CHAT, 2, 0, "Juno", NULL, longt);
    CHECK(card(l)->until_ms - card(l)->shown_ms == 11000, "a long line stays 11 s");
    // at most three up: a fourth sends the oldest (and its reply) on its way
    uint32_t d = sim_card_post(SIM_CARD_TASK, -1, 0, "New squad tasks", NULL, "Five new tasks.");
    CHECK(shown() <= 3, "at most three on screen, got %d", shown());
    CHECK(fake_ms >= card(a)->until_ms, "the oldest line is leaving");
    CHECK(fake_ms >= card(r)->until_ms, "its reply goes with it");
    CHECK(card(d)->who == -1 && card(d)->division == -1, "a task card is about no one");
    // a dropped reply: the typing card goes
    sim_card_typing(3, l);
    sim_card_drop_typing(3);
    int live_typing = 0;
    for (int i = 0; i < nring; i++) live_typing += ring[i].typing && fake_ms < ring[i].until_ms;
    CHECK(live_typing == 0, "the dropped typing card is leaving");
    // a cutscene: chat is dropped, news waits, the clocks stop
    fake_ms += 20000;
    sim_cards_hidden(2);
    uint32_t gone = sim_card_post(SIM_CARD_CHAT, 0, 0, "Ruth", NULL, "Nice view.");
    CHECK(gone == 0, "chat during a cutscene is dropped");
    uint32_t news = sim_card_post(SIM_CARD_JOINED, 3, 0, NULL, "Lv 40", "Joined the squad.");
    CHECK(news != 0, "news during a cutscene waits");
    SimCard tmp[16];
    float ta[16], tb[16];
    CHECK(sim_cards_snapshot(tmp, ta, tb, 16, fake_ms) == 0, "nothing drawn while hidden");
    fake_ms += 60000;   // a minute of cutscene
    sim_cards_hidden(0);
    CHECK(card(news) && fake_ms < card(news)->until_ms, "the news shows after the cutscene, its time not used up");
    CHECK(!strcmp(card(news)->name, "Oskar"), "a card about someone takes their name");
    printf("%s %d checks, %d failed\n", fails ? "FAILED" : "ok", checks, fails);
    return fails != 0;
}
