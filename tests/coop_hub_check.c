// runtime/coop_hub.c on peers that exist only in memory: each is an address and a list of the datagrams the hub sent
// there. Run by tests/coop_hub_test.py.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/coop_wire.c"
#include "../runtime/coop_hub.c"

enum { PEERS = 8, INBOX = 64, MAX = 1416, GENERATION = 7 };

typedef struct {
    size_t size;
    uint8_t bytes[MAX];
} Datagram;

// Peer p has address 100 + p. Its token and peer id are filled in from its WELCOME.
static struct {
    Datagram inbox[INBOX];
    unsigned count;
    uint64_t token;
    unsigned id;
    uint32_t sequence;
} peer[PEERS];

static CoopHub hub;
static uint64_t now;
static unsigned checks;
static uint64_t next_token = 0x1000;

#define CHECK(c) do { checks++; if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static void deliver(void *context, uint64_t to, const uint8_t *datagram, size_t size) {
    (void)context;
    CHECK(to >= 100 && to < 100 + PEERS && size <= MAX);
    unsigned p = (unsigned)(to - 100);
    CHECK(peer[p].count < INBOX);
    Datagram *d = &peer[p].inbox[peer[p].count++];
    d->size = size;
    memcpy(d->bytes, datagram, size);
}

static uint64_t new_token(void *context) {
    (void)context;
    return next_token += 0x9e3779b97f4a7c15ull;
}

static void open_room(unsigned capacity, int confirm, unsigned generation) {
    CoopHubConfig c = {.capacity = (uint8_t)capacity, .confirm_seats = (uint8_t)confirm,
                       .generation = (uint16_t)generation, .datagram_max = MAX, .loss_ms = 10000, .hold_ms = 5000,
                       .seat_ms = 3000, .send = deliver, .token = new_token};
    CHECK(coop_hub_open(&hub, &c));
    memset(peer, 0, sizeof peer);
}

static void clear(void) {
    for (unsigned p = 0; p < PEERS; p++) peer[p].count = 0;
}

static uint64_t drops(void) {
    uint64_t n = 0;
    for (unsigned i = 0; i < COOP_HUB_DROP_COUNT; i++) n += hub.dropped[i];
    return n;
}

// Peer p sends: a header with the given fields, then `size` payload bytes. Returns the datagram's length.
static size_t give(unsigned p, unsigned kind, unsigned src, unsigned dst, unsigned generation, const uint8_t *payload,
                   size_t size, uint8_t *copy) {
    uint8_t d[MAX + 64];
    CoopWireHeader h = {.version = COOP_WIRE_VERSION, .kind = (uint8_t)kind, .src = (uint8_t)src, .dst = (uint8_t)dst,
                        .generation = (uint16_t)generation, .sequence = peer[p].sequence++, .parts = 1};
    CHECK(coop_wire_put(&h, d));
    if (size) memcpy(d + COOP_WIRE_HEADER, payload, size);
    if (copy) memcpy(copy, d, COOP_WIRE_HEADER + size);
    coop_hub_receive(&hub, 100 + p, d, COOP_WIRE_HEADER + size, now);
    return COOP_WIRE_HEADER + size;
}

static void say_hello(unsigned p, uint64_t nonce) {
    uint8_t body[9] = {COOP_HUB_HELLO};
    put64(body + 1, nonce);
    give(p, COOP_WIRE_CONTROL, 0, 0, 0, body, sizeof body, NULL);
}

// A CONTROL message of member p with the given token; `extra` < 0 for none.
static void say_control(unsigned p, unsigned message, uint64_t with_token, int extra) {
    uint8_t body[10] = {(uint8_t)message};
    put64(body + 1, with_token);
    if (extra >= 0) body[9] = (uint8_t)extra;
    give(p, COOP_WIRE_CONTROL, peer[p].id, 0, GENERATION, body, extra >= 0 ? 10 : 9, NULL);
}

// Member p asks for the member with this peer id and seating number to be kicked.
static void kick(unsigned p, unsigned id, unsigned seating) {
    uint8_t body[11] = {COOP_HUB_KICK};
    put64(body + 1, peer[p].token);
    body[9] = (uint8_t)id;
    body[10] = (uint8_t)seating;
    give(p, COOP_WIRE_CONTROL, peer[p].id, 0, GENERATION, body, sizeof body, NULL);
}

