# Tank Duel P2P

A turn-based 2D tank battle for Linux, written in C11, with **no central server**.
Every peer keeps the full game state locally, broadcasts its action when it is
that peer's turn, and verifies every action it receives before applying it.

The same program supports:

- **TCP** and **UDP** transports;
- **2 to 4 players** (free-for-all, last tank alive wins);
- a color ncurses HUD with a larger coordinate-labelled 2D arena, turn/status
  panels, health bars, and battle log (plus a plain ASCII fallback);
- three designed maps and a seeded random arena;
- read-only spectators over a separate TCP state feed;
- automatic unit tests and local multi-process integration tests.

This project was built for the *Projet Réseaux 2026–2027 — Jeu en réseau pair à
pair* brief. The French report is in [`docs/RAPPORT.md`](docs/RAPPORT.md).

> **Academic note:** two binômes may not choose the same game. Confirm “Tank
> battle” on the shared spreadsheet linked in the brief before submitting.

## Quick start

Requirements: Linux/WSL, a C11 compiler (`gcc` or `cc`), `make`,
`libncurses-dev`, and Python 3 for the integration tests.

On Ubuntu/WSL:

```bash
sudo apt update
sudo apt install -y build-essential libncurses-dev python3
```

```bash
make                 # builds ./tank_battle
make test            # unit checks for rules, maps, hashing, and protocol
make integration     # real TCP/UDP players, maps, and spectator feed
make check           # unit + integration
```

### Two players on one machine (TCP)

Open two terminals in the repository root.

```bash
# Terminal 1 — peer 0
./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
              --map crossroads --peer 1=127.0.0.1:5001

# Terminal 2 — peer 1
./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
              --map crossroads --peer 0=127.0.0.1:5000
```

### Two players on one machine (UDP)

```bash
# Terminal 1 — peer 0
./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
              --map random --peer 1=127.0.0.1:6001

# Terminal 2 — peer 1
./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
              --map random --peer 0=127.0.0.1:6000
```

### Maps

Pass the same `--map` value to every player:

| Option | Arena |
|---|---|
| `classic` | Original symmetric maze |
| `crossroads` | Four lanes and a central choke point |
| `fortress` | Open flanks with paired cover |
| `random` | Symmetric obstacle layout generated from the shared `--game` ID |

`classic` is the default. To generate another random layout, change `--game` on
**all** peers while keeping `--map random`. TCP peers reject a mismatched map
during HELLO; UDP peers detect it through the first action's state hash.

### Read-only spectators

One player can host a separate spectator feed. It does not add a player, take
turns, or send ACKs. Start an observer and point it at the chosen host's
spectator port; the observer retries the connection while the players start.

```bash
# Terminal 3 — observer; use the host's LAN address on another PC
./tank_battle --spectate 127.0.0.1:5102

# Add this to peer 0's usual launch command
--spectator-port 5102
```

The feed uses read-only TCP state snapshots even when gameplay uses UDP. For a
local showcase, run peer 0 with `--spectator-port 5102`, then the command above.

### Four players on one machine (TCP)

```bash
./tank_battle --proto tcp --id 0 --players 4 --game 202 --port 7000 \
  --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002 --peer 3=127.0.0.1:7003

./tank_battle --proto tcp --id 1 --players 4 --game 202 --port 7001 \
  --peer 0=127.0.0.1:7000 --peer 2=127.0.0.1:7002 --peer 3=127.0.0.1:7003

./tank_battle --proto tcp --id 2 --players 4 --game 202 --port 7002 \
  --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 --peer 3=127.0.0.1:7003

./tank_battle --proto tcp --id 3 --players 4 --game 202 --port 7003 \
  --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002
```

### Across several machines

Use the same commands, replacing `127.0.0.1` with the LAN IP of each machine and
keeping the same port numbers. Every peer must:

1. use a unique `--id` in `0..N-1`;
2. use the same `--players`, `--game`, and `--proto`;
3. list **every other peer** once with `--peer ID=HOST:PORT`;
4. have its own `--port` reachable through the firewall; open the optional
   spectator port on its host as well.

No peer is the server: lower ids open TCP connections to higher ids, and higher
ids accept them. For UDP, every peer simply sends datagrams to the UDP ports
given in `--peer`.

## Controls and rules

With ncurses, press `W`/Up to move, `A`/Left or `D`/Right to rotate, `Space` to
fire, and `Q` to quit. You can also type a full command and press Enter. With
`--plain-ui`, use the commands below:

| Key | Action | Effect |
|---|---|---|
| `l` / `left` / `a` | `ROT_L` | rotate 90° counter-clockwise |
| `r` / `right` / `d` | `ROT_R` | rotate 90° clockwise |
| `m` / `move` / `w` | `MOVE` | move one cell forward; walls and tanks block |
| `f` / `fire` | `FIRE` | hit the first tank in the firing line, 1 damage |
| `s` / `state` | — | redraw the board |
| `h` / `help` | — | show commands |
| `q` / `quit` | `BYE` | leave the game |

- Board: 11×11 coordinate-labelled tiles, solid border, map-specific cover.
- Tanks start with 2 HP at fixed corners: P0 `(1,1)`, P1 `(9,9)`, P2 `(9,1)`,
  P3 `(1,9)`.
