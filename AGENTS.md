# Project notes

## Tank Duel P2P

- University networking project: turn-based 2D tank battle in the Linux terminal, C11, no central server.
- Supports TCP and UDP, 2–4 players. Plain ASCII protocol `TANKDUEL/1` (512-byte lines) with `HELLO`, `ACTION`, `ACK`, `REJECT`, `BYE`.
- Files: `src/game.*` (rules, state, FNV-1a-style 64-bit hash, rendering), `src/protocol.*` (format/parse), `src/net.*` (TCP topology/HELLO, UDP datagram polling), `src/main.c` (CLI, turn loop, validation, ACK/retry, divergence), `tests/test_game.c`, `tests/integration.py`.
- Build/test: `make`, `make test` (163 checks), `make integration` (real loopback peers), `make check`.
- Baseline hashes: 2P initial `870b3166982dc989`; full 2P game final `4197d8a8d1555ef4` over both TCP and UDP; TCP 4P 9-turn hash `af61a3dc04b63c99`; UDP 3P 7-turn hash `4b5df18b9069fdc7`.
- Required deliverables: C sources, `Makefile`, `Readme.txt`, report (`docs/RAPPORT.md`), protocol spec (`docs/PROTOCOL.md`), screenshots and Wireshark captures (user must produce own captures/screenshots; none are stored here).
- No authentication/encryption by design, so Wireshark and attack scenarios are meaningful. Do not claim captures or attacks were executed.
- The remote is `https://github.com/CodingAdventuror/tank-battle` (empty at project creation). This workspace has no GitHub credentials; the user pushes from a local clone. Do not inspect credentials.
- Two binômes may not pick the same game: remind the user to confirm "Tank battle" on the shared course spreadsheet.
