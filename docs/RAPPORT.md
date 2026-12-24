# Rapport de projet — Tank Duel P2P

**Projet Reseaux 2026–2027 — Jeu en reseau pair a pair**

| | |
|---|---|
| Binome membre 1 | _[Nom, prenom, numero etudiant]_ |
| Binome membre 2 | _[Nom, prenom, numero etudiant]_ |
| Jeu choisi | Tank Duel P2P (bataille de chars tour par tour) |
| Depot | `https://github.com/CodingAdventuror/tank-battle` |
| Date de remise | _[a completer]_ |

> **A completer avant la remise.** Ce document contient les parties redigees, les
> resultats de tests reellement obtenus et des emplacements clairement marques
> pour vos captures d'ecran et vos captures Wireshark. Aucune capture reseau ni
> capture d'ecran n'est fournie dans le depot : elles doivent etre produites sur
> votre machine. Remplacez aussi les noms ci-dessus.
>
> **Verification obligatoire :** deux binomes ne peuvent pas choisir le meme jeu.
> Verifiez que « Tank battle » est bien reserve a votre binome sur le tableur
> partage lie dans l'enonce avant de rendre le projet.

---

## 1. Objectifs et respect du cahier des charges

Le projet demande un jeu en reseau **pair a pair**, sans serveur central. Chaque
participant lance le meme programme, qui joue a la fois le role de client et de
serveur. Le jeu retenu est un combat de chars au tour par tour dans un terminal
Linux, ecrit en C11.

