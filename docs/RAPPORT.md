# Rapport de projet — Tank Duel P2P

**Projet Réseaux 2026–2027 — Jeu en réseau pair à pair**

| | |
|---|---|
| Binôme membre 1 | _[Nom, prénom, numéro étudiant]_ |
| Binôme membre 2 | _[Nom, prénom, numéro étudiant]_ |
| Jeu choisi | Tank Duel P2P (bataille de chars tour par tour) |
| Dépôt | `https://github.com/CodingAdventuror/tank-battle` |
| Date de remise | _[à compléter]_ |

> **À compléter avant la remise.** Ce document contient les parties rédigées, les
> résultats de tests réellement obtenus et des emplacements clairement marqués
> pour vos captures d'écran et vos captures Wireshark. Aucune capture réseau ni
> capture d'écran n'est fournie dans le dépôt : elles doivent être produites sur
> votre machine. Remplacez aussi les noms ci-dessus.
>
> **Vérification obligatoire :** deux binômes ne peuvent pas choisir le même jeu.
> Vérifiez que « Tank battle » est bien réservé à votre binôme sur le tableur
> partagé lié dans l'énoncé avant de rendre le projet.

---

## 1. Objectifs et respect du cahier des charges

Le projet demande un jeu en réseau **pair à pair**, sans serveur central. Chaque
participant lance le même programme, qui joue à la fois le rôle de client et de
serveur. Le jeu retenu est un combat de chars au tour par tour dans un terminal
Linux, écrit en C11.