- A shot travels cell by cell until it hits a wall/border or the first living
  tank. The shot stops at that tank.
- A tank that reaches 0 HP is eliminated and skipped in the turn order.
- The last living tank wins. A game has at most 4 players; observers join
  separately without changing the player count.

## Project layout

| Path | Purpose |
|---|---|
| `src/game.c`, `src/game.h` | deterministic rules, four map modes, state hash, board rendering |
| `src/protocol.c`, `src/protocol.h` | line-based message formats and strict parser |
| `src/net.c`, `src/net.h` | TCP topology/handshake and UDP datagram transport |
| `src/spectator.c`, `src/spectator.h` | read-only TCP spectator snapshots |
| `src/ui.c`, `src/ui.h` | ncurses HUD and plain-terminal input/logging |
| `src/main.c` | command line, turn loop, validation, ACK handling, divergence checks |
| `tests/test_game.c` | unit tests compiled by `make test` |
| `tests/integration.py` | real multi-process TCP/UDP tests |
| `docs/PROTOCOL.md` | protocol and consistency specification |
| `docs/RAPPORT.md` | French report with real test data, capture procedure, and attack scenarios (add your names and screenshots) |
| `Makefile` | automatic build/test targets |
| `Readme.txt` | plain-text build and launch instructions required by the brief |

## Protocol at a glance

All messages are single ASCII lines ending in `\n` (maximum 512 bytes).

```text
HELLO TANKDUEL/2 <id> <nplayers> <game_id> <map_id>
ACTION <game_id> <turn> <player> <ROT_L|ROT_R|MOVE|FIRE> <prev_hash_hex>
ACK <game_id> <turn> <post_hash_hex>
REJECT <game_id> <turn> <player> <reason>
BYE <game_id>
STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <tank snapshots...>
```

Example from the automated two-player game:

```text
ACTION 101 0 0 MOVE 870b3166982dc989
ACK 101 0 755b12b3728bd870
```

- `turn` is a 0-based sequence number: it is the number of actions already
  applied.
- `player` must equal the authenticated sender: the TCP connection id, or the
  UDP source address/port mapped to a configured peer.
- `prev_hash` must equal the receiver's current state hash before applying.
- `ACK` carries the sender's new state hash; the active peer compares it with
  its own. A mismatch is reported as `[DIVERGENCE]` and stops the game.
- UDP retransmits every 300 ms until all peers ACK, and receivers cache the last
  applied action so a lost ACK does not cause a duplicate move.
- Any rule failure (`not_your_turn`, `wrong_sequence`, `blocked`, `game_over`,
  `sender_mismatch`, `hash_mismatch`, …) produces `REJECT` and is not applied.

See [`docs/PROTOCOL.md`](docs/PROTOCOL.md) for the full state machine.

## Tests and verification

The current unit-test run passed **all 286 checks**. `make integration` runs
real local peers and covers full TCP/UDP games, multi-player convergence on
different maps, and a matching read-only spectator snapshot. Run the complete
suite after building:

```bash
make check
```

The integration script requires no root and no Python packages. Override its
ports if needed:

```bash
TANK_TEST_PORT_BASE=48000 make integration
```

## Wireshark

Because the protocol is deliberately readable ASCII, Wireshark shows the whole
exchange in the packet bytes pane. Capture on loopback while playing:

```bash
# TCP (one terminal)
sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" -w captures/tcp-demo.pcapng

# UDP (another run)
sudo tshark -i lo -f "udp port 6000 or udp port 6001" -w captures/udp-demo.pcapng
```

Useful display filters:

```text
tcp.port == 5000 || tcp.port == 5001
udp.port == 6000 || udp.port == 6001
tcp.flags.syn == 1 || tcp.flags.fin == 1 || tcp.flags.reset == 1
frame contains "ACTION"
frame contains "ACK"
frame contains "STATE"
```

For TCP, follow one connection (`Analyze → Follow → TCP Stream`) to see the
`HELLO`, `ACTION`, `ACK`, and optional `REJECT` lines. For UDP, each datagram is
one complete message; use `Decode As… → UDP` or simply inspect “Data” in the
packet bytes pane. `docs/RAPPORT.md` explains what to record and how to analyse
the capture.

## Security scope

The game implements the brief's trust model at the **application** level:
deterministic rule checks, sender checks, turn-order checks, hash-chain
consistency, and replay/duplicate handling. It intentionally has **no
authentication, encryption, or message authentication code**, so the Wireshark
analysis can study real vulnerabilities. In particular:

- a passive observer can read every action and reconstruct the full board;
- UDP source addresses can be spoofed on a suitable network;
- a man-in-the-middle can alter or inject messages, or reset TCP sessions.

These are discussed, with detailed exploitation scenarios and mitigations, in
[`docs/RAPPORT.md`](docs/RAPPORT.md). Do not use this program on untrusted
networks as a secure game.

## Authors

- _[Binôme member 1 — name, student number]_
- _[Binôme member 2 — name, student number]_

Course: Réseaux — Projet 2026–2027.