| Exigence de l'enonce | Realisation dans le projet |
|---|---|
| Un programme par pair, a la fois serveur et client | `./tank_battle` : chaque pair ecoute sur son port et se connecte (ou envoie) vers les autres |
| Aucun serveur central | Pas de coordinateur : graphe complet de pairs ; l'ordre de tour est fixe par les identifiants |
| Pairs trouves par arguments IP/port | `--id`, `--port`, `--peer ID=HOST:PORT` (un `--peer` par autre pair) |
| Chaque pair conserve et affiche son etat local | `GameState` local, plateau redessine et hash d'etat affiche apres chaque action |
| Actions tour par tour, diffusees par le pair actif | Un seul pair agit par tour ; il diffuse `ACTION` a tous les autres |
| Verification par les recepteurs (regles + tour de l'emetteur) | `game_validate` + controle d'identite, de sequence, de hash et de tour |
| Etats locaux identiques, divergence detectable | Chaine de hachage (`prev_hash`), `ACK` avec `post_hash`, messages `[DIVERGENCE]` et arret du jeu |
| Implementation Linux en C, 2 pairs en TCP puis UDP | C11, sockets POSIX, meme protocole applicatif pour TCP et UDP |
| Extension vers plusieurs pairs et spectateurs | 2 a 4 joueurs P2P ; un observateur recoit un flux d'etat TCP en lecture seule |
| Captures et analyse Wireshark | Procedure de capture, filtres et grille d'analyse au § 6 |
| Au moins deux scenarios d'exploitation detailles | Trois scenarios detailles au § 7 |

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

Le jeu est volontairement **deterministe** : a partir du meme etat initial et de
la meme suite d'actions, chaque pair calcule exactement le meme etat. Le reseau
ne transmet donc que les actions et les hash de controle, pas le plateau complet.

### 2.2 Fichiers

| Fichier | Role |
|---|---|
| `src/game.h`, `src/game.c` | Types du jeu, quatre modes de carte, regles, validation, hash et rendu texte |
| `src/protocol.h`, `src/protocol.c` | Structures `Message`, formatage et analyse stricte des messages de jeu et d'observation |
| `src/net.h`, `src/net.c` | Configuration reseau, topologie TCP, `HELLO`, sockets UDP, sondage `poll`, tampons de reception par pair |
| `src/spectator.h`, `src/spectator.c` | Flux TCP de snapshots d'etat en lecture seule |
| `src/ui.h`, `src/ui.c` | Interface ncurses coloree, saisie clavier, journal de partie et mode ASCII |
| `src/main.c` | Analyse des arguments, boucle de jeu, tour local, attente des actions distantes, attente des `ACK`, detection de divergence |
| `tests/test_game.c` | Tests unitaires C (regles, hash, aller-retour du protocole, entrees malformees) |
| `tests/integration.py` | Lance de vrais pairs sur la boucle locale et verifie leur convergence |
| `Makefile` | Compilation `-std=c11 -Wall -Wextra -Wpedantic -Wshadow -O2` et cibles de test |
| `Readme.txt` | Notice de compilation et d'utilisation demandee par l'enonce |
| `README.md` | Presentation du projet pour GitHub |
| `docs/PROTOCOL.md` | Specification complete du protocole et de la coherence |
| `docs/RAPPORT.md` | Le present rapport |

### 2.3 Choix techniques

- **C11 et sockets POSIX** : le reseau ne requiert aucune bibliotheque tierce.
- **Interface ncurses** : plateau agrandi, coordonnees, couleurs par joueur,
  etat des chars, points de vie et journal. `--plain-ui` conserve un mode texte
  pour les tests automatises et les terminaux sans ncurses.
- **Cartes deterministes** : trois cartes dessinees a la main et une carte
  generee de facon symetrique a partir de l'identifiant de partie.
- **Spectateurs passifs** : un pair peut publier des snapshots via un port TCP
  supplementaire ; l'observateur ne joue pas et ne vote pas sur les ACK.
- **Protocole en lignes ASCII** : facile a deboguer, a capturer dans Wireshark
  et a exploiter dans le cadre de l'analyse de securite demandee.
- **Tour par tour** : un seul emetteur a la fois, ce qui simplifie la coherence
  et correspond au vocabulaire de l'enonce.
- **2 a 4 joueurs et observateurs** : plusieurs vrais joueurs participent au
  graphe P2P ; les spectateurs suivent un flux de lecture separe.

---

## 3. Regles du jeu

- Plateau de 11 × 11 cases. La bordure est solide, les murs dependent de la
  carte choisie et restent symetriques afin de preserver des departs equilibres.
  Les cartes disponibles sont `classic`, `crossroads`, `fortress` et `random`.
  Cette derniere est generee de maniere deterministe depuis `--game`, ce qui
  garantit que tous les pairs chargent la meme geometrie. Les placements de
  depart sont :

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

- Chaque char possede 2 points de vie (HP) et commence dans un coin. Le drapeau
  de chaque joueur se trouve sur sa case de depart :

| Joueur | Base et drapeau |
|---|---|
| P0 | (1, 1) |
| P1 | (9, 9) |
| P2 | (9, 1) |
| P3 | (1, 9) |

- P0 joue en premier, puis P1, P2, P3, puis on revient a P0. Les joueurs
  elimines sont sautes.
- Les commandes sont directionnelles, sans rotation :

| Action | Effet | Conditions |
|---|---|---|
| `MOVE_UP`, `MOVE_RIGHT`, `MOVE_DOWN`, `MOVE_LEFT` | deplacement d'une case dans la direction indiquee | un mur bloque ; un contact avec un char consomme le tour sans deplacer le char |
| `FIRE_UP`, `FIRE_RIGHT`, `FIRE_DOWN`, `FIRE_LEFT` | tir rectiligne dans la direction indiquee | le tir s'arrete au premier mur, char vivant ou drapeau adverse |

- Un char a 0 HP est elimine (`alive = 0`) et n'est plus une cible ni un
  obstacle au deplacement.
- Un tir qui atteint un drapeau adverse le detruit et elimine son proprietaire.
  Si plusieurs joueurs sont encore en jeu, la partie continue sans ce joueur.
- Un deplacement sur un drapeau adverse affiche un message sans le capturer.
- Le jeu se termine lorsqu'il reste au plus un joueur vivant. Le dernier
  joueur vivant est le vainqueur ; si aucun ne survit, c'est un match nul.
- Apres la fin, l'ecran ncurses reste affiche jusqu'a Entree ou `Q`.
- Commandes locales : deplacement avec les fleches ou `W/A/S/D`, tirs avec
  `I/J/K/L` (haut/gauche/bas/droite), `h` pour l'aide et `q` pour quitter.

---

## 4. Protocole applicatif

### 4.1 Format des messages

Tous les messages tiennent sur **une ligne ASCII terminee par `\n`**, de 512
octets maximum. Les champs sont separes par une espace. Le parseur refuse tout
champ manquant, supplementaire, inconnu ou hors bornes.

| Message | Format |
|---|---|
| `HELLO` | `HELLO TANKDUEL/4 <id> <nplayers> <game_id> <map_id>` |
| `ACTION` | `ACTION <game_id> <turn> <player> <MOVE_UP\|MOVE_RIGHT\|MOVE_DOWN\|MOVE_LEFT\|FIRE_UP\|FIRE_RIGHT\|FIRE_DOWN\|FIRE_LEFT> <prev_hash>` |
| `ACK` | `ACK <game_id> <turn> <post_hash>` |
| `REJECT` | `REJECT <game_id> <turn> <player> <reason>` |
| `BYE` | `BYE <game_id>` |
| `STATE` | `STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <snapshots chars et drapeaux>` (spectateurs uniquement) |

- `turn` est un entier non signe sur 32 bits, **numerote a partir de 0** :
  c'est le nombre d'actions deja appliquees. La premiere action a donc `turn 0`.
- `prev_hash` et `post_hash` sont exactement 16 chiffres hexadecimaux minuscules
  (64 bits, zeros de tete compris).
- `player` doit etre egal a l'identite de l'emetteur deduite du reseau : identifiant
  de la connexion TCP, ou couple (adresse IP, port) source UDP configure comme
  pair. Un pair ne peut donc pas se faire passer pour un autre en changeant
  simplement le champ `player`.
- `map_id` identifie la carte partagee : `1` classique, `2` crossroads,
  `3` fortress, `4` aleatoire deterministe a partir de `game_id`.
- Raisons de `REJECT` emises par le programme : `not_your_turn`,
  `wrong_sequence`, `game_over`, `sender_mismatch`, `hash_mismatch`,
  `bad_player`, `dead_player`, `bad_action`, `blocked`.

Exemple reel de debut de partie (2 joueurs, partie 101) :

```text
HELLO TANKDUEL/4 0 2 101 1
HELLO TANKDUEL/4 1 2 101 1
ACTION 101 0 0 MOVE_RIGHT <hash_initial>
ACK 101 0 <hash_apres_action>
```

### 4.2 Transport TCP

- Chaque pair ecoute sur son propre `--port` (`bind`, `listen`).
- Pour eviter deux connexions entre la meme paire de pairs sans designer de
  serveur, la regle est : **l'identifiant le plus petit se connecte a
  l'identifiant le plus grand**, et le plus grand accepte. Pour N joueurs, on
  obtient exactement N(N−1)/2 connexions, sans doublon.
- La connexion sortante envoie `HELLO` des `connect` ; le cote qui accepte lit
  ce `HELLO`, verifie que l'identifiant correspond a un pair configure, que
  `nplayers`, `game_id` et `map_id` sont identiques, puis repond par son propre
  `HELLO`.
  Un depassement de delai (15 s en connexion/lecture, 20 s en acceptation) ou
  un `HELLO` incoherent interrompt le demarrage.
- Les messages sont ensuite decoupes par ligne sur chaque connexion. Un EOF, une
  erreur socket ou une ligne trop longue est fatale.
- TCP garantit la livraison, mais l'`ACK` applicatif reste indispensable : il
  confirme que le pair a **applique** l'action et obtenu le meme hash.

### 4.3 Transport UDP

UDP n'offre ni livraison, ni ordre, ni suppression des doublons. Ces fonctions
sont assurees par l'application :

- un datagramme contient exactement un message ; une source inconnue (adresse
  ou port non configure) est ignoree ;
- le pair actif envoie `ACTION` a tous les pairs, puis **renvoie `ACTION` toutes
  les 300 ms** aux pairs qui n'ont pas encore acquitte ;
- l'attente complete est limitee a **30 secondes** ;
- chaque recepteur memorise la derniere action appliquee. Si une copie identique
  arrive parce que l'`ACK` a ete perdu, il ne reapplique pas l'action et renvoie
  l'`ACK` memorise, a condition que le hash courant soit toujours le hash
  memorise. Une copie alteree ou ancienne est refusee (`wrong_sequence`).

Les pairs UDP n'ont pas de `HELLO` de connexion. Si les cartes different, le
premier `ACTION` porte un `prev_hash` different et le pair recepteur signale
`hash_mismatch` avant d'appliquer l'action.

### 4.4 Observateurs en lecture seule

Un joueur peut ouvrir un port TCP additionnel avec `--spectator-port`. La
commande `--spectate HOST:PORT` se connecte a ce flux. L'hote envoie une ligne
`STATE` initiale puis un snapshot apres chaque action. Chaque snapshot contient
la carte, l'ordre de jeu, les positions/HP/etats des chars, les positions/etats
des drapeaux et le hash ; le spectateur reconstruit la carte et verifie ce hash
avant affichage.
Il n'est pas un joueur P2P : il n'envoie aucune action ni aucun ACK et ne change
pas le nombre de joueurs ou les regles de consensus. Le flux est TCP, meme pour
une partie UDP.

### 4.5 Deroulement d'un tour

```text
Pair actif A                       Pair B (recepteur)
     |                                   |
     |-- lit la commande, verifie localement
     |-- applique localement, calcule post_hash
     |-- ACTION(game, turn, A, action, prev_hash) -->|
     |                                   |-- verifie game_id, emetteur
     |                                   |-- verifie doublon, fin de partie
     |                                   |-- verifie turn puis prev_hash
     |                                   |-- verifie les regles
     |                                   |-- applique, calcule post_hash
     |<-- ACK(game, turn, post_hash) ----|
     |-- compare post_hash au sien
     |-- attend l'ACK de tous les pairs
     |-- affiche [state] et redessine
```

En pseudo-etat :

```text
ETAT_INITIAL -> (tour de P0)
  si current == moi : lire commande -> valider -> appliquer -> diffuser ACTION
                      -> attendre ACK de tous -> si tous egaux, tour suivant
  sinon             : attendre ACTION du joueur courant -> verifier -> appliquer
                      -> envoyer ACK -> si c'est mon tour, passer en saisie
```

Tant qu'un pair attend les `ACK` de sa propre action, toute `ACTION` recue est
refusee et il ne peut donc pas avancer avant que le tour soit confirme par tous.
Les `ACK` et `REJECT` perimes (autre tour) sont ignores.

### 4.6 Ordre de validation d'une `ACTION` recue

1. `game_id` identique, sinon rejet silencieux.
2. `player` egal a l'emetteur reseau, sinon `REJECT sender_mismatch`.
3. Action identique a la derniere action appliquee (meme tour, emetteur, action,
   `prev_hash`) : si l'etat est exactement un tour en avance et que le hash
   courant correspond, renvoyer l'`ACK` ; sinon `REJECT wrong_sequence`.
4. Partie deja terminee : `REJECT game_over`.
5. `turn` egal au tour local courant : sinon `REJECT wrong_sequence`.
6. `prev_hash` egal au hash local courant : sinon log `[DIVERGENCE]`, envoi de
   `REJECT hash_mismatch` et **arret du jeu**.
7. Regles deterministes (`game_validate`) : partie non finie, bon joueur, char
   vivant, action connue et, pour un deplacement, destination hors des murs.
   Une destination occupee par un autre char provoque une collision : le
   deplacement est bloque, mais le tour est consomme. Une regle non respectee
   produit `REJECT <raison>`.
8. Application, memorisation de l'action, envoi de l'`ACK` avec le nouveau hash,
   journalisation et affichage du plateau.

Cote emetteur, apres diffusion : tout `ACK` dont le `post_hash` differe du hash
local declenche `[DIVERGENCE]` et l'arret ; tout `REJECT` recu pour l'echange en
cours arrete aussi le jeu ; un delai depasse, un `BYE` ou une deconnexion
egalement. Le programme ne masque donc jamais un desaccord.

---

## 5. Coherence des etats et detection de divergence

### 5.1 Contenu du hash

`game_hash` calcule un hachage 64 bits de style FNV-1a (base
`1469598103934665603`, nombre premier `1099511628211`) sur une suite d'octets
fixe :

1. l'etiquette `0x54414e4b` (« TANK »), `nplayers`, `game_id`, `turn`,
   `current`, `finished`, `winner + 1` ;
2. pour les quatre emplacements (y compris les emplacements inutilises) :
   position, HP et etat du char, puis position et etat du drapeau ;
3. toutes les cases du plateau, ligne par ligne.

Les entiers de 32 bits sont introduits octet de poids fort en premier. Le
resultat est affiche sur 16 chiffres hexadecimaux. Ce n'est **pas** un hachage
cryptographique : c'est une somme de controle de coherence. Elle detecte une
divergence accidentelle ou une implementation differente ; elle ne prouve pas
l'authenticite d'un message.

### 5.2 Chaine de confiance

Chaque `ACTION` contient le hash de l'etat **avant** l'action (`prev_hash`).
Chaque recepteur verifie qu'il possede exactement cet etat avant d'appliquer.
Chaque `ACK` contient le hash **apres** l'action (`post_hash`). L'emetteur
compare ce hash au sien. On obtient une chaine :

```text
H0 --(action 0)--> H1 --(action 1)--> H2 --(action 2)--> ... --> Hn
```

Si un pair applique une action differente, son hash suivant differe : soit il
refuse l'action suivante par `hash_mismatch`, soit l'emetteur constate un
`post_hash` different dans l'`ACK`. Dans les deux cas, le message
`[DIVERGENCE]` affiche les deux valeurs et le jeu s'arrete avec le code de
sortie 1.

### 5.3 Ce que le mecanisme couvre et ne couvre pas

- Il detecte une regle mal appliquee, un etat local altere, une action forgee
  incoherente, une desynchronisation ou un bug d'implementation.
- Il ne peut pas empecher un attaquant qui connait l'etat de fabriquer une
  action **coherente** avec la chaine : le hash n'est pas authentifie. C'est
  precisement l'objet du scenario 7.1.
- En cas de divergence, le programme s'arrete : il n'y a ni rollback ni
  resynchronisation automatique. C'est un choix assume pour que le probleme soit
  visible et pour rester dans le perimetre du projet.

---

## 6. Tests et resultats

### 6.1 Tests unitaires

Commande : `make test`. Le programme de test verifie l'etat initial, les regles
de validation, les deplacements bloques, les tirs, l'elimination, l'ordre de jeu
a 3 et 4 joueurs, les quatre modes de carte et leur reproductibilite, le hash,
l'aller-retour des messages de jeu et des snapshots, ainsi que le refus
d'entrees malformees.

Dernier resultat observe avant l'ajout des cas de contact et de drapeau :

```text
Les 277 verifications unitaires ont reussi.
```

Les cas ajoutes pour les collisions et les drapeaux doivent etre relances avec
`make test` avant de figer le nombre final de verifications.

### 6.2 Tests d'integration multi-processus

Commande : `make integration`. Le script Python lance de vrais processus
`./tank_battle` sur `127.0.0.1`, envoie les commandes sur leur entree standard
et lit leurs sorties. Il verifie qu'apres chaque tour tous les pairs annoncent
le meme hash, teste les cartes non classiques et recoit un snapshot spectateur.

Etat de validation :

| Test | Transport | Joueurs | Duree | Resultat | Statut |
|---|---|---|---|---|---|
| Tests unitaires | local | — | 277 verifications (avant les derniers cas de contact et de drapeau) | 277 reussies | a revalider |
| Partie complete | TCP | 2 | 13 actions | hash final `0c81abdc54b7e800` | reussite sur version anterieure ; a revalider |
| Partie complete | UDP | 2 | 13 actions | meme hash final que TCP | reussite sur version anterieure ; a revalider |
| Convergence | TCP | 4 | 9 tours, crossroads | hash `a0f25b769cd53e14` | reussite sur version anterieure ; a revalider |
| Convergence | UDP | 3 | 7 tours, random | hash `a6ee251fa79d4cde` | reussite sur version anterieure ; a revalider |
| Snapshot observateur | flux TCP | 2 joueurs + 1 observateur | 1 tour, fortress | test interrompu avant le resultat | a relancer |

Les tests unitaires, les parties completes TCP/UDP a deux joueurs et les
convergences multi-joueurs ont ete executes avant les derniers changements de
regles et de protocole. Ils doivent etre revalides sur la version actuelle,
notamment les nouveaux cas de contact et de drapeau. Le test du snapshot
spectateur n'avait pas termine lors du dernier essai ; il reste egalement a
relancer avant la remise.

Les parties completes TCP et UDP utilisent la sequence directionnelle
`right left right left right left down left down left fire-down up fire-down`.
Le hash initial observe est `0fffc5be1f70628f`, et les deux transports
aboutissent au meme hash final `0c81abdc54b7e800`.

Extrait observe :

```text
[TEST] Partie complete a 2 joueurs (TCP)
  hash initial (tous les pairs) : 0fffc5be1f70628f
  tour  0 : P0 DROITE -> 03dfcd0472bf6c0e
  ...
  tour 12 : P0 TIR-BAS -> 0c81abdc54b7e800
  REUSSI : tous les pairs se sont termines correctement ; vainqueur P0 ;
  hash final 0c81abdc54b7e800
```

Les hash et resultats ci-dessus proviennent du test precedemment observe ; les
libelles ont ete traduits pour correspondre a l'interface francaise. La ligne
du tour 0 montre le hash apres le premier deplacement ; les lignes `...`
remplacent les tours intermediaires, non recopies ici.

### 6.3 Captures d'ecran a ajouter

Aucune capture d'ecran n'est stockee dans ce depot. Produisez-les sur votre
machine et remplacez les blocs ci-dessous par les images correspondantes.

```text
[CAPTURE D'ECRAN 1 — A INSERER]
Deux terminaux cote a cote : partie TCP a 2 joueurs, plateau initial affiche
et hash initial 0fffc5be1f70628f visible dans les deux terminaux.
```

```text
[CAPTURE D'ECRAN 2 — A INSERER]
Meme partie TCP apres quelques actions : lignes [send], [action], [ack],
[state], plateau courant et hash identique dans les deux terminaux.
```

```text
[CAPTURE D'ECRAN 3 — A INSERER]
Partie UDP a 2 joueurs, avec au moins une ligne [duplicate] ou [state]
montrant la convergence des deux pairs.
```

```text
[CAPTURE D'ECRAN 4 — A INSERER]
Sortie de « make test » puis « make integration » montrant les reussites.
```

```text
[CAPTURE D'ECRAN 5 — A INSERER]
Partie a 3 ou 4 joueurs sur une meme machine (ou plusieurs machines du reseau
de TP), avec les hash identiques sur chaque terminal.
```

```text
[CAPTURE D'ECRAN 6 — A INSERER]
Vue ncurses du spectateur, sans saisie de tour, affichant la meme carte et le
meme hash que les joueurs.
```

---

## 7. Captures et analyse Wireshark

> **Etat actuel :** aucune capture `.pcapng` n'a ete produite dans
> l'environnement de redaction. Cette section decrit la procedure exacte et ce
> qu'il faut relever ; elle ne pretend pas analyser une capture deja realisee.
> Ajoutez vos propres fichiers dans `captures/` et completez les tableaux.

### 7.1 Procedure de capture

1. Creer le dossier : `mkdir -p captures`.
2. Lancer la capture sur l'interface de boucle locale `lo` (ou sur l'interface
   du reseau de TP pour deux machines) :

