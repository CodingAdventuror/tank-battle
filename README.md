# Tank Duel P2P

Jeu de combat de chars 2D au tour par tour pour Linux, ecrit en C11, **sans
serveur central**. Chaque pair conserve localement l'etat complet de la partie,
diffuse son action lorsque c'est son tour et verifie chaque action recue avant
de l'appliquer.

Le programme prend en charge :

- les transports **TCP** et **UDP** ;
- **2 a 4 joueurs** (chacun pour soi ; la destruction du drapeau elimine son proprietaire) ;
- une interface ncurses en couleurs avec arene 2D et coordonnees, tours, barres
  de vie, drapeaux de base et journal de combat (plus une interface ASCII simple) ;
- trois cartes concues a la main et une arene aleatoire deterministe ;
- des spectateurs en lecture seule via un flux TCP separe ;
- des tests unitaires et des tests d'integration multi-processus.

Ce projet repond au sujet *Projet Reseaux 2026–2027 — Jeu en reseau pair a
pair*. Le rapport en francais se trouve dans [`docs/RAPPORT.md`](docs/RAPPORT.md).

## Demarrage rapide

Prerequis : Linux/WSL, un compilateur C11 (`gcc` ou `cc`), `make`,
`libncurses-dev` et Python 3 pour les tests d'integration.

Sous Ubuntu/WSL :

```bash
sudo apt update
sudo apt install -y build-essential libncurses-dev python3
```

```bash
make                 # compile ./tank_battle
make test            # tests unitaires : regles, cartes, hash et protocole
make integration     # vrais pairs TCP/UDP, cartes et flux spectateur
make check           # tests unitaires et tests d'integration
```

### Deux joueurs sur la meme machine (TCP)

Ouvrez deux terminaux a la racine du depot.

```bash
# Terminal 1 — pair 0
./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
              --map crossroads --peer 1=127.0.0.1:5001

# Terminal 2 — pair 1
./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
              --map crossroads --peer 0=127.0.0.1:5000
```

### Deux joueurs sur la meme machine (UDP)

```bash
# Terminal 1 — pair 0
./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
              --map random --peer 1=127.0.0.1:6001

# Terminal 2 — pair 1
./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
              --map random --peer 0=127.0.0.1:6000
```

### Cartes

Indiquez la meme valeur `--map` sur tous les joueurs :

| Option | Carte |
|---|---|
| `classic` | Labyrinthe symetrique classique |
| `crossroads` | Quatre voies et un passage central |
| `fortress` | Flancs ouverts et abris symetriques |
| `random` | Obstacles symetriques generes a partir de l'identifiant `--game` partage |

La carte `classic` est utilisee par defaut. Pour generer une autre arene
aleatoire, modifiez `--game` sur **tous** les pairs en conservant `--map random`.
En TCP, un desaccord de carte est detecte pendant le message HELLO ; en UDP, il
est detecte grace au hash d'etat de la premiere action.

### Spectateurs en lecture seule

Un joueur peut heberger un flux distinct pour les spectateurs. Celui-ci ne
prend pas de place de joueur, ne joue aucun tour et n'envoie pas d'ACK. Lancez
un observateur et indiquez-lui l'adresse du pair hote ; l'observateur reessaie
de se connecter pendant le demarrage des joueurs.

```bash
# Terminal 3 — observateur ; sur un autre PC, utilisez l'adresse LAN de l'hote
./tank_battle --spectate 127.0.0.1:5102

# Ajoutez ceci a la commande de lancement habituelle du pair 0
--spectator-port 5102
```

Le flux utilise des snapshots d'etat TCP en lecture seule, meme si la partie
utilise UDP. Pour une demonstration locale, lancez le pair 0 avec
`--spectator-port 5102`, puis la commande d'observation ci-dessus.

### Quatre joueurs sur la meme machine (TCP)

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

### Jouer sur plusieurs machines

Utilisez les memes commandes en remplacant `127.0.0.1` par l'adresse IP LAN de
chaque machine et en conservant les memes numeros de port. Chaque pair doit :

1. avoir un `--id` unique dans `0..N-1` ;
2. utiliser les memes valeurs `--players`, `--game` et `--proto` ;
3. indiquer **chaque autre pair** une fois avec `--peer ID=HOST:PORT` ;
4. rendre son `--port` accessible a travers le pare-feu ; ouvrez aussi le port
   spectateur facultatif sur la machine qui l'heberge.

