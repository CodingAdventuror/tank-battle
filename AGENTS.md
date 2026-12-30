# Notes sur le projet

## Tank Duel P2P

- Projet universitaire de reseaux : jeu de chars 2D au tour par tour dans un
  terminal Linux, ecrit en C11 et sans serveur central.
- Prend en charge TCP et UDP, 2 a 4 joueurs, quatre modes de carte deterministes,
  une interface ncurses et des spectateurs en lecture seule. Le protocole
  applicatif `TANKDUEL/4` utilise des lignes ASCII de 512 octets maximum.
- Fichiers : `src/game.*` (regles, cartes, etat, hash), `src/protocol.*`
  (formatage/analyse), `src/net.*` (topologie TCP/HELLO, sondage UDP),
  `src/spectator.*` (snapshots TCP en lecture seule), `src/ui.*`
  (interface ncurses/texte), `src/main.c`, `tests/test_game.c` et
  `tests/integration.py`.
- Compilation et tests : `make`, `make test`, `make integration`, `make check`.
  La compilation necessite `libncurses-dev`.
- Les resultats de tests anterieurs ne couvrent pas les dernieres modifications
  de regles et de traduction. Ne pas annoncer que la suite actuelle a reussi.
  L'utilisateur a demande a lancer `make check` manuellement ; ne pas executer
  cette cible sans nouvelle demande explicite.
- Livrables attendus : sources C, `Makefile`, `Readme.txt`, rapport
  (`docs/RAPPORT.md`), specification du protocole (`docs/PROTOCOL.md`), captures
  d'ecran et traces Wireshark. L'utilisateur doit produire ses propres captures ;
  aucune n'est stockee ici. Ne pas pretendre que des captures ou attaques ont
  ete realisees.
- Aucune authentification ni aucun chiffrement ne sont prevus ; l'analyse
  Wireshark et les scenarios d'attaque sont donc pertinents.
- Depot distant : `https://github.com/CodingAdventuror/tank-battle`. L'espace
  de travail ne contient pas d'identifiants GitHub ; l'utilisateur pousse
  depuis son clone local. Ne pas chercher d'identifiants.
- Deux binomes ne peuvent pas choisir le meme jeu : rappeler a l'utilisateur
  de confirmer « Tank battle » dans le tableur partage du cours.