```bash
# TCP : partie a 2 joueurs sur les ports 5000 et 5001
sudo tshark -i lo -f "tcp port 5000 or tcp port 5001" -w captures/tcp-demo.pcapng

# UDP : partie a 2 joueurs sur les ports 6000 et 6001
sudo tshark -i lo -f "udp port 6000 or udp port 6001" -w captures/udp-demo.pcapng

# Flux observateur TCP optionnel sur le port 5102
sudo tshark -i lo -f "tcp port 5102" -w captures/spectator-demo.pcapng
```

3. Dans deux autres terminaux, lancer les deux pairs (voir `Readme.txt`), jouer
   plusieurs actions dont au moins un `MOVE` et un `FIRE`, puis quitter avec
   `q` ou laisser la partie se terminer.
4. Arreter `tshark` avec `Ctrl+C`, puis ouvrir le fichier dans Wireshark :
   `wireshark captures/tcp-demo.pcapng`.
5. Pour UDP, il est utile de lancer aussi une capture avec perte volontaire
   d'un datagramme (par exemple avec `tc netem` sur une interface de test) afin
   d'observer les retransmissions a 300 ms et les `[duplicate]`. Ne modifiez pas
   la configuration reseau des machines du campus sans autorisation.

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

Wireshark ne connait pas le protocole `TANKDUEL/4` : le payload apparait dans
« Data » (UDP) ou dans le flux TCP. Pour lire un echange complet :
`Analyze → Follow → TCP Stream` en TCP ; pour UDP, selectionner chaque
datagramme et lire le champ « Data ».

