// The co-op datagram: its 16-byte header, and splitting a message over several datagrams and joining them again
// (docs/sim-online/wire.md). Every datagram between two games' transports, and between a transport and the hub, starts
// with this header. Nothing here opens a socket, keeps a roster or reads the game.
#ifndef COOP_WIRE_H
#define COOP_WIRE_H

#include <stddef.h>
#include <stdint.h>

enum {
    COOP_WIRE_VERSION = 1,
    COOP_WIRE_HEADER = 16,          // bytes of header at the start of every datagram
    COOP_WIRE_PARTS_MAX = 16,       // a message is split into at most this many datagrams
    COOP_WIRE_MESSAGE_MAX = 4096,   // the longest message that is split and joined
    COOP_WIRE_JOIN_SLOTS = 4,       // messages one sender may have partly arrived at once
};

// What a datagram carries. The hub tells CONTROL from the rest and otherwise forwards without reading further.
enum {
    COOP_WIRE_CONTROL = 1,   // between a peer and the hub: joining, leaving, the roster
    COOP_WIRE_CARRIER = 2,   // one of the game's own packets, for one peer
    COOP_WIRE_STATE = 3,     // a message of the co-op adapter
    COOP_WIRE_LINK = 4,      // key setup between two peers
};

// Bytes on the wire, little-endian: version 0-1, kind 2, flags 3, src 4, dst 5, generation 6-7, sequence 8-11,
// split_id 12-13, part 14, parts 15.
typedef struct {
    uint16_t version;      // COOP_WIRE_VERSION
    uint8_t kind;          // COOP_WIRE_CONTROL .. COOP_WIRE_LINK
    uint8_t flags;         // low 4 bits: the room key number of a datagram to all (0: none); the rest 0
    uint8_t src, dst;      // peer ids; dst 0: every other member
    uint16_t generation;   // the room's session generation
    uint32_t sequence;     // counts the sender's datagrams
    uint16_t split_id;     // the same in every part of one message
    uint8_t part, parts;   // this is part `part` (from 0) of `parts`; a message in one datagram has 0 of 1
} CoopWireHeader;

// Writes h as the 16 header bytes. 0, with out untouched, when h is not a header this version sends: another version,
// an unknown kind, flags above the low 4 bits, parts 0 or above COOP_WIRE_PARTS_MAX, or part not below parts.
int coop_wire_put(const CoopWireHeader *h, uint8_t out[COOP_WIRE_HEADER]);

// Reads a received datagram: its header into *h, and where its payload starts and how long it is. 0, with nothing
// written, when the datagram is shorter than a header or coop_wire_put would have refused the header.
int coop_wire_get(const uint8_t *datagram, size_t size, CoopWireHeader *h, const uint8_t **payload, size_t *payload_size);

// One datagram of a message being sent. Returning 0 stops the split.
typedef int (*CoopWireEmit)(void *context, const uint8_t *datagram, size_t size);

// Sends a message as datagrams of at most `budget` bytes, header included: one when it fits, otherwise equal parts
// with a shorter last one. Each datagram gets h's fields with its own part and parts, and sequence h->sequence plus
// its part number, so the sender's next free sequence is h->sequence plus the return value. h->part and h->parts are
// not read. Returns the number of datagrams emitted; 0, with none emitted, when the message is longer than
// COOP_WIRE_MESSAGE_MAX, the budget leaves no room for payload or would need more than COOP_WIRE_PARTS_MAX parts, or
// the header is refused; and 0 when emit stopped it (the receiver then never completes that message).
unsigned coop_wire_split(const CoopWireHeader *h, const uint8_t *message, size_t size, size_t budget, CoopWireEmit emit,
                         void *context);

// Joins one sender's split messages. One per remote peer, zeroed before first use. A receiver keeps it by the link the
// datagram arrived on, so parts of different senders never meet.
typedef struct {
    struct {
        uint8_t used, kind, parts, last_at_end;
        uint16_t split_id, generation;
        uint16_t stride;      // the size of every part but the last; 0 until one of them arrived
        uint16_t last_size;   // valid once the last part arrived
        uint32_t have;        // bit per part that arrived
        uint32_t age;         // value of `clock` when the slot's message began
        uint8_t data[COOP_WIRE_MESSAGE_MAX];
    } slot[COOP_WIRE_JOIN_SLOTS];
    uint32_t clock;
} CoopWireJoin;

// Takes one received datagram's header and payload (from coop_wire_get). Returns
//    1  a whole message: *message and *size are set. For a message that came in one datagram they are the payload
//       itself; for a joined one they point into j and hold until the next call with the same j.
//    0  kept or ignored, nothing to deliver yet: a part of a message still incomplete, or a part that already arrived.
//   -1  refused, nothing kept: a part whose size contradicts the parts before it (every part but the last has one
//       size, no part is empty, the last is not longer than the others) or a message longer than COOP_WIRE_MESSAGE_MAX.
//       The message it belonged to is dropped.
// Parts may arrive in any order. A message's parts share split_id, kind, generation and parts; a part that differs in
// one of those begins a new message. When every slot holds an incomplete message, a new one replaces the oldest: a
// lost part costs that message, never memory.
int coop_wire_join(CoopWireJoin *j, const CoopWireHeader *h, const uint8_t *payload, size_t payload_size,
                   const uint8_t **message, size_t *size);

#endif