Aucun pair n'est le serveur : en TCP, les petits identifiants se connectent aux
plus grands, qui acceptent ces connexions. En UDP, chaque pair envoie
directement des datagrammes aux ports indiques dans `--peer`.

## Commandes et regles

Dans ncurses, utilisez les fleches ou `W`/`A`/`S`/`D` pour deplacer le char
d'une case vers le haut, la gauche, le bas ou la droite. Appuyez sur `I`/`J`/
`K`/`L` pour tirer vers le haut, la gauche, le bas ou la droite. Les actions
sont au tour par tour : seul le joueur dont le tour est indique peut agir.
Vous pouvez egalement saisir une commande puis appuyer sur Entree. En mode
`--plain-ui`, tapez la commande puis validez avec Entree :

| Touche / commande | Action | Effet |
|---|---|---|
| `W` / `↑` ou `w` / `haut` / `move-up` | `MOVE_UP` | avancer d'une case vers le haut |
| `D` / `→` ou `d` / `droite` / `move-right` | `MOVE_RIGHT` | avancer d'une case vers la droite |
| `S` / `↓` ou `s` / `bas` / `move-down` | `MOVE_DOWN` | avancer d'une case vers le bas |
| `A` / `←` ou `a` / `gauche` / `move-left` | `MOVE_LEFT` | avancer d'une case vers la gauche |
| `I` / `J` / `K` / `L`, `tir-haut` / `tir-gauche` / `tir-bas` / `tir-droite`, ou `fire-up` / `fire-left` / `fire-down` / `fire-right` | `FIRE_UP/LEFT/DOWN/RIGHT` | tirer dans la direction correspondante |
| `plateau` / `redraw` (`ncurses`) ou `etat` / `state` (mode texte) | — | redessiner le plateau |
| `h` / `aide` / `help` | — | afficher les commandes |
| `q` / `quitter` / `quit` | `BYE` | quitter la partie |

- Plateau : 11 × 11 cases avec coordonnees, bordure solide et obstacles propres
  a chaque carte.
- Les chars commencent avec 2 PV dans des coins fixes : P0 `(1,1)`, P1 `(9,9)`,
  P2 `(9,1)`, P3 `(1,9)`. Le drapeau de chaque joueur est place sur sa case de depart.
- Un deplacement fait avancer d'une case. Les murs bloquent le deplacement.
  Si un char tente d'entrer dans la case d'un autre, le contact est signale, le
  char reste en place et son tour est consomme.
- Un deplacement sur le drapeau adverse signale le contact, mais ne le capture
  pas. Un tir parcourt sa direction jusqu'au premier drapeau, char vivant ou
  mur. Un char touche perd 1 PV ; un drapeau adverse touche est detruit et son
  proprietaire est elimine.
- Les joueurs elimines sont ignores dans l'ordre des tours. La partie continue
  jusqu'a ce qu'il ne reste qu'un joueur, qui gagne. Une partie accepte au
  maximum 4 joueurs ; les observateurs sont connectes separement.
- Apres la fin d'une partie, l'ecran ncurses reste affiche jusqu'a Entree ou `Q`.

## Organisation du projet

| Chemin | Role |
|---|---|
| `src/game.c`, `src/game.h` | regles deterministes, quatre modes de carte, hash d'etat et rendu du plateau |
| `src/protocol.c`, `src/protocol.h` | formats de messages en lignes et analyse stricte |
| `src/net.c`, `src/net.h` | topologie et negociation TCP, transport de datagrammes UDP |
| `src/spectator.c`, `src/spectator.h` | snapshots TCP en lecture seule pour les spectateurs |
| `src/ui.c`, `src/ui.h` | interface ncurses et saisie/journal en terminal simple |
| `src/main.c` | ligne de commande, tours, validation, ACK et detection de divergence |
| `tests/test_game.c` | tests unitaires executes par `make test` |
| `tests/integration.py` | tests TCP/UDP multi-processus reels |
| `docs/PROTOCOL.md` | specification du protocole et de la coherence |
| `docs/RAPPORT.md` | rapport en francais, resultats disponibles et emplacements des captures a produire |
| `Makefile` | compilation et execution automatisees des tests |
| `Readme.txt` | notice texte de compilation et de lancement demandee par l'enonce |

## Resume du protocole

Chaque message est une ligne ASCII terminee par `\n` (512 octets maximum).