### 7.3 Ce qu'il faut decrire dans l'analyse

Completez un tableau par capture, avec des numeros de trames reellement lus
dans votre fichier (les valeurs ci-dessous sont volontairement laissees vides) :

| N° trame | Temps | Source → destination | Protocole | Longueur | Contenu applicatif | Role |
|---|---|---|---|---|---|---|
| | | | | | | |
| | | | | | | |

Points a faire apparaitre :

- **TCP** : les trois segments du handshake (`SYN`, `SYN-ACK`, `ACK`), puis
  l'echange `HELLO` dans les deux sens, puis les `ACTION` suivis des `ACK`.
  Verifier que la connexion va bien du plus petit identifiant vers le plus grand.
  Montrer que le payload est lisible en clair et que la taille de chaque
  message correspond au format (une ligne ASCII).
- **UDP** : chaque datagramme est un message complet, sans handshake ni numero
  de sequence UDP. Montrer un `ACTION` et l'`ACK` correspondant, puis, si vous
  avez provoque une perte, le meme `ACTION` reemis environ 300 ms plus tard et
  la ligne `[duplicate]` dans le terminal du recepteur.
- **Coherence** : pour un meme tour, recopier `prev_hash` et `post_hash` lus
  dans la capture et les comparer aux lignes `[send]`, `[action]` et `[state]`
  des terminaux. Le hash de l'`ACK` doit etre identique au hash `[send]` de
  l'emetteur.
