TANK DUEL P2P
=============

Turn-based 2D tank battle for Linux, written in C11, with no central server.
Each player runs the same program. A peer acts as both server and client: it
accepts connections or datagrams from some peers, connects or sends to the
others, keeps its own local game state, broadcasts its action when it is its
turn, and checks every action received from another peer.

The program supports TCP and UDP, 2 to 4 players, a color ncurses terminal HUD,
four map modes, read-only spectators, unit tests, and multi-process integration
tests.

IMPORTANT - BEFORE SUBMITTING
-----------------------------
Two binomes may not choose the same game. Check the shared spreadsheet linked
in the course brief and confirm that "Tank battle" is reserved for your pair.

Replace the author placeholders in README.md and docs/RAPPORT.md with your real
names and student numbers. Add your own screenshots of the game, tests and
Wireshark captures before submitting the report.

1. REQUIREMENTS
---------------
- Linux/WSL
- A C11 compiler (gcc or cc), make, and libncurses development headers
- Python 3 for the integration tests (standard library only)
- tshark/Wireshark only for the network capture part of the report

Install the build tools and ncurses on Ubuntu/WSL:

    sudo apt update
    sudo apt install -y build-essential libncurses-dev python3

2. BUILD AND TEST
-----------------
Run these commands from the project root:

    make                 Build ./tank_battle
    make test            Run the unit tests (rules, maps, hashing, protocol)
    make integration     Spawn TCP/UDP players and a read-only spectator
    make check           Run unit tests and integration tests
    make clean           Remove build outputs

The current unit-test run produced:

    make test             All 286 unit checks passed.

Run make integration (or make check) on your WSL/Linux machine to verify the
current TCP, UDP, multi-map, and spectator paths before reporting results.

If the default test ports are busy, choose another base port:

    TANK_TEST_PORT_BASE=48000 make integration

3. COMMAND LINE
---------------
    ./tank_battle --proto tcp|udp --id ID --players N --port PORT \
                  --peer ID=HOST:PORT [--peer ...] \
                  [--game ID] [--map MAP] [--spectator-port PORT]
    ./tank_battle --spectate HOST:PORT

  --proto tcp|udp     Transport protocol (required)
  --id ID             Local player id, from 0 to N-1 (required)
  --players N         Number of players, 2 to 4 (default 2)
  --port PORT         Local listening port, TCP and UDP (required)
  --peer ID=HOST:PORT Another peer's id, address and listening port.
                      Repeat once for every other peer.
  --game ID           Numeric game identifier (default 1)
  --map MAP           classic, crossroads, fortress, or random (default classic)
  --spectator-port N  Optional read-only TCP observer feed on this peer
  --spectate HOST:PORT  Join the read-only spectator view
  --plain-ui          Use the basic ASCII interface instead of ncurses

  --help              Show this help

Every peer must use the same --proto, --players, --game, --map, and the same port
numbers for the same peer ids. No peer is a server: with TCP, lower player ids
connect to higher ids and higher ids accept those connections. With UDP, every
peer sends datagrams directly to the UDP port of each other peer.

4. MAPS
-------
All players must choose the same map:

    --map classic       Original maze (default)
    --map crossroads    Central choke points with four lanes
    --map fortress      Open flanks and paired cover
    --map random        Symmetric random obstacles, seeded by --game

For a new random layout, change the --game number on every peer. The seed makes
the board reproducible and the initial state hash identical on every machine.

5. PLAY A TWO-PLAYER GAME ON ONE MACHINE
----------------------------------------
Open two terminals in the project root.

TCP, game 101:

    Terminal 1 (peer 0):
    ./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
                  --peer 1=127.0.0.1:5001

    Terminal 2 (peer 1):
    ./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
                  --peer 0=127.0.0.1:5000

UDP, game 101:

    Terminal 1 (peer 0):
    ./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
                  --peer 1=127.0.0.1:6001

    Terminal 2 (peer 1):
    ./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
                  --peer 0=127.0.0.1:6000

Start both terminals. Each peer displays the same board and state hash. Player
0 acts first. In ncurses, use W/Up, A/Left, D/Right, Space, or Q; full commands
can also be typed and submitted with Enter. Use --plain-ui for the text view.

6. CONTROLS AND RULES
---------------------
In the ncurses interface, press W/Up to move, A/Left or D/Right to rotate,
Space to fire, and Q to quit. You may also enter a full command and press Enter.
The --plain-ui mode uses the text commands below.

    l / left / a  ROT_L   Rotate 90 degrees counter-clockwise
    r / right / d ROT_R   Rotate 90 degrees clockwise
    m / move / w  MOVE    Move one cell forward
    f / fire      FIRE    Shoot in the current direction
    s / state             Redraw the board
    h / help              Show commands
    q / quit              Send BYE and leave

- Board: 11 x 11 coordinate-labelled cells with a solid border and map-specific
  cover.
- A tank has 2 HP. Each player starts in a corner:
    P0 at (1,1) facing east,  P1 at (9,9) facing west,
    P2 at (9,1) facing south, P3 at (1,9) facing north.
- ROT_L and ROT_R always change direction in place.
- MOVE is refused if the next cell is a wall or another living tank.
- FIRE travels in a straight line until it reaches a wall/border or the first
  living tank. That tank loses 1 HP and the shot stops. No friendly fire rule
  is needed because there are no teams.
- A tank at 0 HP is eliminated and skipped in the turn order.
- The last living tank wins. If no tank is alive, the game is a draw.