```text
HELLO TANKDUEL/4 <id> <nplayers> <game_id> <map_id>
ACTION <game_id> <turn> <player> <MOVE_UP|MOVE_RIGHT|MOVE_DOWN|MOVE_LEFT|FIRE_UP|FIRE_RIGHT|FIRE_DOWN|FIRE_LEFT> <prev_hash_hex>
ACK <game_id> <turn> <post_hash_hex>
REJECT <game_id> <turn> <player> <reason>
BYE <game_id>
STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <snapshots des chars et drapeaux...>
```

Exemple extrait d'une partie automatisee a deux joueurs :

```text
ACTION 101 0 0 MOVE_RIGHT <prev_hash_hex>
ACK 101 0 <post_hash_hex>
```

- `turn` est un numero de sequence commencant a 0 ; il correspond au nombre
  d'actions deja appliquees.
- `player` doit correspondre a l'emetteur identifie par la connexion TCP ou
  par l'adresse et le port UDP du pair configure.
- `prev_hash` doit correspondre au hash de l'etat courant du recepteur avant
  l'application de l'action.
- `ACK` transporte le nouveau hash de l'emetteur ; le pair actif le compare au
  sien. Un ecart est signale par `[DIVERGENCE]` et interrompt la partie.
- En UDP, l'action est renvoyee toutes les 300 ms jusqu'a reception de tous les
  ACK. Les recepteurs memorisent la derniere action appliquee afin qu'un ACK
  perdu ne provoque pas un deplacement en double.
- Toute regle non respectee (`not_your_turn`, `wrong_sequence`, `blocked`,
  `game_over`, `sender_mismatch`, `hash_mismatch`, etc.) provoque un `REJECT` ;
  l'action n'est pas appliquee.

Consultez [`docs/PROTOCOL.md`](docs/PROTOCOL.md) pour la machine a etats complete.

## Tests et verification

`make integration` lance de vrais pairs locaux et couvre des parties completes
en TCP/UDP, la convergence multi-joueurs sur differentes cartes et un snapshot
de spectateur en lecture seule. Pour lancer toute la suite apres compilation :

```bash
make check
```

Le script d'integration ne necessite ni privileges administrateur ni paquet
Python supplementaire. Modifiez les ports de test si necessaire :

```bash
TANK_TEST_PORT_BASE=48000 make integration
```

## Captures Wireshark

Le protocole est volontairement lisible en ASCII : Wireshark affiche les
messages dans les octets des paquets. Capturez le trafic sur l'interface de
boucle locale pendant une partie :

```bash
# TCP (une partie)
sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" -w captures/tcp-demo.pcapng

# UDP (lors d'une autre partie)
sudo tshark -i lo -f "udp port 6000 or udp port 6001" -w captures/udp-demo.pcapng
```

Filtres d'affichage utiles :

```text
tcp.port == 5000 || tcp.port == 5001
udp.port == 6000 || udp.port == 6001
tcp.flags.syn == 1 || tcp.flags.fin == 1 || tcp.flags.reset == 1
frame contains "ACTION"
frame contains "ACK"
frame contains "STATE"
```

En TCP, suivez une connexion avec `Analyze → Follow → TCP Stream` pour voir les
lignes `HELLO`, `ACTION`, `ACK` et eventuellement `REJECT`. En UDP, chaque
datagramme contient un message complet. Utilisez `Decode As… → UDP` ou
consultez les donnees dans les octets du paquet. La procedure d'analyse est
detaillee dans [`docs/RAPPORT.md`](docs/RAPPORT.md).

## Perimetre de securite

Le jeu applique les verifications de coherence au niveau applicatif : regles
deterministes, identite des pairs, ordre des tours, coherence de la chaine de
hash et gestion des doublons/rejeux. Il ne possede volontairement **ni
authentification, ni chiffrement, ni code d'authentification de message** afin
de permettre l'analyse Wireshark et les scenarios d'attaque du projet.
Notamment :

- un observateur passif peut lire toutes les actions et reconstruire le plateau ;
- une adresse source UDP peut etre usurpee sur un reseau adapte ;
- un attaquant situe sur le chemin peut modifier ou injecter des messages, ou
  reinitialiser des sessions TCP.

Ces limites et des scenarios detailles sont presentes dans
[`docs/RAPPORT.md`](docs/RAPPORT.md). N'utilisez pas ce programme sur un reseau
non fiable comme s'il s'agissait d'un jeu securise.

## Auteurs

- _[Membre du binome 1 — nom, prenom, numero etudiant]_
- _[Membre du binome 2 — nom, prenom, numero etudiant]_

Matiere : Reseaux — Projet 2026–2027.
