// The co-op hub: one room's members and the forwarding between them. See coop_hub.h and docs/sim-online/hub.md.
#include "coop_hub.h"

#include <string.h>

enum { TOKEN = 8, CONTROL_MAX = 32 };

static void put64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint64_t get64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static int member(const CoopHubSeat *s) {
    return s->state == COOP_HUB_SEAT_PROVISIONAL || s->state == COOP_HUB_SEAT_SEATED;
}

unsigned coop_hub_roster(const CoopHub *hub) {
    unsigned mask = 0;
    for (unsigned i = 0; i < COOP_MAX_PEERS; i++)
        if (hub->seat[i].state == COOP_HUB_SEAT_SEATED) mask |= 1u << i;
    return mask;
}

// A CONTROL datagram of the hub's own: `body` after a header from the hub (src 0) to peer id `dst` (0 for an address
// that holds no seat).
static void say(CoopHub *hub, uint64_t to, unsigned dst, const uint8_t *body, size_t size) {
    uint8_t out[COOP_WIRE_HEADER + CONTROL_MAX];
    CoopWireHeader h = {.version = COOP_WIRE_VERSION, .kind = COOP_WIRE_CONTROL, .dst = (uint8_t)dst,
                        .generation = hub->config.generation, .sequence = hub->sequence++, .parts = 1};
    if (size > CONTROL_MAX || !coop_wire_put(&h, out)) return;
    memcpy(out + COOP_WIRE_HEADER, body, size);
    hub->config.send(hub->config.context, to, out, COOP_WIRE_HEADER + size);
}

static void say_seat(CoopHub *hub, unsigned i, const uint8_t *body, size_t size) {
    say(hub, hub->seat[i].address, i + 1, body, size);
}

// To every seated member but `except` (a seat index; COOP_MAX_PEERS for none).
static void say_seated(CoopHub *hub, unsigned except, const uint8_t *body, size_t size) {
    for (unsigned i = 0; i < COOP_MAX_PEERS; i++)
        if (i != except && hub->seat[i].state == COOP_HUB_SEAT_SEATED) say_seat(hub, i, body, size);
}

static void say_end(CoopHub *hub, uint64_t to, unsigned dst, unsigned reason) {
    uint8_t body[2] = {COOP_HUB_END, (uint8_t)reason};
    say(hub, to, dst, body, sizeof body);
}

void coop_hub_close(CoopHub *hub, unsigned reason) {
    if (hub->ended) return;
    for (unsigned i = 0; i < COOP_MAX_PEERS; i++) {
        if (member(&hub->seat[i])) say_seat(hub, i, (uint8_t[]){COOP_HUB_END, (uint8_t)reason}, 2);
        hub->seat[i].state = COOP_HUB_SEAT_FREE;
    }
    hub->creator = 0;
    hub->ended = 1;
}

// Seat i's member is gone. The creator takes the room with it. A seated member's seat is held when `hold` is set, and
// the other seated members are told; of a provisional seat only the creator knew.
static void leave(CoopHub *hub, unsigned i, unsigned reason, int hold, uint64_t now) {
    CoopHubSeat *s = &hub->seat[i];
    int seated = s->state == COOP_HUB_SEAT_SEATED;
    if (i + 1 == hub->creator) {
        s->state = COOP_HUB_SEAT_FREE;   // it knows; the others are told why
        coop_hub_close(hub, reason == COOP_HUB_LOST ? COOP_HUB_LOST : COOP_HUB_CLOSED);
        return;
    }
    s->state = seated && hold && hub->config.hold_ms ? COOP_HUB_SEAT_HELD : COOP_HUB_SEAT_FREE;
    s->since = now;
    uint8_t body[4] = {COOP_HUB_PEER_LEFT, (uint8_t)(i + 1), (uint8_t)reason, (uint8_t)coop_hub_roster(hub)};
    if (seated) say_seated(hub, COOP_MAX_PEERS, body, sizeof body);
    else if (hub->creator) say_seat(hub, hub->creator - 1u, body, sizeof body);
}

static void welcome(CoopHub *hub, unsigned i) {
    const CoopHubSeat *s = &hub->seat[i];
    uint8_t body[5 + 2 * TOKEN + COOP_MAX_PEERS] = {COOP_HUB_WELCOME, (uint8_t)(i + 1), hub->creator,
                                                    hub->config.capacity, (uint8_t)coop_hub_roster(hub)};
    put64(body + 5, s->token);
    put64(body + 5 + TOKEN, s->nonce);
    for (unsigned k = 0; k < COOP_MAX_PEERS; k++) body[5 + 2 * TOKEN + k] = hub->seat[k].seating;
    say_seat(hub, i, body, sizeof body);
}

