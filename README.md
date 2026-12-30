# Tank Duel P2P

Jeu de chars 2D au tour par tour pour Linux, écrit en C11 avec les sockets
POSIX. Le projet fonctionne sans serveur central : les joueurs forment un
graphe P2P complet de 2 à 4 participants.

- Transports TCP et UDP
- Interface ncurses et interface ASCII
- Quatre cartes déterministes
- Spectateurs TCP en lecture seule
- Hash d'état FNV-1a sur 64 bits

## Compilation

```bash
make
./tank_battle --help
```

Prérequis : Linux/WSL, `gcc`, `make`, `libncurses-dev` et Python 3.

## Documentation

- Notice d'installation et de lancement : [Readme.txt](Readme.txt)
- Rapport complet, captures et analyse Wireshark : [docs/RAPPORT.md](docs/RAPPORT.md)
- Dépôt : https://github.com/CodingAdventuror/tank-battle

## Commandes principales

- `W/A/S/D` ou flèches : déplacer
- `I/J/K/L` : tirer haut/gauche/bas/droite
- `h` : aide
- `q` : quitter

## Tests

```bash
make test
make integration
make check
make clean
```