| Exigence de l'énoncé | Réalisation dans le projet |
|---|---|
| Un programme par pair, à la fois serveur et client | `./tank_battle` : chaque pair écoute sur son port et se connecte (ou envoie) vers les autres |
| Aucun serveur central | Pas de coordinateur : graphe complet de pairs ; l'ordre de tour est fixé par les identifiants |
| Pairs trouvés par arguments IP/port | `--id`, `--port`, `--peer ID=HOST:PORT` (un `--peer` par autre pair) |
| Chaque pair conserve et affiche son état local | `GameState` local, plateau redessiné et hash d'état affiché après chaque action |
| Actions tour par tour, diffusées par le pair actif | Un seul pair agit par tour ; il diffuse `ACTION` à tous les autres |
| Vérification par les récepteurs (règles + tour de l'émetteur) | `game_validate` + contrôle d'identité, de séquence, de hash et de tour |
| États locaux identiques, divergence détectable | Chaîne de hachage (`prev_hash`), `ACK` avec `post_hash`, messages `[DIVERGENCE]` et arrêt du jeu |
| Implémentation Linux en C, 2 pairs en TCP puis UDP | C11, sockets POSIX, même protocole applicatif pour TCP et UDP |
| Extension vers plusieurs pairs et spectateurs | 2 à 4 joueurs P2P ; un observateur reçoit un flux d'état TCP en lecture seule |
| Captures et analyse Wireshark | Procédure de capture, filtres et grille d'analyse au § 6 |
| Au moins deux scénarios d'exploitation détaillés | Trois scénarios détaillés au § 7 |

---

## 2. Architecture et organisation du code

### 2.1 Vue d'ensemble

```text
        Pair 0                         Pair 1                         Pair 2
 +-------------------+          +-------------------+          +-------------------+
 |  main.c           |          |  main.c           |          |  main.c           |
 |  boucle de tour   |          |  boucle de tour   |          |  boucle de tour   |
 |  validation/ACK   |          |  validation/ACK   |          |  validation/ACK   |
 +---------+---------+          +---------+---------+          +---------+---------+
           |                              |                              |
 +---------v---------+          +---------v---------+          +---------v---------+
 | game.c  etat+regles|         | game.c  etat+regles|         | game.c  etat+regles|
 | hash FNV-1a 64     |         | hash FNV-1a 64     |         | hash FNV-1a 64     |
 +---------+---------+          +---------+---------+          +---------+---------+
           |                              |                              |
 +---------v---------+          +---------v---------+          +---------v---------+
 | protocol.c         |         | protocol.c         |         | protocol.c         |
 | lignes ASCII       |         | lignes ASCII       |         | lignes ASCII       |
 +---------+---------+          +---------v---------+          +---------v---------+
           |                              |                              |
 +---------v---------+          +---------v---------+          +---------v---------+
 | net.c              |<-------->| net.c              |<-------->| net.c              |
 | TCP ou UDP         |          | TCP ou UDP         |          | TCP ou UDP         |
 +-------------------+          +-------------------+          +-------------------+

        Graphe complet : chaque pair communique directement avec tous les autres.
                           Aucun serveur central.
```

Le jeu est volontairement **déterministe** : à partir du même état initial et de
la même suite d'actions, chaque pair calcule exactement le même état. Le réseau
ne transmet donc que les actions et les hash de contrôle, pas le plateau complet.

### 2.2 Fichiers

| Fichier | Rôle |
|---|---|
| `src/game.h`, `src/game.c` | Types du jeu, quatre modes de carte, règles, validation, hash et rendu texte |
| `src/protocol.h`, `src/protocol.c` | Structures `Message`, formatage et analyse stricte des messages de jeu et d'observation |
| `src/net.h`, `src/net.c` | Configuration réseau, topologie TCP, `HELLO`, sockets UDP, sondage `poll`, tampons de réception par pair |
| `src/spectator.h`, `src/spectator.c` | Flux TCP de snapshots d'état en lecture seule |
| `src/ui.h`, `src/ui.c` | Interface ncurses colorée, saisie clavier, journal de partie et mode ASCII |
| `src/main.c` | Analyse des arguments, boucle de jeu, tour local, attente des actions distantes, attente des `ACK`, détection de divergence |
| `tests/test_game.c` | Tests unitaires C (règles, hash, aller-retour du protocole, entrées malformées) |
| `tests/integration.py` | Lance de vrais pairs sur la boucle locale et vérifie leur convergence |
| `Makefile` | Compilation `-std=c11 -Wall -Wextra -Wpedantic -Wshadow -O2` et cibles de test |
| `Readme.txt` | Notice de compilation et d'utilisation demandée par l'énoncé |
| `README.md` | Présentation du projet pour GitHub |
| `docs/PROTOCOL.md` | Spécification complète du protocole et de la cohérence |
| `docs/RAPPORT.md` | Le présent rapport |

### 2.3 Choix techniques

- **C11 et sockets POSIX** : le réseau ne requiert aucune bibliothèque tierce.
- **Interface ncurses** : plateau agrandi, coordonnées, couleurs par joueur,
  état des chars, points de vie et journal. `--plain-ui` conserve un mode texte
  pour les tests automatisés et les terminaux sans ncurses.
- **Cartes déterministes** : trois cartes dessinées à la main et une carte
  générée de façon symétrique à partir de l'identifiant de partie.
- **Spectateurs passifs** : un pair peut publier des snapshots via un port TCP
  supplémentaire ; l'observateur ne joue pas et ne vote pas sur les ACK.
- **Protocole en lignes ASCII** : facile à déboguer, à capturer dans Wireshark
  et à exploiter dans le cadre de l'analyse de sécurité demandée.
- **Tour par tour** : un seul émetteur à la fois, ce qui simplifie la cohérence
  et correspond au vocabulaire de l'énoncé.
- **2 à 4 joueurs et observateurs** : plusieurs vrais joueurs participent au
  graphe P2P ; les spectateurs suivent un flux de lecture séparé.

---

## 3. Règles du jeu

- Plateau de 11 × 11 cases. La bordure est solide, les murs dépendent de la
  carte choisie et restent symétriques afin de préserver des départs équilibrés.
  Les cartes disponibles sont `classic`, `crossroads`, `fortress` et `random`.
  Cette dernière est générée de manière déterministe depuis `--game`, ce qui
  garantit que tous les pairs chargent la même géométrie. Les placements de
  départ sont :

```text
###########
#0........#
#.#.....#.#
#....#....#
#..#...#..#
#....#....#
#..#...#..#
#....#....#
#.#.....#.#
#........1#
###########
```

- Chaque char possède 2 points de vie (HP) et commence dans un coin :

| Joueur | Position | Direction initiale |
|---|---|---|
| P0 | (1, 1) | Est |
| P1 | (9, 9) | Ouest |
| P2 | (9, 1) | Sud |
| P3 | (1, 9) | Nord |

- P0 joue en premier, puis P1, P2, P3, puis on revient à P0. Les joueurs
  éliminés sont sautés.
- Quatre actions sont possibles :

| Action | Effet | Conditions |
|---|---|---|
| `ROT_L` | rotation de 90° vers la gauche | toujours valide tant que le joueur est vivant et que c'est son tour |
| `ROT_R` | rotation de 90° vers la droite | idem |
| `MOVE` | avance d'une case dans la direction courante | la case de destination ne doit être ni un mur ni occupée par un char vivant |
| `FIRE` | tire dans la direction courante | touche le premier char vivant aligné avant un mur ; 1 dégât ; le tir s'arrête sur ce char |

- Un char à 0 HP est éliminé (`alive = 0`) et n'est plus une cible ni un
  obstacle pour `MOVE` (seuls les chars vivants bloquent).
- Le jeu se termine lorsqu'il reste au plus un char vivant. Le dernier char
  vivant est le vainqueur ; si aucun char ne survit, c'est un match nul.
- Commandes locales : `l`/`left`, `r`/`right`, `m`/`move`, `f`/`fire`,
  `s`/`state`, `h`/`help`, `q`/`quit`.

---

## 4. Protocole applicatif

### 4.1 Format des messages

Tous les messages tiennent sur **une ligne ASCII terminée par `\n`**, de 512
octets maximum. Les champs sont séparés par une espace. Le parseur refuse tout
champ manquant, supplémentaire, inconnu ou hors bornes.

| Message | Format |
|---|---|
| `HELLO` | `HELLO TANKDUEL/2 <id> <nplayers> <game_id> <map_id>` |
| `ACTION` | `ACTION <game_id> <turn> <player> <ROT_L\|ROT_R\|MOVE\|FIRE> <prev_hash>` |
| `ACK` | `ACK <game_id> <turn> <post_hash>` |
| `REJECT` | `REJECT <game_id> <turn> <player> <reason>` |
| `BYE` | `BYE <game_id>` |
| `STATE` | `STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <tank snapshots>` (spectateurs uniquement) |

- `turn` est un entier non signé sur 32 bits, **numéroté à partir de 0** :
  c'est le nombre d'actions déjà appliquées. La première action a donc `turn 0`.
- `prev_hash` et `post_hash` sont exactement 16 chiffres hexadécimaux minuscules
  (64 bits, zéros de tête compris).
- `player` doit être égal à l'identité de l'émetteur déduite du réseau : identifiant
  de la connexion TCP, ou couple (adresse IP, port) source UDP configuré comme
  pair. Un pair ne peut donc pas se faire passer pour un autre en changeant
  simplement le champ `player`.
- `map_id` identifie la carte partagée : `1` classique, `2` crossroads,
  `3` fortress, `4` aléatoire déterministe à partir de `game_id`.
- Raisons de `REJECT` émises par le programme : `not_your_turn`,
  `wrong_sequence`, `game_over`, `sender_mismatch`, `hash_mismatch`,
  `bad_player`, `dead_player`, `bad_action`, `blocked`.

Exemple réel de début de partie (2 joueurs, partie 101) :

```text
HELLO TANKDUEL/2 0 2 101 1
HELLO TANKDUEL/2 1 2 101 1
ACTION 101 0 0 MOVE 870b3166982dc989
ACK 101 0 755b12b3728bd870
```

### 4.2 Transport TCP

- Chaque pair écoute sur son propre `--port` (`bind`, `listen`).
- Pour éviter deux connexions entre la même paire de pairs sans désigner de
  serveur, la règle est : **l'identifiant le plus petit se connecte à
  l'identifiant le plus grand**, et le plus grand accepte. Pour N joueurs, on
  obtient exactement N(N−1)/2 connexions, sans doublon.
- La connexion sortante envoie `HELLO` dès `connect` ; le côté qui accepte lit
  ce `HELLO`, vérifie que l'identifiant correspond à un pair configuré, que
  `nplayers`, `game_id` et `map_id` sont identiques, puis répond par son propre
  `HELLO`.
  Un dépassement de délai (15 s en connexion/lecture, 20 s en acceptation) ou
  un `HELLO` incohérent interrompt le démarrage.
- Les messages sont ensuite découpés par ligne sur chaque connexion. Un EOF, une
  erreur socket ou une ligne trop longue est fatale.
- TCP garantit la livraison, mais l'`ACK` applicatif reste indispensable : il
  confirme que le pair a **appliqué** l'action et obtenu le même hash.

### 4.3 Transport UDP

UDP n'offre ni livraison, ni ordre, ni suppression des doublons. Ces fonctions
sont assurées par l'application :

- un datagramme contient exactement un message ; une source inconnue (adresse
  ou port non configuré) est ignorée ;
- le pair actif envoie `ACTION` à tous les pairs, puis **renvoie `ACTION` toutes
  les 300 ms** aux pairs qui n'ont pas encore acquitté ;
- l'attente complète est limitée à **30 secondes** ;
- chaque récepteur mémorise la dernière action appliquée. Si une copie identique
  arrive parce que l'`ACK` a été perdu, il ne réapplique pas l'action et renvoie
  l'`ACK` mémorisé, à condition que le hash courant soit toujours le hash
  mémorisé. Une copie altérée ou ancienne est refusée (`wrong_sequence`).

Les pairs UDP n'ont pas de `HELLO` de connexion. Si les cartes diffèrent, le
premier `ACTION` porte un `prev_hash` différent et le pair récepteur signale
`hash_mismatch` avant d'appliquer l'action.

### 4.4 Observateurs en lecture seule

Un joueur peut ouvrir un port TCP additionnel avec `--spectator-port`. La
commande `--spectate HOST:PORT` se connecte à ce flux. L'hôte envoie une ligne
`STATE` initiale puis un snapshot après chaque action. Chaque snapshot contient
la carte, l'ordre de jeu, les positions/directions/HP/états des quatre slots et
le hash ; le spectateur reconstruit la carte et vérifie ce hash avant affichage.
Il n'est pas un joueur P2P : il n'envoie aucune action ni aucun ACK et ne change
pas le nombre de joueurs ou les règles de consensus. Le flux est TCP, même pour
une partie UDP.

### 4.5 Déroulement d'un tour

```text
Pair actif A                       Pair B (récepteur)
     |                                   |
     |-- lit la commande, vérifie localement
     |-- applique localement, calcule post_hash
     |-- ACTION(game, turn, A, action, prev_hash) -->|
     |                                   |-- vérifie game_id, émetteur
     |                                   |-- vérifie doublon, fin de partie
     |                                   |-- vérifie turn puis prev_hash
     |                                   |-- vérifie les règles
     |                                   |-- applique, calcule post_hash
     |<-- ACK(game, turn, post_hash) ----|
     |-- compare post_hash au sien
     |-- attend l'ACK de tous les pairs
     |-- affiche [state] et redessine
```

En pseudo-état :

```text
ETAT_INITIAL -> (tour de P0)
  si current == moi : lire commande -> valider -> appliquer -> diffuser ACTION
                      -> attendre ACK de tous -> si tous égaux, tour suivant
  sinon             : attendre ACTION du joueur courant -> vérifier -> appliquer
                      -> envoyer ACK -> si c'est mon tour, passer en saisie
```

Tant qu'un pair attend les `ACK` de sa propre action, toute `ACTION` reçue est
refusée et il ne peut donc pas avancer avant que le tour soit confirmé par tous.
Les `ACK` et `REJECT` périmés (autre tour) sont ignorés.

### 4.6 Ordre de validation d'une `ACTION` reçue

1. `game_id` identique, sinon rejet silencieux.
2. `player` égal à l'émetteur réseau, sinon `REJECT sender_mismatch`.
3. Action identique à la dernière action appliquée (même tour, émetteur, action,
   `prev_hash`) : si l'état est exactement un tour en avance et que le hash
   courant correspond, renvoyer l'`ACK` ; sinon `REJECT wrong_sequence`.
4. Partie déjà terminée : `REJECT game_over`.
5. `turn` égal au tour local courant : sinon `REJECT wrong_sequence`.
6. `prev_hash` égal au hash local courant : sinon log `[DIVERGENCE]`, envoi de
   `REJECT hash_mismatch` et **arrêt du jeu**.
7. Règles déterministes (`game_validate`) : partie non finie, bon joueur, char
   vivant, action connue, case libre pour `MOVE` ; sinon `REJECT <raison>`.
8. Application, mémorisation de l'action, envoi de l'`ACK` avec le nouveau hash,
   journalisation et affichage du plateau.

Côté émetteur, après diffusion : tout `ACK` dont le `post_hash` diffère du hash
local déclenche `[DIVERGENCE]` et l'arrêt ; tout `REJECT` reçu pour l'échange en
cours arrête aussi le jeu ; un délai dépassé, un `BYE` ou une déconnexion
également. Le programme ne masque donc jamais un désaccord.

---

## 5. Cohérence des états et détection de divergence

### 5.1 Contenu du hash

`game_hash` calcule un hachage 64 bits de style FNV-1a (base
`1469598103934665603`, nombre premier `1099511628211`) sur une suite d'octets
fixe :

1. l'étiquette `0x54414e4b` (« TANK »), `nplayers`, `game_id`, `turn`,
   `current`, `finished`, `winner + 1` ;
2. pour les quatre emplacements de chars (y compris les emplacements inutilisés) :
   `x + 1`, `y + 1`, `dir`, `hp`, `alive` ;
3. toutes les cases du plateau, ligne par ligne.

Les entiers de 32 bits sont introduits octet de poids fort en premier. Le
résultat est affiché sur 16 chiffres hexadécimaux. Ce n'est **pas** un hachage
cryptographique : c'est une somme de contrôle de cohérence. Elle détecte une
divergence accidentelle ou une implémentation différente ; elle ne prouve pas
l'authenticité d'un message.

### 5.2 Chaîne de confiance

Chaque `ACTION` contient le hash de l'état **avant** l'action (`prev_hash`).
Chaque récepteur vérifie qu'il possède exactement cet état avant d'appliquer.
Chaque `ACK` contient le hash **après** l'action (`post_hash`). L'émetteur
compare ce hash au sien. On obtient une chaîne :

```text
H0 --(action 0)--> H1 --(action 1)--> H2 --(action 2)--> ... --> Hn
```

Si un pair applique une action différente, son hash suivant diffère : soit il
refuse l'action suivante par `hash_mismatch`, soit l'émetteur constate un
`post_hash` différent dans l'`ACK`. Dans les deux cas, le message
`[DIVERGENCE]` affiche les deux valeurs et le jeu s'arrête avec le code de
sortie 1.

### 5.3 Ce que le mécanisme couvre et ne couvre pas

- Il détecte une règle mal appliquée, un état local altéré, une action forgée
  incohérente, une désynchronisation ou un bug d'implémentation.
- Il ne peut pas empêcher un attaquant qui connaît l'état de fabriquer une
  action **cohérente** avec la chaîne : le hash n'est pas authentifié. C'est
  précisément l'objet du scénario 7.1.
- En cas de divergence, le programme s'arrête : il n'y a ni rollback ni
  resynchronisation automatique. C'est un choix assumé pour que le problème soit
  visible et pour rester dans le périmètre du projet.

---

## 6. Tests et résultats

### 6.1 Tests unitaires

Commande : `make test`. Le programme de test vérifie l'état initial, les règles
de validation, les déplacements bloqués, les tirs, l'élimination, l'ordre de jeu
à 3 et 4 joueurs, les quatre modes de carte et leur reproductibilité, le hash,
l'aller-retour des messages de jeu et des snapshots, ainsi que le refus
d'entrées malformées.

Résultat réellement obtenu sur la machine de développement :

```text
All 286 unit checks passed.
```

### 6.2 Tests d'intégration multi-processus

Commande : `make integration`. Le script Python lance de vrais processus
`./tank_battle` sur `127.0.0.1`, envoie les commandes sur leur entrée standard
et lit leurs sorties. Il vérifie qu'après chaque tour tous les pairs annoncent
le même hash, teste les cartes non classiques et reçoit un snapshot spectateur.

État de validation :

| Test | Transport | Joueurs | Durée | Résultat | Statut |
|---|---|---|---|---|---|
| Tests unitaires | local | — | 286 vérifications | réussite | vérifié |
| Partie complète | TCP | 2 | 13 actions | ancien hash de référence `4197d8a8d1555ef4` | à revalider |
| Partie complète | UDP | 2 | 13 actions | ancien hash de référence `4197d8a8d1555ef4` | à revalider |
| Convergence | TCP | 4 | 9 tours, crossroads | à relever après `make integration` | à exécuter |
| Convergence | UDP | 3 | 7 tours, random | à relever après `make integration` | à exécuter |
| Snapshot observateur | TCP feed | 2 joueurs + 1 observateur | 1 tour, fortress | comparer le hash au pair | à exécuter |

La suite d'intégration a été étendue aux cartes et au flux observateur, mais
n'a pas été relancée après ces changements. Exécutez `make check` et remplacez
les statuts en attente par les sorties réellement observées avant la remise.

Références de la version précédente, à confirmer en exécutant la nouvelle
suite :

- Le hash initial d'une partie à 2 joueurs (identique quel que soit le
  transport) est `870b3166982dc989`.
