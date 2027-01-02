// The main menu's Online > Disconnect (runtime/coop_disconnect.c) with the game's confirm box as a stand-in: what the row
// says of itself, the box it opens, and what each answer does. Run by tests/coop_disconnect_test.py. No game files.
#include "../runtime/coop_disconnect.c"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

static int failures, checks;
#define CHECK(cond, ...)                                                                                              \
    do {                                                                                                              \
        checks++;                                                                                                     \
        if (!(cond)) failures++, printf("FAIL line %d: ", __LINE__), printf(__VA_ARGS__), printf("\n");               \
    } while (0)

void rt_log(const char *fmt, ...) { (void)fmt; }
static const ModMenuRow *row;
static int row_at;
void mod_menu_runtime_row(int at, const ModMenuRow *r) { row_at = at, row = r; }
static int squad, asked_leave;
int coop_addon_squad(void) { return squad; }
void coop_addon_ask_leave(void) { asked_leave++; }
const char *ui_text(UiTextId id) {
    static char text[8][16];
    static int at;
    char *t = text[at++ & 7];
    snprintf(t, 16, "text %d", (int)id);
    return t;
}

// ---- the game's side: a text holds its words in place, and the box is looked at as it opens
enum { MANAGER = 0x1234 };
static int held, opened, closed, choices, answer;
static char question[16], choice[7][16];
static uint64_t texts[16];
uint64_t rt_call(Cpu *c, uint64_t fn, int n, ...) {
    va_list ap;
    va_start(ap, n);
    uint64_t a = va_arg(ap, uint64_t), b = va_arg(ap, uint64_t), r = 0;
    va_end(ap);
    uint8_t *p = (uint8_t *)(uintptr_t)a;
    if (fn == F_BOX_INIT) {
        CHECK(!(a & 15), "the box's alignment");
        memset(p + COUNT, 0, BOX_SIZE - COUNT);
        ST32(a + 0x328, 0x1010000);
    } else if (fn == F_TEXT_SET) {
        CHECK(!LD32(a + 0x28), "a text set twice");
        snprintf((char *)p, 16, "%s", (const char *)(uintptr_t)b);
        ST32(a + 0x28, 4);
        texts[held++] = a;
    } else if (fn == F_TEXT_FREE) {
        CHECK(held && LD32(a + 0x28) == 4, "a text freed that holds nothing");
        ST32(a + 0x28, 0);
        held--;
    } else if (fn == F_BOX_OPEN) {
        CHECK(a == MANAGER && LD32(b + 0x328) == 0x1010001, "opened with the box as the game makes it, and B closes it");
        opened++, choices = (int)LD64(b + COUNT);
        memcpy(question, (char *)(uintptr_t)b + QUESTION, 16);
        for (int k = 0; k < choices && k < 7; k++) {
            uint64_t at = b + CHOICES + k * CHOICE_SIZE;
            memcpy(choice[k], (char *)(uintptr_t)at, 16);
            CHECK(!LD32(at + 0x30 + 0x28) && !LD8(at + 0x60) && LD32(at + 0x64) == 0xffffffffu, "choice %d", k);
        }
    } else if (fn == F_BOX_ANSWER) {
        CHECK(a == MANAGER, "the manager");
        r = (uint32_t)answer;
    } else if (fn == F_BOX_CLOSE) {
        CHECK(a == MANAGER && answer, "closed once answered");
        closed++;
    } else {
        CHECK(0, "a call of %#llx", (unsigned long long)fn);
    }
    for (int k = 0; k < 19; k++) c->x[k] = 0xbad;   // what a call may change
    c->x[30] = 0xbad;
    return r;
}

static Cpu cpu;
static void fresh(void) {
    memset(&cpu, 0, sizeof cpu);
    for (int k = 0; k < 31; k++) cpu.x[k] = 1000 + k;
    opened = closed = asked_leave = answer = 0;
}
static int kept(void) {
    for (int k = 0; k < 31; k++)
        if (cpu.x[k] != 1000u + k) return 0;
    return 1;
}
static int says(const char *shown, UiTextId id) { return !strcmp(shown, ui_text(id)); }