// The payload of the n-th datagram in p's inbox, which must be a CONTROL datagram of the hub for peer id `dst`.
static const uint8_t *said(unsigned p, unsigned n, unsigned dst, size_t *size) {
    CoopWireHeader h;
    const uint8_t *body;
    CHECK(n < peer[p].count);
    CHECK(coop_wire_get(peer[p].inbox[n].bytes, peer[p].inbox[n].size, &h, &body, size));
    CHECK(h.kind == COOP_WIRE_CONTROL && h.src == 0 && h.dst == dst && h.generation == hub.config.generation);
    return body;
}

// p's inbox holds exactly one datagram, the hub's message `message` with these bytes after it.
static void heard(unsigned p, unsigned message, const uint8_t *rest, size_t rest_size) {
    size_t size;
    CHECK(peer[p].count == 1);
    const uint8_t *body = said(p, 0, message == COOP_HUB_FULL ? 0 : peer[p].id, &size);
    CHECK(size == 1 + rest_size && body[0] == message && !memcmp(body + 1, rest, rest_size));
}

// Peer p joins and must get peer id `id`; its WELCOME is checked and taken out of its inbox.
static void join(unsigned p, unsigned id, unsigned creator, unsigned roster_after) {
    size_t size;
    unsigned before = peer[p].count;
    say_hello(p, 0xabc0 + p);
    CHECK(peer[p].count == before + 1);
    const uint8_t *w = said(p, before, id, &size);
    CHECK(size == 25 && w[0] == COOP_HUB_WELCOME && w[1] == id && w[2] == creator && w[3] == hub.config.capacity);
    CHECK(w[4] == roster_after && get64(w + 13) == 0xabc0 + p);
    peer[p].token = get64(w + 5);
    peer[p].id = id;
    peer[p].count = before;
}

static void four_join(void) {
    open_room(4, 0, GENERATION);
    join(0, 1, 1, 0x1);
    CHECK(hub.creator == 1 && peer[0].count == 0);
    join(1, 2, 1, 0x3);
    heard(0, COOP_HUB_PEER_JOINED, (uint8_t[]){2, 0x3, 1, 1}, 4);
    clear();
    join(2, 3, 1, 0x7);
    join(3, 4, 1, 0xf);
    for (unsigned p = 0; p < 3; p++) CHECK(peer[p].count == (p < 2 ? 2u : 1u));
    CHECK(coop_hub_roster(&hub) == 0xf && !drops());
    for (unsigned a = 0; a < 4; a++)
        for (unsigned b = a + 1; b < 4; b++) CHECK(peer[a].token != peer[b].token);
    clear();
}

