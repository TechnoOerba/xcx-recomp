// Host check of runtime/coop_wire.c (the co-op datagram): the header's bytes and what is refused, splitting a message
// at a datagram budget, and joining parts that arrive in order, reversed, twice, mixed with another sender's message
// or not at all. Run by tests/coop_wire_test.py. No game files.
#include <stdio.h>
#include <string.h>

#include "../runtime/coop_wire.c"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// The datagrams of one split, as emitted.
enum { KEPT = COOP_WIRE_PARTS_MAX };
static struct { uint8_t bytes[COOP_WIRE_HEADER + COOP_WIRE_MESSAGE_MAX]; size_t size; } sent[KEPT];
static int sent_n, stop_after;
static int keep(void *context, const uint8_t *datagram, size_t size) {
    (void)context;
    if (stop_after && sent_n == stop_after) return 0;
    if (sent_n < KEPT) memcpy(sent[sent_n].bytes, datagram, size), sent[sent_n].size = size;
    sent_n++;
    return 1;
}

static uint8_t text[COOP_WIRE_MESSAGE_MAX + 1];
static CoopWireHeader carrier(uint16_t split_id) {
    return (CoopWireHeader){.version = COOP_WIRE_VERSION, .kind = COOP_WIRE_CARRIER, .src = 2, .dst = 3,
                            .generation = 0xbeef, .sequence = 100, .split_id = split_id, .parts = 1};
}
static unsigned split(uint16_t split_id, size_t size, size_t budget) {
    CoopWireHeader h = carrier(split_id);
    sent_n = 0;
    return coop_wire_split(&h, text, size, budget, keep, NULL);
}
// Hands datagram i of the last split to the joiner.
static int give(CoopWireJoin *j, int i, const uint8_t **message, size_t *size) {
    CoopWireHeader h;
    const uint8_t *payload;
    size_t n;
    if (!coop_wire_get(sent[i].bytes, sent[i].size, &h, &payload, &n)) return -2;
    return coop_wire_join(j, &h, payload, n, message, size);
}

static CoopWireJoin join, other;