static void joined(CoopHub *hub, unsigned i, unsigned to, int everyone) {
    uint8_t body[5] = {COOP_HUB_PEER_JOINED, (uint8_t)(i + 1), (uint8_t)coop_hub_roster(hub),
                       hub->seat[i].state == COOP_HUB_SEAT_SEATED, hub->seat[i].seating};
    if (everyone) say_seated(hub, to, body, sizeof body);
    else say_seat(hub, to, body, sizeof body);
}

static void hello(CoopHub *hub, CoopHubSeat *bound, uint64_t from, uint64_t nonce, uint64_t now) {
    if (bound) {
        // The same HELLO again: its WELCOME was lost. Another nonce would be a new game at an address whose seat is
        // still taken; it gets in once that seat is given up.
        if (bound->nonce == nonce) welcome(hub, (unsigned)(bound - hub->seat));
        else hub->dropped[COOP_HUB_DROP_HELLO]++;
        return;
    }
    unsigned i = 0;
    while (i < hub->config.capacity && hub->seat[i].state != COOP_HUB_SEAT_FREE) i++;
    if (i == hub->config.capacity) {
        uint8_t body[1 + TOKEN] = {COOP_HUB_FULL};
        put64(body + 1, nonce);
        say(hub, from, 0, body, sizeof body);
        return;
    }
    CoopHubSeat *s = &hub->seat[i];
    *s = (CoopHubSeat){.address = from, .nonce = nonce, .since = now, .joined = now,
                       .seating = (uint8_t)(s->seating + 1),
                       .token = hub->config.token(hub->config.token_context)};
    if (!hub->creator) hub->creator = (uint8_t)(i + 1);
    s->state = hub->config.confirm_seats && hub->creator != i + 1 ? COOP_HUB_SEAT_PROVISIONAL : COOP_HUB_SEAT_SEATED;
    welcome(hub, i);
    if (s->state == COOP_HUB_SEAT_SEATED) joined(hub, i, i, 1);
    else joined(hub, i, hub->creator - 1u, 0);
}

int coop_hub_seat(CoopHub *hub, unsigned peer, uint64_t now_ms) {
    if (peer < 1 || peer > COOP_MAX_PEERS || hub->seat[peer - 1].state != COOP_HUB_SEAT_PROVISIONAL) return 0;
    hub->seat[peer - 1].state = COOP_HUB_SEAT_SEATED;
    hub->seat[peer - 1].since = now_ms;
    joined(hub, peer - 1, COOP_MAX_PEERS, 1);
    return 1;
}

// A CONTROL datagram. `s` is the seat bound to its address, or NULL.
static void control(CoopHub *hub, CoopHubSeat *s, uint64_t from, const CoopWireHeader *h, const uint8_t *body,
                    size_t size, uint64_t now) {
    unsigned message = size ? body[0] : 0;
    if (h->parts != 1) {
        // Every control message fits one datagram, so a part of a split one is nothing the hub waits for.
        hub->dropped[COOP_HUB_DROP_MALFORMED]++;
        return;
    }
    if (message == COOP_HUB_HELLO) {
        if (size != 1 + TOKEN || h->src || h->dst) hub->dropped[COOP_HUB_DROP_MALFORMED]++;
        else hello(hub, s, from, get64(body + 1), now);
        return;
    }
    if (!s) {
        // A game that missed its PEER_LEFT or END learns it from the answer to its next keep-alive.
        if (message == COOP_HUB_ALIVE && size == 1 + TOKEN) say_end(hub, from, 0, COOP_HUB_NOT_MEMBER);
        hub->dropped[COOP_HUB_DROP_STRANGER]++;
        return;
    }
    unsigned i = (unsigned)(s - hub->seat);
    size_t want = message == COOP_HUB_KICK ? 3 + TOKEN : message == COOP_HUB_END ? 2 + TOKEN
                  : message == COOP_HUB_ALIVE ? 1 + TOKEN : 0;
    int reason = h->src != i + 1 ? COOP_HUB_DROP_SRC
                 : h->generation != hub->config.generation ? COOP_HUB_DROP_GENERATION
                 : h->dst ? COOP_HUB_DROP_DST
                 : !want || size != want ? COOP_HUB_DROP_MALFORMED
                 : get64(body + 1) != s->token ? COOP_HUB_DROP_TOKEN : -1;
    if (reason >= 0) {
        hub->dropped[reason]++;
        return;
    }
    s->since = now;
    if (message == COOP_HUB_ALIVE) {
        // The whole membership again, so that no PEER_JOINED or PEER_LEFT has to arrive: who is seated, each seat's
        // seating number, and for the creator, which seats wait for it.
        uint8_t answer[4 + COOP_MAX_PEERS] = {COOP_HUB_ALIVE, hub->creator, (uint8_t)coop_hub_roster(hub)};
        for (unsigned k = 0; k < COOP_MAX_PEERS; k++) {
            if (i + 1 == hub->creator && hub->seat[k].state == COOP_HUB_SEAT_PROVISIONAL) answer[3] |= 1u << k;
            answer[4 + k] = hub->seat[k].seating;
        }
        say_seat(hub, i, answer, sizeof answer);
    } else if (message == COOP_HUB_END) {
        leave(hub, i, COOP_HUB_LEFT, 1, now);
    } else {
        unsigned peer = body[1 + TOKEN];
        if (i + 1 != hub->creator) hub->dropped[COOP_HUB_DROP_NOT_CREATOR]++;
        else if (peer < 1 || peer > COOP_MAX_PEERS || peer == hub->creator || !member(&hub->seat[peer - 1]) ||
                 hub->seat[peer - 1].seating != body[2 + TOKEN])   // the member the creator meant has left
            hub->dropped[COOP_HUB_DROP_DST]++;
        else {
            say_end(hub, hub->seat[peer - 1].address, peer, COOP_HUB_KICKED);
            leave(hub, peer - 1, COOP_HUB_KICKED, 1, now);
        }
    }
}