- Les deux parties complètes à 2 joueurs jouent exactement la même séquence
  (`m m m m m m r m m m f l f`) : TCP et UDP aboutissent au **même hash final**,
  ce qui vérifie que le transport ne change pas les règles.
- Les tests 4 joueurs TCP et 3 joueurs UDP sont des tests de **convergence
  partielle** : ils enchaînent des rotations sur 9 et 7 tours pour vérifier que
  tous les pairs restent alignés. Ce ne sont pas des parties complètes. Les
  règles de combat à 3 et 4 joueurs sont couvertes par les tests unitaires.

Ancien extrait de sortie (ne remplace pas les nouveaux résultats de `make check`) :

```text
[TEST] TCP 2-player full game
  initial state hash (all peers): 870b3166982dc989
  turn  0: P0 MOVE  -> 755b12b3728bd870
  ...
  turn 12: P0 FIRE  -> 4197d8a8d1555ef4
  PASS: all peers exited 0; winner P0; final hash 4197d8a8d1555ef4
```

La ligne intermédiaire du tour 0 est un exemple réel du hash après le premier
`MOVE` ; les lignes `...` remplacent les autres tours, non recopiés ici.

### 6.3 Captures d'écran à ajouter

Aucune capture d'écran n'est stockée dans ce dépôt. Produisez-les sur votre
machine et remplacez les blocs ci-dessous par les images correspondantes.

