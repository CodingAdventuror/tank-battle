# Project notes

## Tank Duel P2P

- University networking project: turn-based 2D tank battle in the Linux terminal, C11, no central server.
- Supports TCP and UDP, 2–4 players, four deterministic map modes, a ncurses HUD, and read-only spectators. Game protocol `TANKDUEL/2` uses 512-byte ASCII lines.
- Files: `src/game.*` (rules, maps, state, hash), `src/protocol.*` (format/parse), `src/net.*` (TCP topology/HELLO, UDP polling), `src/spectator.*` (read-only TCP snapshots), `src/ui.*` (ncurses/plain UI), `src/main.c`, `tests/test_game.c`, `tests/integration.py`.
- Build/test: `make`, `make test` (286 checks), `make integration` (real TCP/UDP peers, maps, spectator), `make check`. Build requires `libncurses-dev`.
- Classic-map baseline hashes remain 2P initial `870b3166982dc989` and full 2P final `4197d8a8d1555ef4` over TCP and UDP.
- Required deliverables: C sources, `Makefile`, `Readme.txt`, report (`docs/RAPPORT.md`), protocol spec (`docs/PROTOCOL.md`), screenshots and Wireshark captures (user must produce own captures/screenshots; none are stored here).
- No authentication/encryption by design, so Wireshark and attack scenarios are meaningful. Do not claim captures or attacks were executed.
- The remote is `https://github.com/CodingAdventuror/tank-battle` (empty at project creation). This workspace has no GitHub credentials; the user pushes from a local clone. Do not inspect credentials.
- Two binômes may not pick the same game: remind the user to confirm "Tank battle" on the shared course spreadsheet.