- **Observateur** : relever le snapshot `STATE` TCP et comparer son hash, son
  numero de tour et le champ de carte avec l'etat P2P affiche. Ce flux est
  distinct du transport de jeu (il reste TCP pour une partie UDP).
- **Fin de partie** : montrer l'absence de message de resultat : chaque pair
  deduit la fin de partie localement apres la derniere action, ce qui est
  coherent avec l'absence de serveur central.

### 7.4 Emplacements pour les captures

```text
[CAPTURE WIRESHARK 1 — A INSERER]
Vue Wireshark de la capture TCP : handshake, HELLO, ACTION et ACK visibles.
```

```text
[CAPTURE WIRESHARK 2 — A INSERER]
« Follow TCP Stream » montrant le dialogue complet en ASCII.
```

```text
[CAPTURE WIRESHARK 3 — A INSERER]
Vue Wireshark de la capture UDP : un ACTION, son ACK, et eventuellement une
retransmission a 300 ms.
```

---

## 8. Scenarios d'exploitation

> **Cadre et ethique.** Ces scenarios sont destines a un **laboratoire isole**
> (machines virtuelles ou reseau prive du binome), pour comprendre les limites
> du protocole. Ils n'ont **pas** ete executes dans l'environnement de
> redaction et aucune capture d'attaque n'est fournie. Ne les testez jamais sur
> le reseau de l'universite ni sur des machines qui ne vous appartiennent pas.
> Les adresses et numeros de trames sont a relever dans vos propres captures.