static void routing(void) {
    uint8_t payload[1400], sent[MAX];
    for (unsigned i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)(i * 7 + 1);
    four_join();

    // To one peer: that peer alone gets it, byte for byte. The hub does not read the payload: a full packet goes too.
    size_t n = give(1, COOP_WIRE_CARRIER, 2, 3, GENERATION, payload, 1400, sent);
    CHECK(peer[2].count == 1 && peer[2].inbox[0].size == n && !memcmp(peer[2].inbox[0].bytes, sent, n));
    CHECK(!peer[0].count && !peer[1].count && !peer[3].count && hub.forwarded == 1);
    clear();
    give(3, COOP_WIRE_LINK, 4, 1, GENERATION, payload, 40, NULL);
    CHECK(peer[0].count == 1 && !peer[1].count && !peer[2].count && !peer[3].count);
    clear();

    // To all: each other member once, and not the sender.
    n = give(1, COOP_WIRE_STATE, 2, 0, GENERATION, payload, 300, sent);
    for (unsigned p = 0; p < 4; p++) {
        CHECK(peer[p].count == (p == 1 ? 0u : 1u));
        if (p != 1) CHECK(peer[p].inbox[0].size == n && !memcmp(peer[p].inbox[0].bytes, sent, n));
    }
    CHECK(hub.forwarded == 5 && !drops());
    clear();

    // Each of these goes nowhere and is counted under its own reason.
    static const struct { unsigned from, kind, src, dst, generation, size; int reason; } bad[] = {
        {1, COOP_WIRE_CARRIER, 2, 0, GENERATION, 100, COOP_HUB_DROP_TO_ALL},       // a game packet to all
        {1, COOP_WIRE_LINK, 2, 0, GENERATION, 100, COOP_HUB_DROP_TO_ALL},
        {1, COOP_WIRE_CARRIER, 3, 4, GENERATION, 100, COOP_HUB_DROP_SRC},          // another member's id
        {1, COOP_WIRE_STATE, 0, 0, GENERATION, 100, COOP_HUB_DROP_SRC},            // the hub's
        {1, COOP_WIRE_CARRIER, 2, 3, GENERATION - 1, 100, COOP_HUB_DROP_GENERATION},
        {1, COOP_WIRE_STATE, 2, 0, GENERATION + 1, 100, COOP_HUB_DROP_GENERATION},
        {1, COOP_WIRE_CARRIER, 2, 3, GENERATION, 1401, COOP_HUB_DROP_OVERSIZE},
        {1, COOP_WIRE_CARRIER, 2, 2, GENERATION, 100, COOP_HUB_DROP_DST},          // itself
        {1, COOP_WIRE_CARRIER, 2, 5, GENERATION, 100, COOP_HUB_DROP_DST},          // no such peer id
        {5, COOP_WIRE_CARRIER, 2, 3, GENERATION, 100, COOP_HUB_DROP_STRANGER},     // a member's id from another address
        {5, COOP_WIRE_STATE, 0, 0, GENERATION, 100, COOP_HUB_DROP_STRANGER},
    };
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        uint64_t before = hub.dropped[bad[i].reason], all = drops();
        give(bad[i].from, bad[i].kind, bad[i].src, bad[i].dst, bad[i].generation, payload, bad[i].size, NULL);
        CHECK(hub.dropped[bad[i].reason] == before + 1 && drops() == all + 1);
        for (unsigned p = 0; p < PEERS; p++) CHECK(!peer[p].count);
    }
    uint64_t malformed = hub.dropped[COOP_HUB_DROP_MALFORMED];
    coop_hub_receive(&hub, 101, payload, 10, now);                                  // shorter than a header
    memset(sent, 0, COOP_WIRE_HEADER);
    coop_hub_receive(&hub, 101, sent, COOP_WIRE_HEADER, now);                       // version 0
    CHECK(hub.dropped[COOP_HUB_DROP_MALFORMED] == malformed + 2 && hub.forwarded == 5);

    // A fifth game gets FULL with its own nonce, and holds no seat afterwards.
    say_hello(4, 0x5555);
    uint8_t nonce[8];
    put64(nonce, 0x5555);
    heard(4, COOP_HUB_FULL, nonce, 8);
    CHECK(coop_hub_roster(&hub) == 0xf);
    clear();

    // A repeated HELLO is answered with the same WELCOME and takes no second seat; a new nonce from a seated address
    // is dropped.
    say_hello(2, 0xabc2);
    size_t size;
    const uint8_t *w = said(2, 0, 3, &size);
    CHECK(peer[2].count == 1 && w[0] == COOP_HUB_WELCOME && w[1] == 3 && get64(w + 5) == peer[2].token);
    say_hello(2, 0x7777);
    CHECK(peer[2].count == 1 && hub.dropped[COOP_HUB_DROP_HELLO] == 1 && !peer[0].count);
    clear();
}

