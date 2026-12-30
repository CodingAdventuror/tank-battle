# Notes du projet

## Tank Duel P2P

- Projet universitaire : jeu de chars 2D au tour par tour dans un terminal Linux,
  écrit en C11 avec des sockets POSIX.
- Fonctionnalités : TCP/UDP, 2 à 4 joueurs, quatre cartes déterministes,
  interface ncurses ou texte, spectateurs TCP en lecture seule.
- Protocole applicatif : `TANKDUEL/4`, lignes ASCII terminées par `\n`,
  limitées à 512 octets.
- Organisation : `src/game.*` contient les règles et le hash,
  `src/protocol.*` les messages, `src/net.*` le réseau,
  `src/spectator.*` les spectateurs et `src/ui.*` l'interface.
- `src/main.c` assemble le lancement, les tours et la boucle principale.
- Tests : `tests/test_game.c` pour les vérifications unitaires et
  `tests/integration.py` pour les parties locales TCP/UDP.
- Compilation : `make`. Ne lance aucune cible de test automatiquement sans demande.
- Dépendance de compilation : `libncurses-dev`.
- Livrables principaux : sources C, `Makefile`, `Readme.txt`,
  `docs/RAPPORT.md`, `README.md` et les captures Wireshark dans `captures/`.
- Aucun chiffrement ni aucune authentification ne sont prévus.
- Dépôt : https://github.com/CodingAdventuror/tank-battle
