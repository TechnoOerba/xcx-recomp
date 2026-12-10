# The co-op datagram

Every datagram that co-op sends, between two games or between a game and the hub, starts with the same 16-byte
header. This page is for whoever writes a transport backend, the hub or a tool that reads captures. The code is
`runtime/coop_wire.c` (`coop_wire.h`); the plan it belongs to is issue #396.

The header and the split are all that exists so far. Nothing sends a datagram yet: the hub, the transport and its
backends come in later pull requests and get their own sections here.

## The header

Little-endian.

| Bytes | Field | Meaning |
|---|---|---|
| 0-1 | version | `COOP_WIRE_VERSION`, 1. A datagram of another version is dropped |
| 2 | kind | 1 `CONTROL` (between a peer and the hub), 2 `CARRIER` (one of the game's own packets), 3 `STATE` (a message of the co-op adapter), 4 `LINK` (key setup between two peers). Other values are dropped |
| 3 | flags | low 4 bits: the room key number of a datagram to all, 0 for none; the high 4 bits are 0 |
| 4 | src | the sender's peer id |
| 5 | dst | the receiver's peer id; 0 is every other member |
| 6-7 | generation | the room's session generation |
| 8-11 | sequence | counts the sender's datagrams |
| 12-13 | split id | the same in every part of one message |
| 14 | part | which part this is, from 0 |
| 15 | parts | how many parts the message has, 1 to 16 |

`coop_wire_put` writes a header and `coop_wire_get` reads a datagram. Both refuse the same headers (another version,
an unknown kind, high flag bits, no parts or more than 16, a part number past the last), so a header that was read can
always be written again.

The codec doesn't judge `src`, `dst` or the generation. Who may send what to whom is the hub's rule and, between two
games, the receiving transport's: the header travels outside a pair's encryption, so a receiver takes the sender from
the link a datagram arrived on, never from `src`.

## Splitting

The game fills each of its packets to the capacity its network backend states, 1,400 bytes today, and the fullest size
class is the most common one. About 1,200 bytes cross any internet path in one piece. So a transport with a 1,200-byte
budget sends a quarter to a half of the game's packets as two datagrams.

`coop_wire_split(header, message, size, budget, emit, context)` sends a message as datagrams of at most `budget` bytes,
header included:

- A message that fits goes as one datagram, part 0 of 1.
- A longer one goes as equal parts with a shorter last one, at most 16, each with the full header: the same split id,
  its part number, and a sequence that counts up from the caller's by one per datagram.
- A message longer than 4,096 bytes (`COOP_WIRE_MESSAGE_MAX`), or one that would need more than 16 parts at that budget,
  is refused whole: nothing is sent.

The sender picks a new split id for each message it splits, counting up.

## Joining

A receiver keeps one `CoopWireJoin` per remote peer and hands it every datagram from that peer's link
(`coop_wire_join`). A message that came in one datagram is returned as it is. Parts are kept until the last one is
there, in any order of arrival; a part that arrives twice is ignored.

- **A lost part costs its message, nothing else.** A joiner holds four unfinished messages. A fifth replaces the
  oldest. The game's packets have their own acknowledgements and resends, so the transport doesn't resend parts.
- **A part of a different message.** Parts belong together when split id, kind, generation and part count match; a
  part that differs in one begins another message.
- **Parts no sender of this code makes** are refused and their message dropped: an empty part, two different sizes
  among the parts in front of the last, a last part longer than the others, parts that add up to more than 4,096 bytes.

## Testing

`python tests/coop_wire_test.py` builds `tests/coop_wire_check.c` with `runtime/coop_wire.c` at `-O0` and `-O2` and
runs it: the header's bytes, every refusal, splits at budgets from 17 bytes to roomy, and joins in order, reversed,
repeated, with a part lost, with more unfinished messages than slots and with two senders using one split id. It needs
no game files and runs in the PR checks on Linux and Windows.