static void leaving(void) {
    four_join();
    // Leaving and kicking need the member's own token, a KICK the creator's seat, and CONTROL goes to the hub only.
    say_control(2, COOP_HUB_END, peer[1].token, COOP_HUB_LEFT);
    CHECK(hub.dropped[COOP_HUB_DROP_TOKEN] == 1);
    kick(1, 3, 1);
    CHECK(hub.dropped[COOP_HUB_DROP_NOT_CREATOR] == 1);
    kick(0, 1, 1);
    CHECK(hub.dropped[COOP_HUB_DROP_DST] == 1);
    uint8_t end[10] = {COOP_HUB_END};
    put64(end + 1, peer[2].token);
    give(2, COOP_WIRE_CONTROL, 3, 1, GENERATION, end, sizeof end, NULL);
    CHECK(hub.dropped[COOP_HUB_DROP_DST] == 2);
    give(2, COOP_WIRE_CONTROL, 3, 0, GENERATION - 1, end, sizeof end, NULL);
    give(2, COOP_WIRE_CONTROL, 2, 0, GENERATION, end, sizeof end, NULL);
    CHECK(hub.dropped[COOP_HUB_DROP_GENERATION] == 1 && hub.dropped[COOP_HUB_DROP_SRC] == 1);
    give(2, COOP_WIRE_CONTROL, 3, 0, GENERATION, end, 5, NULL);
    give(2, COOP_WIRE_CONTROL, 3, 0, GENERATION, (uint8_t[]){99, 0, 0, 0, 0, 0, 0, 0, 0}, 9, NULL);
    // A valid END as part 0 of 2: the hub joins no control message, so it is not one.
    uint8_t split[COOP_WIRE_HEADER + sizeof end];
    CoopWireHeader part = {.version = COOP_WIRE_VERSION, .kind = COOP_WIRE_CONTROL, .src = 3,
                           .generation = GENERATION, .sequence = 900, .split_id = 1, .parts = 2};
    CHECK(coop_wire_put(&part, split));
    memcpy(split + COOP_WIRE_HEADER, end, sizeof end);
    coop_hub_receive(&hub, 102, split, sizeof split, now);
    CHECK(hub.dropped[COOP_HUB_DROP_MALFORMED] == 3 && coop_hub_roster(&hub) == 0xf);
    for (unsigned p = 0; p < PEERS; p++) CHECK(!peer[p].count);

    // Peer 3 leaves: the others are told, and the seat is held for 5 seconds.
    say_control(2, COOP_HUB_END, peer[2].token, COOP_HUB_LEFT);
    for (unsigned p = 0; p < 4; p++)
        if (p == 2) CHECK(!peer[p].count);
        else heard(p, COOP_HUB_PEER_LEFT, (uint8_t[]){3, COOP_HUB_LEFT, 0xb}, 3);
    clear();
    give(1, COOP_WIRE_CARRIER, 2, 3, GENERATION, end, 10, NULL);                   // to the member that left
    give(2, COOP_WIRE_CARRIER, 3, 2, GENERATION, end, 10, NULL);                   // from it
    CHECK(hub.dropped[COOP_HUB_DROP_DST] == 3 && hub.dropped[COOP_HUB_DROP_STRANGER] == 1 && !peer[1].count);
    uint8_t nonce[8];
    put64(nonce, 0xabc5);
    now += 4999;
    coop_hub_tick(&hub, now);
    say_hello(5, 0xabc5);
    heard(5, COOP_HUB_FULL, nonce, 8);
    clear();
    now += 1;
    coop_hub_tick(&hub, now);
    join(5, 3, 1, 0xf);
    CHECK(peer[0].count == 1 && peer[1].count == 1 && peer[3].count == 1 && peer[5].token != peer[2].token);
    clear();

    // Peer id 3 is another game now. A member that missed both the PEER_LEFT and the PEER_JOINED sees the same
    // roster, and the seat's seating number changed; a KICK meant for the member before does not hit this one.
    say_control(3, COOP_HUB_ALIVE, peer[3].token, -1);
    heard(3, COOP_HUB_ALIVE, (uint8_t[]){1, 0xf, 0, 1, 1, 2, 1}, 7);
    clear();
    kick(0, 3, 1);
    CHECK(hub.dropped[COOP_HUB_DROP_DST] == 4 && coop_hub_roster(&hub) == 0xf && !peer[5].count);

    // The creator kicks peer 2: it is told END, the others PEER_LEFT.
    kick(0, 2, 1);
    heard(1, COOP_HUB_END, (uint8_t[]){COOP_HUB_KICKED}, 1);
    heard(0, COOP_HUB_PEER_LEFT, (uint8_t[]){2, COOP_HUB_KICKED, 0xd}, 3);
    CHECK(peer[3].count == 1 && peer[5].count == 1);
    clear();

    // Its next keep-alive, should the END be lost, gets the same news.
    say_control(1, COOP_HUB_ALIVE, peer[1].token, -1);
    CHECK(peer[1].count == 1);
    size_t size;
    const uint8_t *e = said(1, 0, 0, &size);
    CHECK(size == 2 && e[0] == COOP_HUB_END && e[1] == COOP_HUB_NOT_MEMBER);
    clear();

    // The creator leaves: the room ends for everyone left in it, and stays ended.
    say_control(0, COOP_HUB_END, peer[0].token, COOP_HUB_LEFT);
    heard(3, COOP_HUB_END, (uint8_t[]){COOP_HUB_CLOSED}, 1);
    heard(5, COOP_HUB_END, (uint8_t[]){COOP_HUB_CLOSED}, 1);
    CHECK(!peer[0].count && hub.ended && !coop_hub_roster(&hub));
    clear();
    give(3, COOP_WIRE_STATE, 4, 0, GENERATION, end, 10, NULL);
    CHECK(hub.dropped[COOP_HUB_DROP_ENDED] == 1 && !peer[5].count && !peer[3].count);
    say_hello(6, 1);
    e = said(6, 0, 0, &size);
    CHECK(peer[6].count == 1 && size == 2 && e[0] == COOP_HUB_END && e[1] == COOP_HUB_CLOSED);

    // The next generation in the same hub: the old one's datagrams are not its own.
    open_room(2, 0, GENERATION + 1);
    say_hello(3, 0xabc3);
    size_t n;
    const uint8_t *w = said(3, 0, 1, &n);
    CHECK(w[0] == COOP_HUB_WELCOME && w[1] == 1 && w[2] == 1 && w[3] == 2);
    say_hello(4, 0xabc4);
    clear();
    give(3, COOP_WIRE_CARRIER, 1, 2, GENERATION, end, 10, NULL);
    CHECK(hub.dropped[COOP_HUB_DROP_GENERATION] == 1 && !peer[4].count);
    give(3, COOP_WIRE_CARRIER, 1, 2, GENERATION + 1, end, 10, NULL);
    CHECK(peer[4].count == 1);
    say_hello(5, 0xabc5);
    heard(5, COOP_HUB_FULL, nonce, 8);                                              // a room of two
}