int main(void) {
    for (size_t i = 0; i < sizeof text; i++) text[i] = (uint8_t)(i * 7 + i / 251);
    const uint8_t *message;
    size_t size;

    // The header's bytes: little-endian, in the documented places.
    CoopWireHeader h = {.version = COOP_WIRE_VERSION, .kind = COOP_WIRE_STATE, .flags = 0x5, .src = 0x11, .dst = 0x22,
                        .generation = 0x3344, .sequence = 0x55667788, .split_id = 0x99aa, .part = 2, .parts = 3};
    uint8_t bytes[COOP_WIRE_HEADER + 4] = {0};
    static const uint8_t want[COOP_WIRE_HEADER] = {COOP_WIRE_VERSION, 0, COOP_WIRE_STATE, 0x5, 0x11, 0x22, 0x44, 0x33,
                                                   0x88, 0x77, 0x66, 0x55, 0xaa, 0x99, 2, 3};
    CHECK(coop_wire_put(&h, bytes) && !memcmp(bytes, want, sizeof want));

    // Every field comes back, and the payload is what follows the header.
    CoopWireHeader back;
    const uint8_t *payload;
    size_t n;
    memcpy(bytes + COOP_WIRE_HEADER, "abcd", 4);
    CHECK(coop_wire_get(bytes, sizeof bytes, &back, &payload, &n) && n == 4 && payload == bytes + COOP_WIRE_HEADER);
    CHECK(back.version == h.version && back.kind == h.kind && back.flags == h.flags && back.src == h.src &&
          back.dst == h.dst && back.generation == h.generation && back.sequence == h.sequence &&
          back.split_id == h.split_id && back.part == h.part && back.parts == h.parts);
    CHECK(coop_wire_get(bytes, COOP_WIRE_HEADER, &back, &payload, &n) && n == 0);   // a header alone is a datagram

    // Each kind is accepted, the values around them are not.
    for (int kind = 0; kind < 256; kind++) {
        CoopWireHeader k = h;
        k.kind = (uint8_t)kind;
        CHECK(coop_wire_put(&k, bytes) == (kind >= COOP_WIRE_CONTROL && kind <= COOP_WIRE_LINK));
    }

    // Refused when written: another version, high flag bits, no parts, too many parts, a part past the last.
    // out stays as it was.
    struct { int field, value; } bad[] = {{0, COOP_WIRE_VERSION + 1}, {0, 0}, {1, 0x10}, {1, 0x80}, {2, 0},
                                          {2, COOP_WIRE_PARTS_MAX + 1}, {3, 3}, {3, 255}};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        CoopWireHeader b = h;
        if (bad[i].field == 0) b.version = (uint16_t)bad[i].value;
        if (bad[i].field == 1) b.flags = (uint8_t)bad[i].value;
        if (bad[i].field == 2) b.parts = (uint8_t)bad[i].value, b.part = 0;
        if (bad[i].field == 3) b.part = (uint8_t)bad[i].value;
        uint8_t out[COOP_WIRE_HEADER];
        memset(out, 0xcc, sizeof out);
        CHECK(!coop_wire_put(&b, out) && out[0] == 0xcc && out[15] == 0xcc);
    }

    // Refused when read: the same headers arriving from someone else, and a datagram shorter than a header. Nothing
    // is written.
    static const struct { int at; uint8_t value; } wrong[] = {{0, COOP_WIRE_VERSION + 1}, {1, 1}, {2, 0}, {2, 5},
                                                              {3, 0x10}, {15, 0}, {15, COOP_WIRE_PARTS_MAX + 1}, {14, 3}};
    for (unsigned i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        uint8_t in[COOP_WIRE_HEADER];
        memcpy(in, want, sizeof in);
        in[wrong[i].at] = wrong[i].value;
        memset(&back, 0xee, sizeof back), payload = NULL, n = 77;
        CHECK(!coop_wire_get(in, sizeof in, &back, &payload, &n) && back.kind == 0xee && !payload && n == 77);
    }
    for (size_t shorter = 0; shorter < COOP_WIRE_HEADER; shorter++)
        CHECK(!coop_wire_get(want, shorter, &back, &payload, &n));

    // A message that fits goes as one datagram, part 0 of 1, with the caller's sequence. So does an empty one.
    CHECK(split(1, 1184, 1200) == 1 && sent_n == 1 && sent[0].size == 1200);
    CHECK(coop_wire_get(sent[0].bytes, sent[0].size, &back, &payload, &n) && back.part == 0 && back.parts == 1 &&
          back.sequence == 100 && back.split_id == 1 && back.kind == COOP_WIRE_CARRIER && back.src == 2 &&
          back.dst == 3 && back.generation == 0xbeef && n == 1184 && !memcmp(payload, text, n));
    CHECK(give(&join, 0, &message, &size) == 1 && size == 1184 && message == sent[0].bytes + COOP_WIRE_HEADER);
    CHECK(split(2, 0, 1200) == 1 && sent[0].size == COOP_WIRE_HEADER && give(&join, 0, &message, &size) == 1 && !size);

    // One byte more than fits: two datagrams, the first no longer than the budget, the last no longer than the first,
    // sequence counting up from the caller's.
    CHECK(split(3, 1185, 1200) == 2 && sent_n == 2 && sent[0].size <= 1200 && sent[1].size <= sent[0].size);
    for (int i = 0; i < 2; i++)
        CHECK(coop_wire_get(sent[i].bytes, sent[i].size, &back, &payload, &n) && back.part == i && back.parts == 2 &&
              back.sequence == 100u + (unsigned)i && back.split_id == 3);
    CHECK(give(&join, 0, &message, &size) == 0 && give(&join, 1, &message, &size) == 1 && size == 1185 &&
          !memcmp(message, text, size));

    // The game's full packet (1,400 bytes) at budgets from tight to roomy, and the longest message at the smallest
    // budget that still holds it: parts in order, reversed, and with every part given twice.
    static const struct { size_t size, budget; unsigned parts; } cases[] = {
        {1400, 1200, 2}, {1400, 1416, 1}, {1400, 716, 2}, {1400, 715, 3}, {1400, 104, 16}, {4096, 272, 16},
        {4096, 1200, 4}, {16, 17, 16}, {3, 17, 3}};
    for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
        unsigned parts = split((uint16_t)(10 + c), cases[c].size, cases[c].budget);
        CHECK(parts == cases[c].parts && sent_n == (int)parts);
        for (unsigned i = 0; i < parts; i++) CHECK(sent[i].size <= cases[c].budget);
        for (int order = 0; order < 3 && parts > 1; order++) {
            int got = 0;
            for (unsigned i = 0; i < parts; i++) {
                int at = order == 1 ? (int)(parts - 1 - i) : (int)i;
                got = give(&join, at, &message, &size);
                CHECK(got == (i + 1 == parts));
                if (order == 2 && i + 1 < parts) CHECK(give(&join, at, &message, &size) == 0);   // a part given twice
            }
            CHECK(got == 1 && size == cases[c].size && !memcmp(message, text, size));
        }
    }

    // The last part first, then the middle, then the first: the same message.
    CHECK(split(40, 3000, 1016) == 3);
    CHECK(give(&join, 2, &message, &size) == 0 && give(&join, 1, &message, &size) == 0 &&
          give(&join, 0, &message, &size) == 1 && size == 3000 && !memcmp(message, text, size));

    // Refused whole, with nothing emitted: longer than the longest message, a budget with no room for payload, more
    // parts than allowed, a header the codec refuses.
    CHECK(split(50, COOP_WIRE_MESSAGE_MAX + 1, 1200) == 0 && sent_n == 0);
    CHECK(split(50, 100, COOP_WIRE_HEADER) == 0 && split(50, 100, 0) == 0 && sent_n == 0);
    CHECK(split(50, 16, 16 + 1) == 16 && split(50, 17, 16 + 1) == 0 && sent_n == 0);
    h = carrier(50), h.kind = 9, sent_n = 0;
    CHECK(coop_wire_split(&h, text, 2000, 1200, keep, NULL) == 0 && sent_n == 0);

    // A transport that stops taking datagrams: the split says 0, and the receiver never completes that message.
    stop_after = 1;
    CHECK(split(51, 3000, 1016) == 0 && sent_n == 1);
    stop_after = 0;

    // A lost part: the message never arrives, and the next message is not disturbed by what is left of it.
    CHECK(split(60, 3000, 1016) == 3 && give(&join, 0, &message, &size) == 0 && give(&join, 2, &message, &size) == 0);
    CHECK(split(61, 2000, 1016) == 2 && give(&join, 0, &message, &size) == 0 &&
          give(&join, 1, &message, &size) == 1 && size == 2000 && !memcmp(message, text, size));

    // More unfinished messages than slots: the oldest gives way, the newer ones still complete.
    memset(&join, 0, sizeof join);
    for (int m = 0; m <= COOP_WIRE_JOIN_SLOTS; m++)
        CHECK(split((uint16_t)(70 + m), 2000 + (size_t)m, 1216) == 2 && give(&join, 0, &message, &size) == 0);
    for (int m = COOP_WIRE_JOIN_SLOTS; m >= 0; m--) {
        CHECK(split((uint16_t)(70 + m), 2000 + (size_t)m, 1216) == 2);
        int got = give(&join, 1, &message, &size);
        if (m == 0) CHECK(got == 0);   // its first part was the one replaced
        else CHECK(got == 1 && size == 2000 + (size_t)m && !memcmp(message, text, size));
    }

    // Two senders use the same split id at once. Each has its own joiner, so neither sees the other's parts.
    memset(&join, 0, sizeof join);
    CHECK(split(80, 2000, 1016) == 2 && give(&join, 0, &message, &size) == 0);
    for (size_t i = 0; i < sizeof text; i++) text[i] ^= 0xff;
    CHECK(split(80, 2000, 1016) == 2 && give(&other, 0, &message, &size) == 0 &&
          give(&other, 1, &message, &size) == 1 && size == 2000 && !memcmp(message, text, size));
    for (size_t i = 0; i < sizeof text; i++) text[i] ^= 0xff;
    CHECK(split(80, 2000, 1016) == 2 && give(&join, 1, &message, &size) == 1 && !memcmp(message, text, size));

    // The same split id under another generation, kind or part count is another message.
    memset(&join, 0, sizeof join);
    CHECK(split(90, 2000, 1016) == 2 && give(&join, 0, &message, &size) == 0);
    h = carrier(90), h.generation++, h.part = 1, h.parts = 2;
    CHECK(coop_wire_join(&join, &h, text, 1000, &message, &size) == 0);
    h = carrier(90), h.kind = COOP_WIRE_LINK, h.part = 1, h.parts = 2;
    CHECK(coop_wire_join(&join, &h, text, 1000, &message, &size) == 0);
    h = carrier(90), h.part = 1, h.parts = 3;
    CHECK(coop_wire_join(&join, &h, text, 1000, &message, &size) == 0);
    CHECK(give(&join, 1, &message, &size) == 1 && size == 2000 && !memcmp(message, text, size));

    // Parts a sender of this code never makes are refused, and the message they claimed to belong to is dropped:
    // an empty part, two sizes among the parts in front of the last, a last part longer than the others (arriving
    // after them or before), and parts that add up past the longest message.
    memset(&join, 0, sizeof join);
    h = carrier(100), h.parts = 3;
    CHECK(coop_wire_join(&join, &h, text, 0, &message, &size) == -1);
    h.part = 0;
    CHECK(coop_wire_join(&join, &h, text, 500, &message, &size) == 0);
    h.part = 1;
    CHECK(coop_wire_join(&join, &h, text, 499, &message, &size) == -1);
    h.part = 0;
    CHECK(coop_wire_join(&join, &h, text, 500, &message, &size) == 0);   // dropped: this begins it again
    h.part = 2;
    CHECK(coop_wire_join(&join, &h, text, 501, &message, &size) == -1);
    h = carrier(101), h.parts = 2, h.part = 1;
    CHECK(coop_wire_join(&join, &h, text, 600, &message, &size) == 0);
    h.part = 0;
    CHECK(coop_wire_join(&join, &h, text, 599, &message, &size) == -1);
    h = carrier(102), h.parts = 16, h.part = 0;
    CHECK(coop_wire_join(&join, &h, text, 300, &message, &size) == -1);   // fifteen parts of 300 are already too long
    h = carrier(103), h.parts = 16, h.part = 15;
    CHECK(coop_wire_join(&join, &h, text, 257, &message, &size) == -1);   // sixteen parts of at least 257 as well
    h = carrier(104), h.parts = 2, h.part = 0;
    CHECK(coop_wire_join(&join, &h, text, COOP_WIRE_MESSAGE_MAX + 1, &message, &size) == -1);
    h = carrier(105), h.parts = 0;
    CHECK(coop_wire_join(&join, &h, text, 10, &message, &size) == -1);    // a header coop_wire_get never returns
    // After all of that the joiner still works.
    CHECK(split(106, 4096, 1200) == 4);
    for (int i = 0; i < 4; i++) CHECK(give(&join, i, &message, &size) == (i == 3));
    CHECK(size == 4096 && !memcmp(message, text, size));

    printf(fails ? "coop_wire_check: %d FAILED\n" : "coop_wire_check: ok\n", fails);
    return fails != 0;
}
