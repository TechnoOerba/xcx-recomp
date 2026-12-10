// The co-op hub: one room's members and the forwarding between them (docs/sim-online/hub.md). It is handed each
// datagram with the address it came from and the time, and answers through one send function. Nothing here opens a
// socket, starts a thread, reads a clock or allocates, and it reads no byte past the 16-byte header of a datagram
// that is not CONTROL.
#ifndef COOP_HUB_H
#define COOP_HUB_H

#include <stddef.h>
#include <stdint.h>

#include "coop_wire.h"

// The first payload byte of a CONTROL datagram. From a peer, the messages after HELLO carry the peer's token in the
// next 8 bytes; from the hub there is no token. What follows, per message (docs/sim-online/hub.md has the bytes):
enum {
    COOP_HUB_HELLO = 1,         // peer: nonce(8). Asks for a seat
    COOP_HUB_WELCOME = 2,       // hub: peer, creator, capacity, roster, token(8), nonce(8), seatings(4). The seat
    COOP_HUB_PEER_JOINED = 3,   // hub: peer, roster, seated (0: provisional, told to the creator alone), seating
    COOP_HUB_PEER_LEFT = 4,     // hub: peer, reason, roster
    COOP_HUB_FULL = 5,          // hub: nonce(8). No seat is free
    COOP_HUB_KICK = 6,          // creator: peer, its seating. That member leaves
    COOP_HUB_END = 7,           // peer: reason. It leaves; from the creator, the room ends. Hub: reason
    COOP_HUB_ALIVE = 8,         // peer: nothing more. Hub, in answer: creator, roster, provisional, seatings(4)
};

// Why a member left or the room ended.
enum {
    COOP_HUB_LEFT = 1,          // it said END
    COOP_HUB_LOST = 2,          // nothing was heard from it for loss_ms
    COOP_HUB_KICKED = 3,
    COOP_HUB_CLOSED = 4,        // the room ended: its creator left, or coop_hub_close
    COOP_HUB_NOT_MEMBER = 5,    // the answer to ALIVE from an address that holds no seat
    COOP_HUB_NOT_SEATED = 6,    // a provisional seat was not confirmed within seat_ms
};

// Why a datagram was dropped; the index of CoopHub.dropped.
enum {
    COOP_HUB_DROP_OVERSIZE,     // longer than datagram_max
    COOP_HUB_DROP_MALFORMED,    // no valid header; a CONTROL datagram that is part of a split message, has a payload
                                // of the wrong length or is an unknown message
    COOP_HUB_DROP_STRANGER,     // its address holds no seat
    COOP_HUB_DROP_SRC,          // src is not the peer id bound to its address
    COOP_HUB_DROP_GENERATION,   // not the room's generation
    COOP_HUB_DROP_DST,          // dst is the sender, no member, or (CONTROL) not 0; a KICK that names no such member
    COOP_HUB_DROP_TO_ALL,       // dst 0 and the kind is not STATE
    COOP_HUB_DROP_PROVISIONAL,  // to or from a provisional seat, and the other end is not the creator
    COOP_HUB_DROP_TOKEN,        // a CONTROL message without the member's token
    COOP_HUB_DROP_NOT_CREATOR,  // KICK from another member than the creator
    COOP_HUB_DROP_HELLO,        // HELLO with a new nonce from an address that holds a seat
    COOP_HUB_DROP_ENDED,        // the room has ended
    COOP_HUB_DROP_COUNT
};

enum {
    COOP_HUB_SEAT_FREE,
    COOP_HUB_SEAT_PROVISIONAL,  // waits for coop_hub_seat; it reaches the creator and nobody else
    COOP_HUB_SEAT_SEATED,
    COOP_HUB_SEAT_HELD,         // its member left less than hold_ms ago; nobody gets it yet
};

// Sends one datagram to an address. The hub does not look at the result: a datagram may be lost.
typedef void (*CoopHubSend)(void *context, uint64_t to, const uint8_t *datagram, size_t size);

typedef struct {
    uint8_t capacity;        // seats, 2 to COOP_MAX_PEERS
    uint8_t confirm_seats;   // 1: a joiner's seat is provisional until coop_hub_seat (a backend whose hub runs in
                             // the creator's game and can tell that the pair link is up)
    uint16_t generation;     // the room's session generation
    uint32_t datagram_max;   // a longer datagram is dropped
    uint32_t loss_ms;        // a member silent this long has left
    uint32_t hold_ms;        // a seat stays taken this long after its member left: the game holds the place as long
    uint32_t seat_ms;        // a provisional seat not confirmed in this time is taken back
    CoopHubSend send;
    void *context;           // send's first argument
    uint64_t (*token)(void *token_context);   // a new unpredictable number per call
    void *token_context;
} CoopHubConfig;

typedef struct {
    uint8_t state;           // COOP_HUB_SEAT_*
    uint8_t seating;         // how many members this seat has had, modulo 256: it tells two members that had the same
                             // peer id apart
    uint64_t address;        // where its HELLO came from
    uint64_t token, nonce;
    uint64_t since;          // when it was last heard; of a held seat, when its member left
    uint64_t joined;         // when its HELLO was answered
} CoopHubSeat;

// One room. Read its fields; change them only through the functions below.
typedef struct {
    CoopHubConfig config;
    CoopHubSeat seat[COOP_MAX_PEERS];   // seat[i] is peer id i + 1
    uint8_t creator;                    // peer id of the first member; 0 before it joined
    uint8_t ended;
    uint32_t sequence;                  // of the hub's own datagrams
    uint64_t forwarded;                 // datagrams handed on, counted once per destination
    uint64_t dropped[COOP_HUB_DROP_COUNT];
} CoopHub;

// Starts an empty room. 0, with *hub unchanged, when the capacity is out of range or send or token is missing.
// The first HELLO the room is handed becomes its creator, so the game that opens a room hands in its own first.
// A room that ended starts its next generation by another coop_hub_open.
int coop_hub_open(CoopHub *hub, const CoopHubConfig *config);

// One received datagram and the address it came from.
void coop_hub_receive(CoopHub *hub, uint64_t from, const uint8_t *datagram, size_t size, uint64_t now_ms);

// Time passing: silent members leave, held seats come free, unconfirmed provisional seats are taken back. Call it
// several times a second.
void coop_hub_tick(CoopHub *hub, uint64_t now_ms);

// Confirms a provisional seat: every member, the joiner included, is told PEER_JOINED. 0 when that peer id holds no
// provisional seat.
int coop_hub_seat(CoopHub *hub, unsigned peer, uint64_t now_ms);

// Ends the room: every member is told END with this reason, and every later datagram is dropped.
void coop_hub_close(CoopHub *hub, unsigned reason);

// Bit (id - 1) is set for each seated member.
unsigned coop_hub_roster(const CoopHub *hub);

#endif