static void silence(void) {
    uint8_t payload[8] = {0};
    four_join();
    // Anything the hub accepts counts as heard; a dropped datagram does not.
    now += 6000;
    say_control(0, COOP_HUB_ALIVE, peer[0].token, -1);
    heard(0, COOP_HUB_ALIVE, (uint8_t[]){1, 0xf, 0, 1, 1, 1, 1}, 7);
    give(1, COOP_WIRE_CARRIER, 2, 1, GENERATION, payload, 8, NULL);
    give(2, COOP_WIRE_STATE, 3, 0, GENERATION, payload, 8, NULL);
    give(3, COOP_WIRE_CARRIER, 4, 1, GENERATION - 1, payload, 8, NULL);
    say_control(3, COOP_HUB_ALIVE, peer[3].token + 1, -1);
    clear();
    now += 4000;
    coop_hub_tick(&hub, now);
    CHECK(coop_hub_roster(&hub) == 0x7 && hub.seat[3].state == COOP_HUB_SEAT_HELD);
    for (unsigned p = 0; p < 3; p++) heard(p, COOP_HUB_PEER_LEFT, (uint8_t[]){4, COOP_HUB_LOST, 0x7}, 3);
    CHECK(!peer[3].count);
    clear();

    // A keep-alive's answer repeats the roster, so a lost PEER_LEFT is made up for.
    say_control(1, COOP_HUB_ALIVE, peer[1].token, -1);
    heard(1, COOP_HUB_ALIVE, (uint8_t[]){1, 0x7, 0, 1, 1, 1, 1}, 7);
    clear();

    // The creator falls silent: the room ends with that reason.
    now += 3000;
    say_control(1, COOP_HUB_ALIVE, peer[1].token, -1);
    say_control(2, COOP_HUB_ALIVE, peer[2].token, -1);
    clear();
    now += 3000;
    coop_hub_tick(&hub, now);
    heard(1, COOP_HUB_END, (uint8_t[]){COOP_HUB_LOST}, 1);
    heard(2, COOP_HUB_END, (uint8_t[]){COOP_HUB_LOST}, 1);
    CHECK(hub.ended && !peer[0].count);

    // coop_hub_close tells every member once.
    four_join();
    coop_hub_close(&hub, COOP_HUB_CLOSED);
    coop_hub_close(&hub, COOP_HUB_CLOSED);
    for (unsigned p = 0; p < 4; p++) heard(p, COOP_HUB_END, (uint8_t[]){COOP_HUB_CLOSED}, 1);
}