Le modele de menace est celui d'un reseau local partage : un attaquant passif
peut observer le trafic (port miroir, hub, Wi-Fi ouvert) ; un attaquant actif
peut se placer sur le chemin (ARP spoofing sur un reseau de laboratoire) ou
usurper une source UDP.

### 8.1 Scenario 1 — Injection d'une `ACTION` UDP forgee (usurpation du pair actif)

**Objectif.** Faire appliquer une action qui n'a pas ete choisie par le joueur
actif, puis provoquer une desynchronisation ou un deni de service.

**Pourquoi c'est possible.** En UDP, l'identite de l'emetteur est deduite du
couple (IP source, port source). Rien n'authentifie ce couple. De plus,
`turn`, `prev_hash` et l'action sont visibles en clair : un attaquant qui a
observe le trafic connait l'etat courant et peut fabriquer un message valide au
sens des regles.

**Materiel de laboratoire.** Trois pairs P0, P1, P2 sur un reseau prive (par
exemple un reseau host-only ou un commutateur de labo), et une machine
attaquante sur le meme segment. On suppose que l'attaquant peut observer le
trafic et envoyer des datagrams avec une adresse source usurpee (Scapy ou raw
socket). Sur un reseau commute, il doit d'abord s'interposer (par exemple par
ARP spoofing dans le labo) pour voir les echanges et pouvoir retarder les
paquets.

**Etapes.**

1. Lancer une partie UDP a 3 joueurs, partie 101, identifiants 0, 1 et 2.
   L'attaquant capture le trafic (`udp port 6000 or ...`). Il repere le tour
   courant `t`, le joueur actif `A`, et le dernier hash `H_t` (visible dans le
   dernier `ACK`/`ACTION` ou calculable depuis l'etat initial et les actions).
2. Attendre le debut du tour de `A` et se placer sur le chemin : retarder ou
   retenir le datagramme `ACTION` authentique de `A` sans le laisser parvenir
   aux recepteurs. Les recepteurs sont alors dans l'etat d'attente
   (`WAIT_REMOTE`).
3. Construire une action **legale** pour `A` dans l'etat `H_t`, par exemple un
tir directionnel ou un deplacement vers une case libre. Le message a la
forme :

```text
ACTION 101 <t> <A> FIRE_DOWN <H_t>
```

4. Envoyer ce datagramme aux recepteurs B et C avec l'adresse IP et le port UDP
   de `A` comme source. Chaque recepteur :
   - identifie `A` d'apres la source ;
   - voit `turn == t`, `prev_hash == H_t` et une action legale ;
   - applique l'action forgee, calcule un nouveau hash `H'_t` et envoie son
     `ACK` a `A`.
5. `A`, de son cote, a deja applique sa vraie action (hash `H_t`) et attend les
   `ACK`. Les `ACK` recus contiennent `H'_t` au lieu de `H_t` : `A` affiche
   `[DIVERGENCE]` et s'arrete. Si l'attaquant retient aussi les `ACK`
   destines a `A`, celui-ci finit par expirer apres 30 s. Les recepteurs ont
   alors un etat que `A` n'a jamais eu.
6. Si le tour suivant appartient a B ou C, celui-ci peut continuer sur l'etat
   forge ; `A` est sorti ou en attente. Le jeu n'est plus coherent.

**Preuves a relever.** Dans Wireshark, deux datagrammes UDP provenant de la
meme source (IP et port de `A`) pour le meme `turn` et le meme `prev_hash` mais
avec des actions differentes ; des `ACK` portant un `post_hash` different de
celui du `[send]` de `A` ; dans les terminaux, `[DIVERGENCE]` chez `A` et
`[action]` chez B/C pour une action que `A` n'a pas tapee.

**Limites de l'attaque.** Si le message forge arrive apres que `A` a diffuse sa
vraie action, les recepteurs ne sont plus dans `WAIT_REMOTE` : ils sont dans
`WAIT_ACKS`, refusent toute `ACTION` (`not_your_turn` ou `wrong_sequence`) et
ne l'appliquent pas. L'attaquant doit donc gagner la course ou retenir le
paquet authentique. Une action illegale (case bloquee, mauvais tour) est
refusee par `game_validate` ou par le controle de sequence.

**Mitigation.** Ajouter un code d'authentification de message (HMAC-SHA256 avec
une cle pre-partagee entre les joueurs) calcule sur tous les champs,
incluant `game_id`, `turn`, `player`, l'action et `prev_hash`. Sans la cle,
l'attaquant ne peut plus forger un message accepte. Mieux encore : echanger
des cles de session par un handshake authentifie, utiliser DTLS, et ajouter un
nonce par tour pour empecher tout rejeu.