```text
[CAPTURE D'ÉCRAN 1 — À INSÉRER]
Deux terminaux côte à côte : partie TCP à 2 joueurs, plateau initial affiché
et hash initial 870b3166982dc989 visible dans les deux terminaux.
```

```text
[CAPTURE D'ÉCRAN 2 — À INSÉRER]
Même partie TCP après quelques actions : lignes [send], [action], [ack],
[state], plateau courant et hash identique dans les deux terminaux.
```

```text
[CAPTURE D'ÉCRAN 3 — À INSÉRER]
Partie UDP à 2 joueurs, avec au moins une ligne [duplicate] ou [state]
montrant la convergence des deux pairs.
```

```text
[CAPTURE D'ÉCRAN 4 — À INSÉRER]
Sortie de « make test » puis « make integration » montrant les réussites.
```

```text
[CAPTURE D'ÉCRAN 5 — À INSÉRER]
Partie à 3 ou 4 joueurs sur une même machine (ou plusieurs machines du réseau
de TP), avec les hash identiques sur chaque terminal.
```

```text
[CAPTURE D'ÉCRAN 6 — À INSÉRER]
Vue ncurses du spectateur, sans saisie de tour, affichant la même carte et le
même hash que les joueurs.
```

---

## 7. Captures et analyse Wireshark