static void provisional(void) {
    uint8_t payload[8] = {0};
    open_room(4, 1, GENERATION);
    join(0, 1, 1, 0x1);                                                             // the creator's seat is its own at once
    CHECK(hub.seat[0].state == COOP_HUB_SEAT_SEATED);
    join(1, 2, 1, 0x1);
    heard(0, COOP_HUB_PEER_JOINED, (uint8_t[]){2, 0x1, 0, 1}, 4);
    clear();
    CHECK(!coop_hub_seat(&hub, 1, now) && !coop_hub_seat(&hub, 3, now) && !coop_hub_seat(&hub, 9, now));
    CHECK(coop_hub_seat(&hub, 2, now) && !coop_hub_seat(&hub, 2, now));
    heard(0, COOP_HUB_PEER_JOINED, (uint8_t[]){2, 0x3, 1, 1}, 4);
    heard(1, COOP_HUB_PEER_JOINED, (uint8_t[]){2, 0x3, 1, 1}, 4);
    clear();

    // A provisional seat reaches the creator and is reached by it; nobody else hears of it.
    join(2, 3, 1, 0x3);
    heard(0, COOP_HUB_PEER_JOINED, (uint8_t[]){3, 0x3, 0, 1}, 4);
    CHECK(!peer[1].count);
    clear();
    // Should that PEER_JOINED be lost, the creator's next keep-alive names the waiting seat. Nobody else's does.
    say_control(0, COOP_HUB_ALIVE, peer[0].token, -1);
    heard(0, COOP_HUB_ALIVE, (uint8_t[]){1, 0x3, 0x4, 1, 1, 1, 0}, 7);
    say_control(1, COOP_HUB_ALIVE, peer[1].token, -1);
    heard(1, COOP_HUB_ALIVE, (uint8_t[]){1, 0x3, 0, 1, 1, 1, 0}, 7);
    clear();
    give(2, COOP_WIRE_LINK, 3, 1, GENERATION, payload, 8, NULL);
    give(0, COOP_WIRE_LINK, 1, 3, GENERATION, payload, 8, NULL);
    CHECK(peer[0].count == 1 && peer[2].count == 1 && !drops());
    clear();
    give(2, COOP_WIRE_LINK, 3, 2, GENERATION, payload, 8, NULL);
    give(1, COOP_WIRE_LINK, 2, 3, GENERATION, payload, 8, NULL);
    give(2, COOP_WIRE_STATE, 3, 0, GENERATION, payload, 8, NULL);
    CHECK(hub.dropped[COOP_HUB_DROP_PROVISIONAL] == 3);
    give(0, COOP_WIRE_STATE, 1, 0, GENERATION, payload, 8, NULL);                  // to all: the seated members
    CHECK(peer[1].count == 1 && !peer[2].count && !peer[0].count);
    clear();

    // Not confirmed in time, with keep-alives or without: the seat is taken back and free at once.
    now += 2999;
    say_control(2, COOP_HUB_ALIVE, peer[2].token, -1);
    coop_hub_tick(&hub, now);
    CHECK(hub.seat[2].state == COOP_HUB_SEAT_PROVISIONAL);
    clear();
    now += 1;
    coop_hub_tick(&hub, now);
    heard(2, COOP_HUB_END, (uint8_t[]){COOP_HUB_NOT_SEATED}, 1);
    heard(0, COOP_HUB_PEER_LEFT, (uint8_t[]){3, COOP_HUB_NOT_SEATED, 0x3}, 3);
    CHECK(!peer[1].count && hub.seat[2].state == COOP_HUB_SEAT_FREE);
    clear();
    say_control(0, COOP_HUB_ALIVE, peer[0].token, -1);
    say_control(1, COOP_HUB_ALIVE, peer[1].token, -1);
    clear();
    join(3, 3, 1, 0x3);
    CHECK(coop_hub_seat(&hub, 3, now) && coop_hub_roster(&hub) == 0x7);
}

int main(void) {
    CoopHubConfig c = {.capacity = 1, .send = deliver, .token = new_token};
    CHECK(!coop_hub_open(&hub, &c));
    c.capacity = 5;
    CHECK(!coop_hub_open(&hub, &c));
    c.capacity = 4;
    c.send = NULL;
    CHECK(!coop_hub_open(&hub, &c));
    routing();
    leaving();
    silence();
    provisional();
    printf("coop_hub: %u checks passed\n", checks);
    return 0;
}
