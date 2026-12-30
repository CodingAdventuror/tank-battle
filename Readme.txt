TANK DUEL P2P
=============

Jeu de combat de chars au tour par tour pour Linux, ecrit en C11, sans serveur
central. Chaque joueur execute le meme programme. Un pair joue a la fois le role
de serveur et de client : il accepte certaines connexions ou datagrammes,
communique avec les autres pairs, conserve l'etat local de la partie, diffuse
son action lorsque c'est son tour et verifie chaque action recue.

Le programme prend en charge TCP et UDP, de 2 a 4 joueurs, une interface
ncurses en couleurs, quatre modes de carte, des spectateurs en lecture seule,
des tests unitaires et des tests d'integration multi-processus.

IMPORTANT — AVANT DE RENDRE LE PROJET
-------------------------------------
Deux binomes ne peuvent pas choisir le meme jeu. Verifiez le tableur partage
indique dans l'enonce et confirmez que « Tank battle » est reserve a votre
binome.

Remplacez les champs reserves aux auteurs dans README.md et docs/RAPPORT.md par
vos vrais noms et numeros etudiants. Ajoutez vos propres captures du jeu, des
tests et de Wireshark avant de rendre le rapport.

1. PREREQUIS
------------
- Linux/WSL
- Un compilateur C11 (gcc ou cc), make et les en-tetes de developpement ncurses
- Python 3 pour les tests d'integration (bibliotheque standard uniquement)
- tshark/Wireshark pour la partie capture reseau du rapport

Installer les outils de compilation et ncurses sous Ubuntu/WSL :

    sudo apt update
    sudo apt install -y build-essential libncurses-dev python3

2. COMPILATION ET TESTS
-----------------------
Executez ces commandes depuis la racine du projet :

    make                 Compiler ./tank_battle
    make test            Lancer les tests unitaires (regles, cartes, hash, protocole)
    make integration     Lancer des joueurs TCP/UDP et un spectateur en lecture seule
    make check           Lancer les tests unitaires et d'integration
    make clean           Supprimer les fichiers de compilation generes

Executez make integration (ou make check) sur votre machine Linux/WSL pour
verifier les deplacements, drapeaux, transports TCP/UDP, cartes et spectateur
avant de rediger les resultats.

Si les ports de test par defaut sont deja utilises, choisissez un autre port de
base :

    TANK_TEST_PORT_BASE=48000 make integration

3. LIGNE DE COMMANDE
--------------------
    ./tank_battle --proto tcp|udp --id ID --players N --port PORT \
                  --peer ID=HOST:PORT [--peer ...] \
                  [--game ID] [--map MAP] [--spectator-port PORT]
    ./tank_battle --spectate HOST:PORT

  --proto tcp|udp       Protocole de transport (obligatoire)
  --id ID               Identifiant du joueur local, de 0 a N-1 (obligatoire)
  --players N           Nombre de joueurs, de 2 a 4 (defaut : 2)
  --port PORT           Port local d'ecoute (obligatoire)
  --peer ID=HOST:PORT   Identifiant, adresse et port d'ecoute d'un autre pair.
                        A repeter une fois pour chaque autre joueur.
  --game ID             Identifiant commun de la partie (defaut : 1)
  --map MAP             classic, crossroads, fortress ou random (defaut : classic)
  --spectator-port N    Flux d'observation TCP facultatif en lecture seule
  --spectate HOST:PORT  Observer une partie sans participer aux tours
  --plain-ui            Utiliser l'interface ASCII simple plutot que ncurses
  --help                Afficher cette aide

Chaque pair doit utiliser les memes valeurs --proto, --players, --game et
--map, ainsi que les memes numeros de port pour les identifiants de pair
correspondants. Aucun pair n'est le serveur : en TCP, les identifiants les plus
petits se connectent aux plus grands, qui acceptent la connexion. En UDP,
chaque pair envoie directement ses datagrammes aux ports des autres pairs.

4. CARTES
---------
Tous les joueurs doivent choisir la meme carte :

    --map classic       Labyrinthe d'origine (carte par defaut)
    --map crossroads    Passage central et quatre voies
    --map fortress      Flancs ouverts et abris symetriques
    --map random        Obstacles aleatoires symetriques, graine --game

Pour obtenir une nouvelle arene aleatoire, modifiez la valeur --game sur tous
les pairs. La graine rend le plateau reproductible et garantit un hash initial
identique sur chaque machine.

5. PARTIE A DEUX JOUEURS SUR UNE MACHINE
----------------------------------------
Ouvrez deux terminaux a la racine du projet.

TCP, partie 101 :

    Terminal 1 (pair 0) :
    ./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
                  --peer 1=127.0.0.1:5001

    Terminal 2 (pair 1) :
    ./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
                  --peer 0=127.0.0.1:5000

UDP, partie 101 :

    Terminal 1 (pair 0) :
    ./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
                  --peer 1=127.0.0.1:6001

    Terminal 2 (pair 1) :
    ./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
                  --peer 0=127.0.0.1:6000