> **État actuel :** aucune capture `.pcapng` n'a été produite dans
> l'environnement de rédaction. Cette section décrit la procédure exacte et ce
> qu'il faut relever ; elle ne prétend pas analyser une capture déjà réalisée.
> Ajoutez vos propres fichiers dans `captures/` et complétez les tableaux.

### 7.1 Procédure de capture

1. Créer le dossier : `mkdir -p captures`.
2. Lancer la capture sur l'interface de boucle locale `lo` (ou sur l'interface
   du réseau de TP pour deux machines) :

```bash
# TCP : partie à 2 joueurs sur les ports 5000 et 5001
sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" -w captures/tcp-demo.pcapng

# UDP : partie à 2 joueurs sur les ports 6000 et 6001
sudo tshark -i lo -f "udp port 6000 or udp port 6001" -w captures/udp-demo.pcapng

# Flux observateur TCP optionnel sur le port 5102
sudo tshark -i lo -f "tcp port 5102" -w captures/spectator-demo.pcapng
```

3. Dans deux autres terminaux, lancer les deux pairs (voir `Readme.txt`), jouer
   plusieurs actions dont au moins un `MOVE` et un `FIRE`, puis quitter avec
   `q` ou laisser la partie se terminer.
4. Arrêter `tshark` avec `Ctrl+C`, puis ouvrir le fichier dans Wireshark :
   `wireshark captures/tcp-demo.pcapng`.
5. Pour UDP, il est utile de lancer aussi une capture avec perte volontaire
   d'un datagramme (par exemple avec `tc netem` sur une interface de test) afin
   d'observer les retransmissions à 300 ms et les `[duplicate]`. Ne modifiez pas
   la configuration réseau des machines du campus sans autorisation.

### 7.2 Filtres d'affichage utiles

```text
tcp.port == 5000 || tcp.port == 5001
udp.port == 6000 || udp.port == 6001
tcp.flags.syn == 1 || tcp.flags.fin == 1 || tcp.flags.reset == 1
frame contains "ACTION"
frame contains "ACK"
frame contains "HELLO"
frame contains "STATE"
```

Wireshark ne connaît pas le protocole `TANKDUEL/2` : le payload apparaît dans
« Data » (UDP) ou dans le flux TCP. Pour lire un échange complet :
`Analyze → Follow → TCP Stream` en TCP ; pour UDP, sélectionner chaque
datagramme et lire le champ « Data ».

### 7.3 Ce qu'il faut décrire dans l'analyse

Complétez un tableau par capture, avec des numéros de trames réellement lus
dans votre fichier (les valeurs ci-dessous sont volontairement laissées vides) :

| N° trame | Temps | Source → destination | Protocole | Longueur | Contenu applicatif | Rôle |
|---|---|---|---|---|---|---|
| | | | | | | |
| | | | | | | |

Points à faire apparaître :

- **TCP** : les trois segments du handshake (`SYN`, `SYN-ACK`, `ACK`), puis
  l'échange `HELLO` dans les deux sens, puis les `ACTION` suivis des `ACK`.
  Vérifier que la connexion va bien du plus petit identifiant vers le plus grand.
  Montrer que le payload est lisible en clair et que la taille de chaque
  message correspond au format (une ligne ASCII).
- **UDP** : chaque datagramme est un message complet, sans handshake ni numéro
  de séquence UDP. Montrer un `ACTION` et l'`ACK` correspondant, puis, si vous
  avez provoqué une perte, le même `ACTION` réémis environ 300 ms plus tard et
  la ligne `[duplicate]` dans le terminal du récepteur.
