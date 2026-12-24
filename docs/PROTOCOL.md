# Tank Duel P2P — protocol and consistency specification

This document describes the on-the-wire protocol, the turn state machine, the
validation order, the map handshake, and the read-only spectator feed. It
matches version `TANKDUEL/2` implemented in `src/protocol.c`, `src/net.c`,
`src/spectator.c`, and `src/main.c`.

## 1. Design goals and non-goals

Goals:

- one program per player, with no central server or coordinator;
- every peer keeps a complete local copy of the game state;
- only the player whose turn it is may propose an action;
- every other peer checks the action before applying it;
- all honest peers reach the same state, and any difference is detected and
  reported rather than hidden;
- the same application protocol works over TCP and UDP;
- 2 to 4 players, so the multi-peer extension is met by adding real players.
- spectators can receive validated full-state snapshots without joining the
  turn order or the player ACK quorum.

Non-goals (deliberate, for the course's security analysis): authentication,
confidentiality, integrity against an active attacker, NAT traversal, and
recovery after a peer disconnects. The protocol is plain ASCII so Wireshark can
show every message.

## 2. Messages

Every message is one ASCII line terminated by `\n`. A line is at most 511
characters plus the terminator (`PROTO_LINE_MAX = 512`). Fields are separated
by single spaces. The parser rejects missing, extra, unknown, or out-of-range
fields and never accepts a partial match.

| Message | Format | Sender | Meaning |
|---|---|---|---|
| `HELLO` | `HELLO TANKDUEL/2 <id> <nplayers> <game_id> <map_id>` | both ends of a TCP connection | identifies the sender and checks the shared game/map configuration |
| `ACTION` | `ACTION <game_id> <turn> <player> <ACTION> <prev_hash>` | active player to every peer | proposes the action for sequence number `turn` |
| `ACK` | `ACK <game_id> <turn> <post_hash>` | each receiver to the active player | confirms that the action was applied and reports the resulting hash |
| `REJECT` | `REJECT <game_id> <turn> <player> <reason>` | receiver to the sender | refuses an action; includes a machine-readable reason |
| `BYE` | `BYE <game_id>` | leaving player to every peer | voluntary departure |
| `STATE` | `STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <20 tank fields>` | game peer to read-only spectator, TCP only | complete deterministic snapshot for the viewer |

Field rules:

- `<id>`, `<player>`: decimal player ids; `0 <= id < nplayers <= 4`.
- `<nplayers>`: decimal, `2..4`; `<game_id>`: unsigned 32-bit decimal.
- `<map_id>`: `1` classic, `2` crossroads, `3` fortress, or `4` seeded random.
  For `random`, the shared `game_id` is the seed, so each peer constructs the
  same wall layout.
- `<turn>`: unsigned 32-bit decimal. It is the **0-based sequence number of
  the action**, equal to the number of actions already applied. The first
  action has `turn 0`.
- `<ACTION>`: exactly one of `ROT_L`, `ROT_R`, `MOVE`, `FIRE`.
- `<prev_hash>`, `<post_hash>`: exactly 16 lowercase hexadecimal digits
  (64-bit value, leading zeros kept). Uppercase, short, long, or `0x`-prefixed
  values are malformed.
- `<reason>`: one token without spaces. Reasons emitted by this version:
  `not_your_turn`, `wrong_sequence`, `game_over`, `sender_mismatch`,
  `hash_mismatch`, `bad_player`, `dead_player`, `bad_action`, `blocked`.

The parser (`proto_parse`) classifies malformed lines separately from valid
messages. A malformed line is logged as `[warn] malformed message ... ignored`
and has no effect on the game state.

### Example exchange

Two players, game 101, at the start of the game:

```text
HELLO TANKDUEL/2 0 2 101 1       (P0 -> P1, TCP only)
HELLO TANKDUEL/2 1 2 101 1       (P1 -> P0, TCP only)
ACTION 101 0 0 MOVE 870b3166982dc989
ACK 101 0 755b12b3728bd870
ACTION 101 1 1 ROT_R 755b12b3728bd870
ACK 101 1 af0ee0c58bb19ad9
```

`turn 0` is P0's first action; `prev_hash` is the hash of the initial state;
the ACK carries the hash after applying it. The sender's own log line for the
same action is:

```text
[send] P0 turn 0 MOVE | prev 870b3166982dc989 -> post 755b12b3728bd870
```

## 3. Transport behaviour

### 3.1 TCP

- Each peer binds its own `--port` (`SO_REUSEADDR`, `listen`).
- To avoid two connections per pair without a leader, the peer with the
  **lower id connects** to every higher id, and the peer with the **higher id
  accepts** from every lower id. For `N` players this gives the complete graph
  with `N(N-1)/2` connections and no duplicate.
- The outgoing side sends `HELLO` immediately after `connect`; the accepting
  side reads it, checks the id is one of its configured peers and not already
  connected, checks `nplayers` and `game_id`, then sends its own `HELLO`. The
  outgoing side also verifies the reply. A timeout (15 s connect/read, 20 s
  accept) or mismatch aborts startup with an error.
- After setup, messages are newline-framed on each connection. Receive buffers
  are per peer; a partial line is kept until `\n` arrives. A short read, EOF, or
  a line longer than the buffer limit is fatal.
- Message delivery is not acknowledged by TCP at the application level: TCP
  already retransmits. Application-level `ACK` messages are still used because
  they confirm that the peer *applied* the action and agreed on the new hash.

### 3.2 UDP

- Each peer binds one UDP socket to its `--port` and may send to every peer.
- A datagram contains exactly one message line. An empty or oversized datagram,
  or one from an address/port that is not in the configured `--peer` list, is
  ignored (unknown sources are not answered).
- Sender identification is the configured peer whose `(IP, port)` equals the
  datagram source. That source id is used for all checks, so a datagram cannot
  claim another player through the `player` field.
- UDP provides no delivery, ordering, or duplicate suppression. The application
  supplies them:
  - the active peer sends `ACTION` to every non-acknowledged peer immediately,
    then **retransmits every 300 ms** to peers that have not ACKed;
  - the whole wait has a **30 s** deadline (`ACK_TIMEOUT_MS`);
  - each receiver keeps the last applied action (`turn`, `sender`, `action`,
    `prev_hash`, `post_hash`). If an identical copy arrives because the ACK was
    lost, the receiver does not apply it again; it re-sends
    `ACK <game> <turn> <post_hash>` if the cached post-hash still equals the
    current hash;
  - an old or altered message that is not an exact duplicate is rejected as
    `wrong_sequence`;
  - if the cached post-hash no longer matches the current state, the duplicate
    is rejected with `wrong_sequence` instead of confirming a stale hash.

TCP mode also stores the last applied action, but duplicates are not expected
on a reliable stream.

### 3.3 Map agreement

All players launch with the same `--map` choice. TCP validates `map_id` as part
of the `HELLO` handshake and refuses a mismatched map before play begins. UDP
has no connection handshake; its first `ACTION` carries the initial-state
hash, so a map mismatch is rejected as `hash_mismatch` before either replica
continues. Random maps are deterministic from `game_id`, not independently
random on each peer.

### 3.4 Read-only spectator feed

An optional `--spectator-port` opens a separate TCP listener on one player's
process. A viewer runs `--spectate HOST:PORT`. Each `STATE` line contains the
game/map IDs, turn metadata, state hash, and fixed-position tank records
(`x y direction hp alive` for each of four slots). The board is reconstructed
from `map_id`; the viewer recomputes and checks the hash before rendering.

The host sends an initial snapshot and a new snapshot after each applied action.
Observers never send `ACTION`, `ACK`, or `REJECT`, and do not count toward the
2–4 player limit or ACK quorum. This feed is TCP even when the match uses UDP;
it is a passive display channel, not a game authority. Like the game protocol,
it is unauthenticated and should only be exposed on a trusted network.

## 4. Turn state machine

All peers start from `game_init_map(nplayers, game_id, map_id)`: `turn = 0`,
`current = 0`, the selected deterministic board, and fixed spawn positions.
Player 0 acts first. There is no separate start message: the configuration
and deterministic initial state are enough.

```text
                 +---------------------------+
                 |       WAIT_REMOTE         |
                 |  (not my turn: poll line) |
                 +-------------+-------------+
                               | ACTION for current turn, valid
                               v
                      apply, send ACK, render
                               |
              +----------------+-----------------+
              |                                  |
              | current is me                    | current is other
              v                                  v
       +-------------+                    +-------------+
       | LOCAL_INPUT |                    | WAIT_REMOTE |
       | read command|                    +-------------+
       +------+------+
              | legal action
              v
       apply locally, broadcast ACTION
       +-------------------------------+
       | WAIT_ACKS (30 s deadline)     |
       | UDP: retry every 300 ms       |
       +---------------+---------------+
                       | ACK from every peer, same post-hash
                       v
               [state] log, render
                       |
                       v
           next player: me -> LOCAL_INPUT
                        other -> WAIT_REMOTE
```

Rules for the two waiting states:

- **WAIT_REMOTE** (`wait_for_remote_turn`): accepts an `ACTION` only from the
  player whose turn it is. After applying one action it returns to the main
  loop, which re-evaluates `game.current`: the peer either reads its own
  command or keeps waiting. This return matters when the applied action makes
  it this peer's turn.
- **WAIT_ACKS** (`wait_for_acks`): the local action has already been applied
  and broadcast. Only `ACK`/`REJECT`/`BYE` for this exchange are meaningful.
  Any `ACTION` that arrives now is answered with `REJECT`
  (`not_your_turn`, or `wrong_sequence`/`game_over` as appropriate) and is not
  applied, so the next player cannot advance the state before the active
  peer's ACKs are complete. Stale `ACK`/`REJECT` for another turn are ignored.
- An ACK is counted only once per peer, and only for the current `game_id` and
  `turn`. An ACK with a different `post_hash` immediately produces
  `[DIVERGENCE]` and ends the game.
- A `REJECT` for the current exchange ends the game with an error: honest peers
  must not continue past a disagreement.
- `BYE`, EOF, a socket error, or the 30 s timeout ends the game with a local
  error and an exit status of 1.

## 5. Validation order on an incoming ACTION

`process_incoming_action` checks in this order and stops at the first failure:

1. **Game id** — an action for another game is dropped silently (no REJECT).
2. **Sender identity** — `player` must equal the sender id derived from the
   TCP connection or the UDP source address. Otherwise `REJECT
   sender_mismatch`; this is logged as `[security]`.
3. **Duplicate cache** — if `turn`, `sender`, `action`, and `prev_hash` all
   equal the last applied action:
   - if the game is exactly one action ahead and the current hash equals the
     cached `post_hash`, re-send the ACK and return (this is a lost-ACK retry);
   - otherwise `REJECT wrong_sequence`.
4. **Game over** — no action is accepted after `finished = 1`;
   `REJECT game_over`.
5. **Sequence** — `turn` must equal the local `game.turn`; otherwise `REJECT
   wrong_sequence` (logged with the expected value).
6. **Previous hash** — `prev_hash` must equal the local current hash. Otherwise
   this peer sends `REJECT hash_mismatch`, logs `[DIVERGENCE] with both
   values, and terminates with an error.
7. **Deterministic rules** (`game_validate`): not over, sequence matches,
   player id in range, `player == current`, tank alive, action in range, and
   for `MOVE` the destination is neither a wall nor occupied by a living tank.
   Failure produces `REJECT <reason>` and no state change. (The local active
   peer also runs this check before broadcasting, so an honest sender never
   emits an illegal action.)
8. **Apply and acknowledge** — `game_apply` advances the state, the peer saves
   the last-applied record, computes `post_hash = game_hash(game)`, sends
   `ACK <game> <turn> <post_hash>` to the sender, logs the action and state,
   and redraws the board.

The active peer performs the same local rule check before applying its own
action. It trusts its own state, then requires every peer's ACK to contain the
same `post_hash`.

## 6. Game state, hashing, and divergence detection

`GameState` contains the player count, game id, selected map id, `turn`, `current`, `finished`,
`winner`, one `Tank` record per slot (x, y, direction, hp, alive), and the
11 × 11 board. The rules in `src/game.c` are pure and deterministic: the same
state and action always give the same next state on every peer.

`game_hash` is a 64-bit FNV-1a-style hash (offset basis
`1469598103934665603`, prime `1099511628211`) over a fixed byte stream:

1. the tag `0x54414e4b` (`"TANK"`), `nplayers`, `game_id`, `turn`, `current`,
   `finished`, `winner + 1`;
2. for all four tank slots (including unused slots): `x + 1`, `y + 1`, `dir`,
   `hp`, `alive`;
3. every board cell in row-major order.

The numeric `map_id` is negotiated in TCP `HELLO`; the resulting board cells
are included in the state hash. For UDP, the first action's `prev_hash`
therefore detects a different map before that action can be applied.

Multi-byte fields are fed most-significant byte first. The result is printed
as 16 lowercase hex digits. It is a consistency checksum, **not** a
cryptographic hash: it detects accidental or implementation divergence, and it
lets a passive/active attacker verify a guessed state, but it gives no
authenticity.

How divergence becomes visible:

- **Receiver side:** an action whose `prev_hash` differs from the receiver's
  current hash triggers `[DIVERGENCE]` and `REJECT hash_mismatch`. A rule
  violation triggers `REJECT <reason>`.
- **Sender side:** after broadcasting, the active peer compares each ACK's
  `post_hash` with its own. A different value triggers `[DIVERGENCE]`; a
  `REJECT` from any peer stops the game. The sender never ignores a
  disagreement and never accepts a partial set of ACKs.
- **Duplicate/replay:** an exact retry is re-ACKed only while the cached state
  still matches; stale turns and altered retries are rejected, so a replayed
  packet cannot move twice or erase a later state.
- **Stopping:** on any of these errors the peer prints the local state hash,
  exits with status 1, and does not send further actions. Other peers learn of
  the problem through the REJECT, a missing ACK/timeout, or a closed
  connection. The software does not attempt rollback or resynchronisation;
  that is outside the brief and would need a separate agreement protocol.

## 7. Message-size and parsing safety

- All lines are built with bounded `snprintf`-style formatting into a 512-byte
  buffer and rejected if truncated.
- TCP input is accumulated per connection with a bounded buffer; an incomplete
  line larger than the limit is a fatal protocol error.
- UDP input is read into a 2048-byte buffer; datagrams that are not exactly
  one valid bounded line are ignored.
- IDs, sizes, and counts parsed from text are range-checked before use.
- `SIGPIPE` is ignored so a closed TCP peer produces an error return rather
  than killing the process silently.

## 8. Security limitations

The protocol is intentionally unauthenticated. Consequences, covered as lab
scenarios in `docs/RAPPORT.md`:

| Property | Current behaviour | Risk |
|---|---|---|
| Confidentiality | plaintext ASCII on the wire | anyone on the path reads all moves and can rebuild the board |
| Sender authentication | TCP connection mapping or UDP source address/port | spoofing or on-path injection can impersonate the active player |
| Message integrity | only a non-keyed checksum of state in `prev_hash`; no MAC | an attacker who knows the state can forge a self-consistent action |
| Replay protection | turn number + previous-hash chain + last-action cache | stops simple replays of old packets, but does not stop a fresh forged action for the current turn |
| Availability | any disconnect, REJECT, timeout, or bad packet stops the game | trivial denial of service |
| Key management | none | any fix based on HMAC/signatures needs a pre-shared key or public keys |

Practical mitigations for a production version: authenticate every message
with HMAC-SHA256 using a pre-shared key (or sign actions with per-player keys),
derive session keys with a nonce-based handshake, use TLS for TCP and DTLS for
UDP (or a Noise-style protocol), include the full previous message hash or a
per-turn nonce in the authenticated data, and define a leaderless recovery
rule for disconnects. Even with those, a fully peer-to-peer game without a
trusted setup still needs a decision on who owns player identities.