Lancez les deux terminaux. Chaque pair affiche le meme plateau et le meme hash
d'etat. Le joueur 0 commence. Dans ncurses, utilisez les fleches ou W/A/S/D
pour deplacer le char d'une case ; I/J/K/L permettent de tirer vers le
haut/gauche/bas/droite. Q quitte. Vous pouvez aussi saisir une commande complete
puis valider avec Entree. Utilisez --plain-ui pour l'affichage texte.

6. COMMANDES ET REGLES
----------------------
Dans ncurses, les fleches ou W/A/S/D deplacent le char vers le
haut/gauche/bas/droite. I/J/K/L tirent vers le haut/gauche/bas/droite. Seul le
joueur dont le tour est indique peut agir. Vous pouvez saisir une commande
complete puis appuyer sur Entree. Le mode --plain-ui accepte les commandes
suivantes :

    w / haut / move-up           Avancer d'une case vers le haut
    d / droite / move-right      Avancer d'une case vers la droite
    s / bas / move-down          Avancer d'une case vers le bas
    a / gauche / move-left       Avancer d'une case vers la gauche
    i / tir-haut / fire-up       Tirer vers le haut
    l / tir-droite / fire-right  Tirer vers la droite
    k / tir-bas / fire-down      Tirer vers le bas
    j / tir-gauche / fire-left   Tirer vers la gauche
    etat / state / redessiner    Redessiner le plateau
    h / aide / help              Afficher les commandes
    q / quitter / quit           Envoyer BYE et quitter

- Plateau : 11 × 11 cases avec coordonnees, bordure solide et obstacles propres
  a chaque carte.
- Chaque char a 2 PV. Les joueurs commencent dans un coin, avec leur drapeau
  sur leur case de base : P0 en (1,1), P1 en (9,9), P2 en (9,1), P3 en (1,9).
- Un deplacement avance d'une case dans la direction choisie. Les murs bloquent
  le deplacement. Toucher un autre char signale une collision : le char reste
  en place et son tour est consomme.
- Se deplacer sur le drapeau adverse signale le contact mais ne capture pas le
  drapeau. Un tir suit sa direction et s'arrete au premier drapeau, char vivant
  ou mur. Un char touche perd 1 PV ; toucher un drapeau adverse le detruit et
  elimine son proprietaire.
- Un char a 0 PV est elimine et ignore dans l'ordre des tours.
- Le dernier joueur vivant gagne. Si aucun joueur ne survit, la partie est
  nulle. En ncurses, le resultat final reste affiche jusqu'a Entree ou Q.

7. PARTIE A TROIS OU QUATRE JOUEURS
----------------------------------
Utilisez --players 3 ou --players 4 et ajoutez un --peer pour chaque autre
joueur. Exemple a quatre joueurs sur la meme machine, en TCP :

    # Pair 0
    ./tank_battle --proto tcp --id 0 --players 4 --game 202 --port 7000 \
      --peer 1=127.0.0.1:7001 --peer 2=127.0.0.1:7002 \
      --peer 3=127.0.0.1:7003

    # Pair 1
    ./tank_battle --proto tcp --id 1 --players 4 --game 202 --port 7001 \
      --peer 0=127.0.0.1:7000 --peer 2=127.0.0.1:7002 \
      --peer 3=127.0.0.1:7003

    # Pair 2
    ./tank_battle --proto tcp --id 2 --players 4 --game 202 --port 7002 \
      --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
      --peer 3=127.0.0.1:7003

    # Pair 3
    ./tank_battle --proto tcp --id 3 --players 4 --game 202 --port 7003 \
      --peer 0=127.0.0.1:7000 --peer 1=127.0.0.1:7001 \
      --peer 2=127.0.0.1:7002

Pour UDP, remplacez --proto tcp par --proto udp et gardez les memes regles de
pair et de port. Pour jouer sur plusieurs machines, remplacez 127.0.0.1 par
l'adresse IP LAN de chaque machine, conservez les ports et autorisez-les dans
le pare-feu. Les spectateurs observent separement sans occuper de place :

    # A lancer dans un troisieme terminal (avant le debut de la partie)
    ./tank_battle --spectate 127.0.0.1:5102

Ajoutez --spectator-port 5102 a la commande du pair 0. Le flux spectateur est
en TCP, meme pour une partie UDP ; les observateurs n'envoient ni actions ni ACK.

8. MESSAGES AFFICHES PAR LE PROGRAMME
-------------------------------------
Avant le debut de la partie, tous les pairs affichent les memes informations,
par exemple :

    Hash initial de l'etat : 0fffc5be1f70628f
    [action] P0, tour 0, MOVE_RIGHT -> 127.0.0.1:5001 | hash d'etat 03dfcd0472bf6c0e
    [state] P1, tour 0, hash 03dfcd0472bf6c0e