- **Cohérence** : pour un même tour, recopier `prev_hash` et `post_hash` lus
  dans la capture et les comparer aux lignes `[send]`, `[action]` et `[state]`
  des terminaux. Le hash de l'`ACK` doit être identique au hash `[send]` de
  l'émetteur.
- **Observateur** : relever le snapshot `STATE` TCP et comparer son hash, son
  numéro de tour et le champ de carte avec l'état P2P affiché. Ce flux est
  distinct du transport de jeu (il reste TCP pour une partie UDP).
- **Fin de partie** : montrer l'absence de message de résultat : chaque pair
  déduit la fin de partie localement après la dernière action, ce qui est
  cohérent avec l'absence de serveur central.

### 7.4 Emplacements pour les captures

```text
[CAPTURE WIRESHARK 1 — À INSÉRER]
Vue Wireshark de la capture TCP : handshake, HELLO, ACTION et ACK visibles.
```

```text
[CAPTURE WIRESHARK 2 — À INSÉRER]
« Follow TCP Stream » montrant le dialogue complet en ASCII.
```

```text
[CAPTURE WIRESHARK 3 — À INSÉRER]
Vue Wireshark de la capture UDP : un ACTION, son ACK, et éventuellement une
retransmission à 300 ms.
```

---

## 8. Scénarios d'exploitation

> **Cadre et éthique.** Ces scénarios sont destinés à un **laboratoire isolé**
> (machines virtuelles ou réseau privé du binôme), pour comprendre les limites
> du protocole. Ils n'ont **pas** été exécutés dans l'environnement de
> rédaction et aucune capture d'attaque n'est fournie. Ne les testez jamais sur
> le réseau de l'université ni sur des machines qui ne vous appartiennent pas.
> Les adresses et numéros de trames sont à relever dans vos propres captures.

Le modèle de menace est celui d'un réseau local partagé : un attaquant passif
peut observer le trafic (port miroir, hub, Wi-Fi ouvert) ; un attaquant actif
peut se placer sur le chemin (ARP spoofing sur un réseau de laboratoire) ou
usurper une source UDP.

### 8.1 Scénario 1 — Injection d'une `ACTION` UDP forgée (usurpation du pair actif)

**Objectif.** Faire appliquer une action qui n'a pas été choisie par le joueur
actif, puis provoquer une désynchronisation ou un déni de service.

**Pourquoi c'est possible.** En UDP, l'identité de l'émetteur est déduite du
couple (IP source, port source). Rien n'authentifie ce couple. De plus,
`turn`, `prev_hash` et l'action sont visibles en clair : un attaquant qui a
observé le trafic connaît l'état courant et peut fabriquer un message valide au
sens des règles.

**Matériel de laboratoire.** Trois pairs P0, P1, P2 sur un réseau privé (par
exemple un réseau host-only ou un commutateur de labo), et une machine
attaquante sur le même segment. On suppose que l'attaquant peut observer le
trafic et envoyer des datagrams avec une adresse source usurpée (Scapy ou raw
socket). Sur un réseau commuté, il doit d'abord s'interposer (par exemple par
ARP spoofing dans le labo) pour voir les échanges et pouvoir retarder les
paquets.

**Étapes.**

1. Lancer une partie UDP à 3 joueurs, partie 101, identifiants 0, 1 et 2.
   L'attaquant capture le trafic (`udp port 6000 or ...`). Il repère le tour
   courant `t`, le joueur actif `A`, et le dernier hash `H_t` (visible dans le
   dernier `ACK`/`ACTION` ou calculable depuis l'état initial et les actions).
2. Attendre le début du tour de `A` et se placer sur le chemin : retarder ou
   retenir le datagramme `ACTION` authentique de `A` sans le laisser parvenir
   aux récepteurs. Les récepteurs sont alors dans l'état d'attente
   (`WAIT_REMOTE`).
3. Construire une action **légale** pour `A` dans l'état `H_t`, par exemple un
   `FIRE` si le canon de `A` est aligné, ou un `MOVE` vers une case libre. Le
   message a la forme :

```text
ACTION 101 <t> <A> FIRE <H_t>
```

4. Envoyer ce datagramme aux récepteurs B et C avec l'adresse IP et le port UDP
   de `A` comme source. Chaque récepteur :
   - identifie `A` d'après la source ;
   - voit `turn == t`, `prev_hash == H_t` et une action légale ;
   - applique l'action forgée, calcule un nouveau hash `H'_t` et envoie son
     `ACK` à `A`.
5. `A`, de son côté, a déjà appliqué sa vraie action (hash `H_t`) et attend les
   `ACK`. Les `ACK` reçus contiennent `H'_t` au lieu de `H_t` : `A` affiche
   `[DIVERGENCE]` et s'arrête. Si l'attaquant retient aussi les `ACK`
   destinés à `A`, celui-ci finit par expirer après 30 s. Les récepteurs ont
   alors un état que `A` n'a jamais eu.
6. Si le tour suivant appartient à B ou C, celui-ci peut continuer sur l'état
   forgé ; `A` est sorti ou en attente. Le jeu n'est plus cohérent.

**Preuves à relever.** Dans Wireshark, deux datagrammes UDP provenant de la
même source (IP et port de `A`) pour le même `turn` et le même `prev_hash` mais
avec des actions différentes ; des `ACK` portant un `post_hash` différent de
celui du `[send]` de `A` ; dans les terminaux, `[DIVERGENCE]` chez `A` et
`[action]` chez B/C pour une action que `A` n'a pas tapée.

**Limites de l'attaque.** Si le message forgé arrive après que `A` a diffusé sa
vraie action, les récepteurs ne sont plus dans `WAIT_REMOTE` : ils sont dans
`WAIT_ACKS`, refusent toute `ACTION` (`not_your_turn` ou `wrong_sequence`) et
ne l'appliquent pas. L'attaquant doit donc gagner la course ou retenir le
paquet authentique. Une action illégale (case bloquée, mauvais tour) est
refusée par `game_validate` ou par le contrôle de séquence.

**Mitigation.** Ajouter un code d'authentification de message (HMAC-SHA256 avec
une clé pré-partagée entre les joueurs) calculé sur tous les champs,
incluant `game_id`, `turn`, `player`, l'action et `prev_hash`. Sans la clé,
l'attaquant ne peut plus forger un message accepté. Mieux encore : échanger
des clés de session par un handshake authentifié, utiliser DTLS, et ajouter un
nonce par tour pour empêcher tout rejeu.