static void asks(int state, UiTextId words) {
    fresh();
    squad = state;
    row->open(&cpu);
    CHECK(opened == 1 && choices == 2 && !held && kept(), "the box: %d opened, %d choices, %d texts left", opened, choices, held);
    CHECK(says(question, words) && says(choice[0], UI_NATIVE_DISCONNECT) && says(choice[1], UI_NATIVE_DISCONNECT_NO), "its words");
    CHECK(!row->ended(&cpu) && !row->ended(&cpu) && !closed && !asked_leave && kept(), "it waits for the answer");
}
static void answers(int a, int leaves) {
    answer = a;
    if (leaves) {
        for (int k = 0; k < 3; k++)
            CHECK(!row->ended(&cpu) && closed == 1 && asked_leave == 1 && kept(), "the menu waits until it has left");
        squad = COOP_SQUAD_NONE;
    }
    CHECK(row->ended(&cpu) && closed == 1 && asked_leave == leaves && kept(), "answer %d: %d left", a, asked_leave);
    CHECK(row->enabled() == !leaves, "the row after answer %d", a);
    CHECK(row->ended(&cpu) && closed == 1 && asked_leave == leaves, "answer %d taken once", a);
}

static void set_half(const char *v) {
#ifdef _WIN32
    _putenv_s("XCX_COUCH_SPLIT", v);
#else
    setenv("XCX_COUCH_SPLIT", v, 1);
#endif
}

int main(void) {
    uint64_t page = UI_MANAGER & ~0xffffull;
#ifdef _WIN32
    void *got = VirtualAlloc((void *)(uintptr_t)page, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    void *got = mmap((void *)(uintptr_t)page, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
#endif
    if (got != (void *)(uintptr_t)page) return printf("no memory at the manager's address\n"), 2;
    ST64(UI_MANAGER, MANAGER);
    set_half("");
    coop_disconnect_register();
    CHECK(row && row_at == MOD_MENU_ROW_DISCONNECT && !row->label && row->text == UI_NATIVE_DISCONNECT, "the row");

    squad = COOP_SQUAD_NONE;
    CHECK(!row->shown(), "not in the list outside a squad");
    squad = COOP_SQUAD_JOINED;
    CHECK(row->shown() && row->enabled(), "there and white in one");
    set_half("1");
    CHECK(row->shown() && !row->enabled(), "gray in split screen");
    set_half("");

    asks(COOP_SQUAD_JOINED, UI_NATIVE_DISCONNECT_JOINED);
    answers(1, 1);
    asks(COOP_SQUAD_ENDS, UI_NATIVE_DISCONNECT_ENDS);
    answers(2, 0);
    asks(COOP_SQUAD_GOES_ON, UI_NATIVE_DISCONNECT_GOES_ON);
    answers(-1, 0);

    asks(COOP_SQUAD_JOINED, UI_NATIVE_DISCONNECT_JOINED);
    squad = COOP_SQUAD_ENDS, answer = 1;    // the squad became this game's under the question
    CHECK(!row->ended(&cpu) && opened == 2 && closed == 1 && !asked_leave && says(question, UI_NATIVE_DISCONNECT_ENDS), "asked again");
    CHECK(!row->ended(&cpu) && closed == 2 && asked_leave == 1, "and the second yes leaves");
    int waits = 0;
    while (!row->ended(&cpu) && waits < 1000) waits++;
    CHECK(waits > 30 && waits < 1000, "a squad that stays holds the menu for %d asks", waits);
    asks(COOP_SQUAD_JOINED, UI_NATIVE_DISCONNECT_JOINED);
    squad = COOP_SQUAD_NONE, answer = 1;
    CHECK(row->ended(&cpu) && closed == 1 && !asked_leave, "a yes after the squad ended");
    asks(COOP_SQUAD_JOINED, UI_NATIVE_DISCONNECT_JOINED);
    CHECK(row->shown() && row->ended(&cpu) && !closed, "a menu built anew waits for no earlier box");

    fresh();
    squad = COOP_SQUAD_NONE;    // it ended under the open list
    row->open(&cpu);
    CHECK(!opened && row->ended(&cpu) && !closed && !asked_leave, "nothing to ask without a squad");
    squad = COOP_SQUAD_JOINED;
    ST64(UI_MANAGER, 0);
    row->open(&cpu);
    CHECK(!opened && row->ended(&cpu) && !asked_leave, "nor before the game has its manager");

    printf("coop_disconnect_check: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