7. PLAY WITH THREE OR FOUR PLAYERS
----------------------------------
Use --players 3 or --players 4 and give every other peer with --peer.
Example for four players on one machine over TCP:

    # Peer 0
    ./tank_battle --proto tcp --id 0 --players 4 --game 202 --port 7000 \
      --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002 \
      --peer 3=127.0.0.1:7003

    # Peer 1
    ./tank_battle --proto tcp --id 1 --players 4 --game 202 --port 7001 \
      --peer 0=127.0.0.1:7000 --peer 2=127.0.0.1:7002 \
      --peer 3=127.0.0.1:7003

    # Peer 2
    ./tank_battle --proto tcp --id 2 --players 4 --game 202 --port 7002 \
      --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
      --peer 3=127.0.0.1:7003

    # Peer 3
    ./tank_battle --proto tcp --id 3 --players 4 --game 202 --port 7003 \
      --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
      --peer 2=127.0.0.1:7002

For UDP, replace --proto tcp by --proto udp and keep the same peer/port rules.
For several machines, replace 127.0.0.1 by each machine's LAN IP address, keep
the same ports, and allow those ports through the firewall. Multi-player
support satisfies the multi-player extension. Spectators can watch separately
without taking a player slot:

    # Start this in a third terminal (before the game starts)
    ./tank_battle --spectate 127.0.0.1:5102

Add --spectator-port 5102 to peer 0's game command. The spectator feed is
read-only TCP, even for a UDP match; spectators do not send actions or ACKs.

8. WHAT THE PROGRAM PRINTS
--------------------------
Before each peer plays, all peers print the same lines, for example:

    Initial state hash: 870b3166982dc989
    [action] P0 turn 0 MOVE -> 127.0.0.1:5001 | state hash 755b12b3728bd870
    [state] P1 turn 0 hash 755b12b3728bd870

When a peer sends its own action it prints the previous and new hash:

    [send] P0 turn 0 MOVE | prev 870b3166982dc989 -> post 755b12b3728bd870
    [ack] P1 confirmed turn 0
    [state] P0 turn 0 hash 755b12b3728bd870

If the hashes disagree, the program reports [DIVERGENCE] or [reject] and stops
the game instead of silently continuing with different boards.

9. PROTOCOL SUMMARY
-------------------
Messages are single ASCII lines ending in '\n', at most 512 bytes:

    HELLO TANKDUEL/2 <id> <nplayers> <game_id> <map_id>
    ACTION <game_id> <turn> <player> <ROT_L|ROT_R|MOVE|FIRE> <prev_hash>
    ACK <game_id> <turn> <post_hash>
    REJECT <game_id> <turn> <player> <reason>
    BYE <game_id>
    STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <tank snapshots...>

Hashes are 16 lowercase hexadecimal digits (64-bit FNV-1a-style hash of the
whole game state). "turn" is the 0-based count of actions already applied.

- TCP: lower ids connect to higher ids; each connection starts with HELLO.
- UDP: no connection. The sender repeats ACTION every 300 ms until every peer
  acknowledges it (30 s timeout). A receiver remembers the last applied action
  and sends its ACK again if a duplicate arrives because an ACK was lost.
- The active peer applies its action locally, broadcasts ACTION, and waits for
  an ACK from every peer carrying the same new hash.
- A receiver checks: game id, sender/player match, duplicate cache, game over,
  sequence number, previous hash, then the game rules. It applies the action
  only if all checks pass, then returns its new state hash in ACK.
- REJECT, a hash mismatch, a disconnect, or an ACK timeout stops the game so a
  divergence is visible rather than hidden.

The `STATE` snapshot is used only by read-only spectators. Full details are in
docs/PROTOCOL.md.

10. WIRESHARK CAPTURES
---------------------
The protocol is deliberately plain ASCII, with no encryption, so Wireshark can
show the entire exchange in the packet bytes pane. Capture on loopback while
playing the two-player TCP or UDP commands above:

    mkdir -p captures
    sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" \
         -w captures/tcp-demo.pcapng

    sudo tshark -i lo -f "udp port 6000 or udp port 6001" \
         -w captures/udp-demo.pcapng

Useful Wireshark display filters:

    tcp.port == 5000 || tcp.port == 5001
    udp.port == 6000 || udp.port == 6001
    tcp.flags.syn == 1 || tcp.flags.fin == 1 || tcp.flags.reset == 1
    frame contains "ACTION"
    frame contains "ACK"
    frame contains "STATE"

For TCP, use Analyze > Follow > TCP Stream to read HELLO, ACTION and ACK in
order. For UDP, every datagram is one message; select a packet and read the
"Data" field in the packet bytes pane. Wireshark does not know this custom
protocol, so it will show the payload as TCP/UDP data, not as named fields.

The report (docs/RAPPORT.md) lists what to capture and which fields to describe.
No .pcapng file is stored in this repository; capture your own trace as part of
the submission.

11. SECURITY SCOPE
------------------
This is a course project about peer-to-peer consistency, not a secure game.
The protocol has no authentication, encryption, or message authentication code.
It is therefore suitable for studying real attacks in an isolated lab:

- passive sniffing reveals all actions and allows the board to be rebuilt;
- UDP source addresses can be spoofed, allowing forged ACTION messages;
- a man-in-the-middle can alter messages or inject TCP resets.

Do not run this program on an untrusted network. Detailed attack scenarios and
possible mitigations (HMAC, signatures, TLS/DTLS, nonces) are described in
docs/RAPPORT.md.

12. DELIVERABLES
----------------
    src/*.c, src/*.h       C11 source code
    Makefile               build and test automation
    Readme.txt             this file
    README.md              project overview for GitHub
    docs/PROTOCOL.md       protocol and consistency specification
    docs/RAPPORT.md        French report (to complete with names/screenshots)
    tests/test_game.c      C unit tests
    tests/integration.py   multi-process TCP/UDP integration tests
    captures/*.pcapng      to be produced by you with Wireshark/tshark