void coop_hub_receive(CoopHub *hub, uint64_t from, const uint8_t *datagram, size_t size, uint64_t now_ms) {
    CoopWireHeader h;
    const uint8_t *body;
    size_t body_size;
    if (size > hub->config.datagram_max) {
        hub->dropped[COOP_HUB_DROP_OVERSIZE]++;
        return;
    }
    if (!coop_wire_get(datagram, size, &h, &body, &body_size)) {
        hub->dropped[COOP_HUB_DROP_MALFORMED]++;
        return;
    }
    if (hub->ended) {
        // Whoever still talks to the room is told once per CONTROL datagram that it is over.
        if (h.kind == COOP_WIRE_CONTROL) say_end(hub, from, 0, COOP_HUB_CLOSED);
        hub->dropped[COOP_HUB_DROP_ENDED]++;
        return;
    }
    CoopHubSeat *s = NULL;
    for (unsigned i = 0; i < COOP_MAX_PEERS; i++)
        if (member(&hub->seat[i]) && hub->seat[i].address == from) s = &hub->seat[i];
    if (h.kind == COOP_WIRE_CONTROL) {
        control(hub, s, from, &h, body, body_size, now_ms);
        return;
    }
    if (!s) {
        hub->dropped[COOP_HUB_DROP_STRANGER]++;
        return;
    }
    unsigned i = (unsigned)(s - hub->seat);
    int provisional = s->state == COOP_HUB_SEAT_PROVISIONAL;
    const CoopHubSeat *to = h.dst >= 1 && h.dst <= COOP_MAX_PEERS ? &hub->seat[h.dst - 1] : NULL;
    int reason = h.src != i + 1 ? COOP_HUB_DROP_SRC
                 : h.generation != hub->config.generation ? COOP_HUB_DROP_GENERATION
                 : !h.dst && h.kind != COOP_WIRE_STATE ? COOP_HUB_DROP_TO_ALL
                 : !h.dst && provisional ? COOP_HUB_DROP_PROVISIONAL
                 : h.dst && (!to || to == s || !member(to)) ? COOP_HUB_DROP_DST
                 : h.dst && (provisional ? h.dst != hub->creator
                                         : to->state == COOP_HUB_SEAT_PROVISIONAL && i + 1 != hub->creator)
                       ? COOP_HUB_DROP_PROVISIONAL : -1;
    if (reason >= 0) {
        hub->dropped[reason]++;
        return;
    }
    s->since = now_ms;
    for (unsigned k = 0; k < COOP_MAX_PEERS; k++) {
        const CoopHubSeat *d = &hub->seat[k];
        if (h.dst ? d != to : d == s || d->state != COOP_HUB_SEAT_SEATED) continue;
        hub->config.send(hub->config.context, d->address, datagram, size);
        hub->forwarded++;
    }
}

void coop_hub_tick(CoopHub *hub, uint64_t now_ms) {
    for (unsigned i = 0; i < COOP_MAX_PEERS && !hub->ended; i++) {
        CoopHubSeat *s = &hub->seat[i];
        if (s->state == COOP_HUB_SEAT_HELD) {
            if (now_ms - s->since >= hub->config.hold_ms) s->state = COOP_HUB_SEAT_FREE;
        } else if (s->state == COOP_HUB_SEAT_PROVISIONAL && now_ms - s->joined >= hub->config.seat_ms) {
            say_end(hub, s->address, i + 1, COOP_HUB_NOT_SEATED);
            leave(hub, i, COOP_HUB_NOT_SEATED, 0, now_ms);
        } else if (member(s) && now_ms - s->since >= hub->config.loss_ms) {
            leave(hub, i, COOP_HUB_LOST, 1, now_ms);
        }
    }
}

int coop_hub_open(CoopHub *hub, const CoopHubConfig *config) {
    if (config->capacity < 2 || config->capacity > COOP_MAX_PEERS || !config->send || !config->token) return 0;
    memset(hub, 0, sizeof *hub);   // seating numbers start again: a generation's are its own
    hub->config = *config;
    return 1;
}