Quand un pair envoie sa propre action, il affiche les hash precedent et
resultant :

    [send] P0, tour 0, MOVE_RIGHT | avant 0fffc5be1f70628f -> apres 03dfcd0472bf6c0e
    [ack] P1 a confirme le tour 0
    [state] P0, tour 0, hash 03dfcd0472bf6c0e

Si les hash different, le programme signale [DIVERGENCE] ou [reject] et arrete
la partie plutot que de continuer silencieusement avec des plateaux differents.

9. RESUME DU PROTOCOLE
----------------------
Les messages sont des lignes ASCII terminees par '\n' et limitees a 512 octets :

    HELLO TANKDUEL/4 <id> <nplayers> <game_id> <map_id>
    ACTION <game_id> <turn> <player> <MOVE_UP|MOVE_RIGHT|MOVE_DOWN|MOVE_LEFT|FIRE_UP|FIRE_RIGHT|FIRE_DOWN|FIRE_LEFT> <prev_hash>
    ACK <game_id> <turn> <post_hash>
    REJECT <game_id> <turn> <player> <reason>
    BYE <game_id>
    STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <snapshots des chars et drapeaux...>

Les hash sont des valeurs hexadecimales minuscules sur 16 caracteres (hash de
64 bits de style FNV-1a de l'etat complet). « turn » est le nombre d'actions
deja appliquees, en commencant a 0.

- TCP : les identifiants les plus petits se connectent aux plus grands ; chaque
  connexion commence par HELLO.
- UDP : pas de connexion. L'emetteur repete ACTION toutes les 300 ms jusqu'a
  reception de tous les ACK (delai maximal de 30 s). Un recepteur memorise la
  derniere action appliquee et renvoie son ACK si un doublon arrive apres la
  perte de l'accuse initial.
- Le pair actif applique son action localement, diffuse ACTION et attend un
  ACK de chaque pair avec le meme hash resultant.
- Le recepteur verifie l'identifiant de partie, la correspondance entre
  emetteur et joueur, le cache des doublons, la fin de partie, la sequence, le
  hash precedent et enfin les regles. Il n'applique l'action que si toutes les
  verifications reussissent, puis renvoie son hash dans ACK.
- Un REJECT, une difference de hash, une deconnexion ou l'expiration du delai
  interrompt la partie afin que la divergence soit visible.

Les snapshots STATE sont reserves aux spectateurs en lecture seule. La
specification complete se trouve dans docs/PROTOCOL.md.

10. CAPTURES WIRESHARK
----------------------
Le protocole est volontairement en ASCII lisible et non chiffre ; Wireshark
peut donc afficher l'echange complet dans les octets du paquet. Capturez le
trafic de boucle locale pendant une partie a deux joueurs :

    mkdir -p captures
    sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" \
         -w captures/tcp-demo.pcapng

    sudo tshark -i lo -f "udp port 6000 or udp port 6001" \
         -w captures/udp-demo.pcapng

Filtres d'affichage Wireshark utiles :

    tcp.port == 5000 || tcp.port == 5001
    udp.port == 6000 || udp.port == 6001
    tcp.flags.syn == 1 || tcp.flags.fin == 1 || tcp.flags.reset == 1
    frame contains "ACTION"
    frame contains "ACK"
    frame contains "STATE"

En TCP, utilisez Analyze > Follow > TCP Stream pour lire HELLO, ACTION et ACK
dans l'ordre. En UDP, chaque datagramme est un message ; selectionnez un paquet
et consultez le champ « Data ». Wireshark ne reconnait pas ce protocole
personnalise : le contenu apparait comme donnees TCP/UDP, pas comme des champs
nommes.

Le rapport (docs/RAPPORT.md) indique les elements a capturer et a analyser.
Aucun fichier .pcapng n'est fourni dans ce depot : produisez vos propres
captures pour le rendu.

11. PERIMETRE DE SECURITE
-------------------------
Ce projet porte sur la coherence pair a pair, pas sur la securite d'un jeu.
Le protocole ne fournit ni authentification, ni chiffrement, ni code
d'authentification de message. Il permet donc d'etudier des attaques reelles
dans un laboratoire isole :

- l'ecoute passive revele les actions et permet de reconstruire le plateau ;
- les adresses source UDP peuvent etre usurpees ;
- un attaquant situe sur le chemin peut modifier ou injecter des messages TCP,
  ou reinitialiser des connexions.

N'executez pas ce programme sur un reseau non fiable. Des scenarios detailles
et des mitigations possibles (HMAC, signatures, TLS/DTLS, nonces) sont decrits
dans docs/RAPPORT.md.

12. LIVRABLES
-------------
    src/*.c, src/*.h       Code source C11
    Makefile               Compilation et automatisation des tests
    Readme.txt             Ce fichier
    README.md              Presentation du projet
    docs/PROTOCOL.md       Specification du protocole et de la coherence
    docs/RAPPORT.md        Rapport en francais (noms et captures a completer)
    tests/test_game.c      Tests unitaires C
    tests/integration.py   Tests d'integration multi-processus TCP/UDP
    captures/*.pcapng      A produire avec Wireshark/tshark