### 8.2 Scenario 2 — Ecoute passive et reconstruction complete du plateau

**Objectif.** Suivre la partie en temps reel sans etre joueur, connaitre la
position et les points de vie de chaque char, ainsi que la position de chaque
drapeau, et exploiter cette
information (avantage de jeu, ciblage, ou preparation de l'attaque 8.1).

**Pourquoi c'est possible.** Tous les messages sont en ASCII et non chiffres.
Chaque `ACTION` contient le joueur, l'action, le numero de tour et le hash de
l'etat precedent. Le plateau initial est determine par `map_id` ; pour
`random`, le `game_id` fournit une graine reproductible que les captures HELLO
et les hash permettent de verifier.

**Etapes.**

1. Capturer le trafic d'une partie a 2 joueurs avec `tshark` ou Wireshark
   (filtre `tcp.port == 5000 || tcp.port == 5001` ou les ports UDP).
2. Extraire les lignes `ACTION` de la capture, par exemple avec :

```bash
tshark -r captures/tcp-demo.pcapng -Y 'frame contains "ACTION"' \
       -T fields -e tcp.srcport -e data.text
```

   (Pour UDP, remplacer `tcp.srcport` par `udp.srcport` ; selon la version de
   `tshark`, le payload peut etre dans `tcp.payload` ou `udp.payload` et se
   convertir en texte ASCII.)
3. Rejouer les actions dans l'ordre des `turn` avec le meme code de regles
   (`game.c`) ou un script equivalent : `game_init`, puis `game_apply` pour
   chaque action. On obtient le plateau courant. On peut verifier chaque etape
   en comparant le hash calcule avec le `prev_hash` de l'action suivante.
4. L'attaquant connait alors en permanence l'etat exact du jeu, y compris les
   informations que le terminal d'un joueur n'affiche qu'a son tour. Il peut
   conseiller un joueur, preparer un tir, ou calculer le `prev_hash` exact
   necessaire au scenario 8.1.

**Preuves a relever.** Capture montrant les charges utiles lisibles ; tableau
comparant le plateau reconstruit par script et le plateau affiche par un pair ;
concordance des hash a chaque tour. Aucune alteration du trafic n'est
necessaire : l'attaque est purement passive et donc difficile a detecter.

**Mitigation.** Chiffrement du transport (TLS pour TCP, DTLS pour UDP) avec des
cles de session, ou chiffrement applicatif authentifie. Une simple
obfuscation (encodage Base64, XOR) ne suffit pas. Limiter aussi la journalisation
des actions sensibles sur les machines des joueurs.

### 8.3 Scenario 3 — Reinitialisation TCP forcee (deni de service)

**Objectif.** Couper une connexion TCP entre deux pairs en cours de partie et
empecher la fin du jeu.

**Pourquoi c'est possible.** Le programme traite toute deconnexion comme une
erreur fatale : il n'y a ni reconnexion, ni tolerance a la perte d'un pair. Un
segment `RST` injecte avec les bons parametres met fin a la connexion cote
noyau.

**Etapes.**

1. Se placer sur le chemin entre deux pairs TCP (laboratoire isole, par exemple
   avec ARP spoofing et redirection IP). Sans position sur le chemin, il faut
   deviner le numero de sequence initial, ce qui est difficile avec des piles
   modernes ; le scenario suppose donc un attaquant on-path.
2. Observer dans Wireshark une connexion entre P0 (port 5000) et P1 (port
   5001). Relever les adresses IP, les ports, et le numero de sequence `seq`
   attendu dans le sens P0 → P1 (le numero de sequence du dernier segment
   envoye par P0, ou le numero d'acquittement du dernier segment de P1). Relever
   aussi la fenetre de reception annoncee.
3. Fabriquer un segment TCP `RST` avec les memes adresses et ports, un numero
   de sequence se trouvant dans la fenetre attendue, et l'envoyer a P1. Avec
   Scapy, la trame ressemble a :

```text
IP(src=P0, dst=P1) / TCP(sport=5000, dport=5001, flags="R", seq=<seq_attendu>)
```

4. Le noyau de P1 ferme la connexion. Le programme de P1 lit un EOF et affiche
   `[error] connection lost while waiting for P...`, puis s'arrete avec le code
   1. Le pair P0 voit l'autre connexion se fermer ou expire en attendant un
   `ACK`. Comme aucun mecanisme de reprise n'existe, la partie est perdue pour
   tous les joueurs.
5. Variante : envoyer des `RST` vers toutes les connexions du graphe pour
   interrompre une partie a 3 ou 4 joueurs.

**Preuves a relever.** Dans Wireshark, segment `RST` dont l'emetteur ne
correspond pas a une fermeture normale (pas de `FIN` prealable), puis `EOF` et
message d'erreur dans le terminal. Comparer avec une fin normale par `BYE`.

**Mitigation.** TLS n'empeche pas un `RST` injecte sur le chemin, mais il
protege l'integrite des donnees et permet de detecter une alteration. Contre le
deni de service : filtrage reseau, TCP-AO/MD5 dans un contexte approprie,
detection des `RST` anormaux, et surtout une politique de reprise applicative
(reconnexion, message `RESUME` avec numero de tour, exclusion ou remplacement
d'un joueur). Cette reprise devrait elle-meme etre authentifiee pour ne pas
ouvrir une nouvelle attaque.

### 8.4 Autres constats et rejeu

- **Rejeu d'anciennes actions** : un `ACTION` capture puis renvoye plus tard est
  refuse par le controle de `turn` (`wrong_sequence`) ou par le cache des
  doublons. Le rejeu simple ne suffit donc pas a rejouer un coup ; en revanche,
  le scenario 8.1 montre qu'une action **fraiche** forgee avec le bon
  `prev_hash` passe.
- **Faux `ACK`** : en UDP, un attaquant qui peut usurper l'adresse d'un pair
  peut envoyer un `ACK` avec le bon `post_hash` et faire croire a l'emetteur que
  le pair a confirme, alors que celui-ci n'a rien recu. L'emetteur avance alors
  sans le recepteur. Cela illustre que l'`ACK` n'est pas authentifie.
- **Faux `REJECT`** : un `REJECT` forge pour l'echange en cours arrete
  immediatement l'emetteur ; c'est un deni de service tres simple si la source
  du message peut etre usurpee ou si l'attaquant est sur le chemin.

---

## 9. Limites du projet et ameliorations possibles

| Limite | Consequence | Amelioration envisageable |
|---|---|---|
| Pas d'authentification | usurpation d'un pair, faux `ACK`/`REJECT`, injection | HMAC par message avec cle pre-partagee ou signatures par joueur |
| Pas de chiffrement | observation complete du plateau | TLS (TCP), DTLS (UDP) ou chiffrement applicatif authentifie |
| Hash non cryptographique | pas de preuve d'authenticite ; un attaquant peut calculer le hash | hash authentifie (HMAC) ou signature des actions |
| Aucune reprise apres incident | un `RST`, un `BYE` ou un timeout termine la partie | protocole de reprise avec etat de tour et quorum |
| Arret sur divergence | jeu interrompu, pas de reconciliation | negociation d'un etat de reference ou redemarrage explicite |
| Pas de traversee NAT | limite l'usage a un meme reseau ou a des ports rediriges | STUN/TURN, ou echange d'adresses via un rendez-vous non centralise |
| Identifiants fixes par arguments | pas de decouverte automatique des pairs | annuaire local, multicast de decouverte (avec authentification) |
| Interface terminal | pas de souris ni d'animation de deplacement | interface graphique SDL, sans changer le protocole |

Le projet atteint donc le perimetre demande : jeu pair a pair jouable, protocole
specifie, coherence verifiee et divergence detectable, avec une base saine pour
les extensions de securite.

---

## 10. Conclusion

Tank Duel P2P est un jeu de chars tour par tour entierement decentralise : chaque
pair conserve l'etat complet, diffuse ses actions et verifie celles des autres.
Le meme code fonctionne en TCP et en UDP, de 2 a 4 joueurs avec des
observateurs passifs, propose trois cartes concues et une carte aleatoire
deterministe, et les tests
automatises montrent que les pairs convergent vers le meme hash, y compris
entre TCP et UDP pour une meme partie. Le caractere volontairement non
authentifie du protocole permet l'analyse Wireshark et les scenarios
d'exploitation demandes ; les mitigations proposees (HMAC, TLS/DTLS, reprise
authentifiee) montrent le chemin vers une version sure.

---

## Annexe A — Commandes utiles

```bash
make                       # compile ./tank_battle
make test                  # verifications unitaires (compter le resultat actuel)
make integration           # tests multi-processus TCP/UDP
make check                 # les deux
make clean                 # nettoie les fichiers generes

# Aide du programme
./tank_battle --help

# Exemple TCP a 2 joueurs (deux terminaux)
./tank_battle --proto tcp --id 0 --players 2 --game 101 --port 5000 \
              --peer 1=127.0.0.1:5001
./tank_battle --proto tcp --id 1 --players 2 --game 101 --port 5001 \
              --peer 0=127.0.0.1:5000

# Exemple UDP a 2 joueurs (deux terminaux)
./tank_battle --proto udp --id 0 --players 2 --game 101 --port 6000 \
              --peer 1=127.0.0.1:6001
./tank_battle --proto udp --id 1 --players 2 --game 101 --port 6001 \
              --peer 0=127.0.0.1:6000

# Exemple spectateur, avec --spectator-port 5102 sur le pair hote
./tank_battle --spectate 127.0.0.1:5102
```

## Annexe B — Liste de verification avant remise

- [ ] Le jeu « Tank battle » est confirme sur le tableur partage de l'enonce.
- [ ] Les noms, prenoms et numeros etudiants sont completes dans `README.md`,
      `Readme.txt` et ce rapport.
- [ ] `make clean && make check` reussit sur une machine de TP.
- [ ] Les captures d'ecran 1 a 6 sont inserees dans le § 6.3.
- [ ] Les captures Wireshark TCP et UDP sont ajoutees dans `captures/` et
      analysees dans les tableaux du § 7.
- [ ] Les scenarios d'exploitation ont ete rejoues en laboratoire isole et les
      preuves (trames, journaux) sont jointes, ou a defaut clairement marques
      comme non executes.
- [ ] Le depot GitHub contient les sources, le `Makefile`, `Readme.txt`, les
      documents et le rapport au format demande par l'enseignant.