### 8.2 Scénario 2 — Écoute passive et reconstruction complète du plateau

**Objectif.** Suivre la partie en temps réel sans être joueur, connaître la
position, la direction et les points de vie de chaque char, et exploiter cette
information (avantage de jeu, ciblage, ou préparation de l'attaque 8.1).

**Pourquoi c'est possible.** Tous les messages sont en ASCII et non chiffrés.
Chaque `ACTION` contient le joueur, l'action, le numéro de tour et le hash de
l'état précédent. Le plateau initial est déterminé par `map_id` ; pour
`random`, le `game_id` fournit une graine reproductible que les captures HELLO
et les hash permettent de vérifier.

**Étapes.**

1. Capturer le trafic d'une partie à 2 joueurs avec `tshark` ou Wireshark
   (filtre `tcp.port == 5000 || tcp.port == 5001` ou les ports UDP).
2. Extraire les lignes `ACTION` de la capture, par exemple avec :

```bash
tshark -r captures/tcp-demo.pcapng -Y 'frame contains "ACTION"' \
       -T fields -e tcp.srcport -e data.text
```

   (Pour UDP, remplacer `tcp.srcport` par `udp.srcport` ; selon la version de
   `tshark`, le payload peut être dans `tcp.payload` ou `udp.payload` et se
   convertir en texte ASCII.)
3. Rejouer les actions dans l'ordre des `turn` avec le même code de règles
   (`game.c`) ou un script équivalent : `game_init`, puis `game_apply` pour
   chaque action. On obtient le plateau courant. On peut vérifier chaque étape
   en comparant le hash calculé avec le `prev_hash` de l'action suivante.
4. L'attaquant connaît alors en permanence l'état exact du jeu, y compris les
   informations que le terminal d'un joueur n'affiche qu'à son tour. Il peut
   conseiller un joueur, préparer un tir, ou calculer le `prev_hash` exact
   nécessaire au scénario 8.1.

**Preuves à relever.** Capture montrant les charges utiles lisibles ; tableau
comparant le plateau reconstruit par script et le plateau affiché par un pair ;
concordance des hash à chaque tour. Aucune altération du trafic n'est
nécessaire : l'attaque est purement passive et donc difficile à détecter.

**Mitigation.** Chiffrement du transport (TLS pour TCP, DTLS pour UDP) avec des
clés de session, ou chiffrement applicatif authentifié. Une simple
obfuscation (encodage Base64, XOR) ne suffit pas. Limiter aussi la journalisation
des actions sensibles sur les machines des joueurs.

### 8.3 Scénario 3 — Réinitialisation TCP forcée (déni de service)

**Objectif.** Couper une connexion TCP entre deux pairs en cours de partie et
empêcher la fin du jeu.

**Pourquoi c'est possible.** Le programme traite toute déconnexion comme une
erreur fatale : il n'y a ni reconnexion, ni tolérance à la perte d'un pair. Un
segment `RST` injecté avec les bons paramètres met fin à la connexion côté
noyau.

**Étapes.**

1. Se placer sur le chemin entre deux pairs TCP (laboratoire isolé, par exemple
   avec ARP spoofing et redirection IP). Sans position sur le chemin, il faut
   deviner le numéro de séquence initial, ce qui est difficile avec des piles
   modernes ; le scénario suppose donc un attaquant on-path.
2. Observer dans Wireshark une connexion entre P0 (port 5000) et P1 (port
   5001). Relever les adresses IP, les ports, et le numéro de séquence `seq`
   attendu dans le sens P0 → P1 (le numéro de séquence du dernier segment
   envoyé par P0, ou le numéro d'acquittement du dernier segment de P1). Relever
   aussi la fenêtre de réception annoncée.
3. Fabriquer un segment TCP `RST` avec les mêmes adresses et ports, un numéro
   de séquence se trouvant dans la fenêtre attendue, et l'envoyer à P1. Avec
   Scapy, la trame ressemble à :

```text
IP(src=P0, dst=P1) / TCP(sport=5000, dport=5001, flags="R", seq=<seq_attendu>)
```

4. Le noyau de P1 ferme la connexion. Le programme de P1 lit un EOF et affiche
   `[error] connection lost while waiting for P...`, puis s'arrête avec le code
   1. Le pair P0 voit l'autre connexion se fermer ou expire en attendant un
   `ACK`. Comme aucun mécanisme de reprise n'existe, la partie est perdue pour
   tous les joueurs.
5. Variante : envoyer des `RST` vers toutes les connexions du graphe pour
   interrompre une partie à 3 ou 4 joueurs.

**Preuves à relever.** Dans Wireshark, segment `RST` dont l'émetteur ne
correspond pas à une fermeture normale (pas de `FIN` préalable), puis `EOF` et
message d'erreur dans le terminal. Comparer avec une fin normale par `BYE`.

**Mitigation.** TLS n'empêche pas un `RST` injecté sur le chemin, mais il
protège l'intégrité des données et permet de détecter une altération. Contre le
déni de service : filtrage réseau, TCP-AO/MD5 dans un contexte approprié,
détection des `RST` anormaux, et surtout une politique de reprise applicative
(reconnexion, message `RESUME` avec numéro de tour, exclusion ou remplacement
d'un joueur). Cette reprise devrait elle-même être authentifiée pour ne pas
ouvrir une nouvelle attaque.

### 8.4 Autres constats et rejeu

- **Rejeu d'anciennes actions** : un `ACTION` capturé puis renvoyé plus tard est
  refusé par le contrôle de `turn` (`wrong_sequence`) ou par le cache des
  doublons. Le rejeu simple ne suffit donc pas à rejouer un coup ; en revanche,
  le scénario 8.1 montre qu'une action **fraîche** forgée avec le bon
  `prev_hash` passe.
- **Faux `ACK`** : en UDP, un attaquant qui peut usurper l'adresse d'un pair
  peut envoyer un `ACK` avec le bon `post_hash` et faire croire à l'émetteur que
  le pair a confirmé, alors que celui-ci n'a rien reçu. L'émetteur avance alors
  sans le récepteur. Cela illustre que l'`ACK` n'est pas authentifié.
- **Faux `REJECT`** : un `REJECT` forgé pour l'échange en cours arrête
  immédiatement l'émetteur ; c'est un déni de service très simple si la source
  du message peut être usurpée ou si l'attaquant est sur le chemin.

---

## 9. Limites du projet et améliorations possibles

| Limite | Conséquence | Amélioration envisageable |
|---|---|---|
| Pas d'authentification | usurpation d'un pair, faux `ACK`/`REJECT`, injection | HMAC par message avec clé pré-partagée ou signatures par joueur |
| Pas de chiffrement | observation complète du plateau | TLS (TCP), DTLS (UDP) ou chiffrement applicatif authentifié |
| Hash non cryptographique | pas de preuve d'authenticité ; un attaquant peut calculer le hash | hash authentifié (HMAC) ou signature des actions |
| Aucune reprise après incident | un `RST`, un `BYE` ou un timeout termine la partie | protocole de reprise avec état de tour et quorum |
| Arrêt sur divergence | jeu interrompu, pas de réconciliation | négociation d'un état de référence ou redémarrage explicite |
| Pas de traversée NAT | limite l'usage à un même réseau ou à des ports redirigés | STUN/TURN, ou échange d'adresses via un rendez-vous non centralisé |
| Identifiants fixes par arguments | pas de découverte automatique des pairs | annuaire local, multicast de découverte (avec authentification) |
| Interface terminal | pas de souris ni d'animation de déplacement | interface graphique SDL, sans changer le protocole |

Le projet atteint donc le périmètre demandé : jeu pair à pair jouable, protocole
spécifié, cohérence vérifiée et divergence détectable, avec une base saine pour
les extensions de sécurité.

---

## 10. Conclusion

Tank Duel P2P est un jeu de chars tour par tour entièrement décentralisé : chaque
pair conserve l'état complet, diffuse ses actions et vérifie celles des autres.
Le même code fonctionne en TCP et en UDP, de 2 à 4 joueurs avec des
observateurs passifs, propose trois cartes conçues et une carte aléatoire
déterministe, et les tests
automatisés montrent que les pairs convergent vers le même hash, y compris
entre TCP et UDP pour une même partie. Le caractère volontairement non
authentifié du protocole permet l'analyse Wireshark et les scénarios
d'exploitation demandés ; les mitigations proposées (HMAC, TLS/DTLS, reprise
authentifiée) montrent le chemin vers une version sûre.

---

## Annexe A — Commandes utiles

```bash
make                       # compile ./tank_battle
make test                  # 286 vérifications unitaires
make integration           # tests multi-processus TCP/UDP
make check                 # les deux
make clean                 # nettoie les fichiers générés

# Aide du programme
./tank_battle --help

# Exemple TCP à 2 joueurs (deux terminaux)
./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
              --peer 1=127.0.0.1:5001
./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
              --peer 0=127.0.0.1:5000

# Exemple UDP à 2 joueurs (deux terminaux)
./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
              --peer 1=127.0.0.1:6001
./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
              --peer 0=127.0.0.1:6000

# Exemple spectateur, avec --spectator-port 5102 sur le pair hôte
./tank_battle --spectate 127.0.0.1:5102
```

## Annexe B — Liste de vérification avant remise

- [ ] Le jeu « Tank battle » est confirmé sur le tableur partagé de l'énoncé.
- [ ] Les noms, prénoms et numéros étudiants sont complétés dans `README.md`,
      `Readme.txt` et ce rapport.
- [ ] `make clean && make check` réussit sur une machine de TP.
- [ ] Les captures d'écran 1 à 6 sont insérées dans le § 6.3.
- [ ] Les captures Wireshark TCP et UDP sont ajoutées dans `captures/` et
      analysées dans les tableaux du § 7.
- [ ] Les scénarios d'exploitation ont été rejoués en laboratoire isolé et les
      preuves (trames, journaux) sont jointes, ou à défaut clairement marqués
      comme non exécutés.
- [ ] Le dépôt GitHub contient les sources, le `Makefile`, `Readme.txt`, les
      documents et le rapport au format demandé par l'enseignant.
