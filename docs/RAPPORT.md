# Rapport de projet — Tank Duel P2P

**Projet Réseaux 2026–2027 — Tank Duel P2P**

| | |
|---|---|
| Binôme | El Moukarzel Elias ; Sawaya Naji |
| Jeu | Tank Duel P2P |
| Dépôt | https://github.com/CodingAdventuror/tank-battle |

---

## 1. Présentation et architecture

Tank Duel P2P est un jeu de chars 2D au tour par tour dans un terminal Linux,
écrit en C11 avec les sockets POSIX sans serveur central. Deux à quatre joueurs
forment un graphe P2P complet : chaque pair écoute, applique les règles et
diffuse ses actions. ncurses fournit l'interface graphique ; `--plain-ui`
fournit une interface texte pour les tests.

```text
P0 <----TCP/UDP----> P1
 | \                 / |
 |  \               /  |
 |   +--> P2 <----+    |
 +------> P3 <----------+
Spectateur TCP : STATE (lecture seule)
```

| Élément | Rôle |
|---|---|
| `src/game.c`, `src/game.h` | plateau, cartes, règles, état et hash |
| `src/protocol.c`, `src/protocol.h` | lignes `TANKDUEL/4`, formatage et analyse |
| `src/net.c`, `src/net.h` | connexions TCP/UDP, pairage et réception |
| `src/spectator.c`, `src/spectator.h` | snapshots TCP pour les spectateurs |
| `src/ui.c`, `src/ui.h` | interface ncurses et interface texte |
| `src/main.c` | ligne de commande, tours, actions et cohérence |
| `tests/` | tests unitaires C et intégration multi-processus |
| `Makefile`, `tank_battle` | compilation C11 et binaire exécutable |

- Le programme est à la fois client et serveur pour chaque joueur.
- Les quatre cartes sont déterministes ; `--game` donne la graine de `random`.
- Les états locaux sont identiques à partir du même état initial et des actions
  reçues dans le même ordre.

---

## 2. Règles du jeu

Le plateau contient **11 × 11 cases**, avec une bordure solide et des murs
dépendant de la carte. Chaque char possède **2 PV**. P0 joue en premier, puis
P1, P2 et P3 dans l'ordre ; les joueurs éliminés sont ignorés.

| Joueur | Case de départ | Drapeau |
|---|---:|---:|
| P0 | (1,1) | (1,1) |
| P1 | (9,9) | (9,9) |
| P2 | (9,1) | (9,1) |
| P3 | (1,9) | (1,9) |

| Actions | Effet |
|---|---|
| `MOVE_UP`, `MOVE_RIGHT`, `MOVE_DOWN`, `MOVE_LEFT` | Déplace d'une case ou bloque sur un mur ou un char |
| `FIRE_UP`, `FIRE_RIGHT`, `FIRE_DOWN`, `FIRE_LEFT` | Tire jusqu'au premier mur, char vivant ou drapeau |

Un tir sur un char lui enlève 1 PV ; à 0 PV, le joueur est éliminé. Toucher un
drapeau adverse détruit celui-ci et élimine son propriétaire. Se déplacer sur
le drapeau adverse ne le capture pas. La partie se termine lorsqu'au plus un
joueur reste vivant ; aucun survivant donne un match nul.

Déplacements : `W/A/S/D` ou flèches. Tirs : `I/J/K/L` pour haut/gauche/bas/droite.
`h` affiche l'aide et `q` quitte en envoyant `BYE`.

---

## 3. Protocole applicatif et cohérence

Le protocole utilise uniquement des lignes ASCII terminées par `\n`, limitées
à 512 octets. La chaîne identifiant le format est `TANKDUEL/4`.

| Message | Rôle |
|---|---|
| `HELLO` | Présente un pair, le nombre de joueurs, la partie et la carte |
| `ACTION` | Propose une action avec son numéro de tour et le hash précédent |
| `ACK` | Acquitte l'application d'une action et donne le hash résultant |
| `REJECT` | Refuse une action et indique la raison |
| `BYE` | Signale le départ volontaire d'un pair |
| `STATE` | Fournit un snapshot complet au spectateur uniquement |

### TCP

Chaque pair écoute sur `--port`. Les connexions sont établies une fois depuis
le pair d'identifiant minimal vers celui d'identifiant maximal, soit
`N(N-1)/2` connexions pour `N` joueurs. Chaque lien échange `HELLO`, puis une
`ACTION` doit recevoir un `ACK` applicatif obligatoire.

### UDP

UDP ne transmet pas de `HELLO`. Chaque datagramme contient un seul message.
Une `ACTION` non acquittée est retransmise toutes les **300 ms** jusqu'au
timeout global de **30 s**. La dernière action appliquée est mémorisée afin
d'éviter un double mouvement après une perte d'`ACK`.

### Spectateur TCP

Le joueur lance `--spectator-port` pour ouvrir un flux distinct. L'observateur
se connecte avec `--spectate HOST:PORT` et reçoit uniquement des lignes `STATE`.
Cette connexion reste passive, même lorsque la partie utilise UDP.

### Déroulement d'un tour

```text
P0 actif --> ACTION(game_id, turn, player, action, prev_hash) --> P1
P1 valide --> calcule post_hash --> ACK(game_id, turn, post_hash) --> P0
P0 vérifie l'ACK --> compare post_hash --> tour suivant
```

Une `ACTION` est acceptée uniquement si :

- l'émetteur correspond au joueur actif ;
- le numéro de tour correspond au tour courant ;
- la partie et le transport correspondent à la session ;
- `prev_hash` correspond à l'état local ;
- l'action respecte les règles et n'est pas appliquée après la partie.

### Cohérence

Chaque état local est résumé par un hash FNV-1a sur 64 bits, présenté sur
16 chiffres hexadécimaux minuscules. Une application valide produit une chaîne
`H0 -> H1 -> H2 ...` : chaque nouveau hash dépend de l'état précédent.
Si un pair reçoit un hash différent de celui qu'il a calculé localement, il
affiche `[DIVERGENCE]` et interrompt le jeu. Ce contrôle détecte une différence
dans l'état déterministe, mais **FNV-1a n'est pas cryptographique** : il ne
garantit ni l'intégrité ni l'identité d'un pair hostile.

---

## 4. Tests et résultats

| Vérification | Résultat attendu / statut |
|---|---|
| `make test` | Réussi : 291 vérifications unitaires |
| `make integration` | Réussi : TCP/UDP 2 joueurs, TCP 4 joueurs, UDP 3 joueurs et spectateur |

La cible `make test` compile `tests/test_game.c` et les modules nécessaires.
Sur la dernière exécution documentée, les 291 vérifications unitaires ont
réussi. Les tests d'intégration ont vérifié la convergence TCP/UDP, avec
13 actions pour une partie à deux joueurs, 9 tours à quatre joueurs sur
`crossroads`, 7 tours à trois joueurs sur `random` et un snapshot spectateur.
Les parties TCP et UDP à deux joueurs ont obtenu le même hash final :
`0c81abdc54b7e800`.

### Démonstrations disponibles

| Figure | Capture | Objet |
|---|---|---|
| Figure 1 | `../captures/partie_TCP.png` | Partie TCP à deux joueurs |
| Figure 2 | `../captures/partie_TCP_avancee.png` | Partie TCP avec actions avancées |
| Figure 3 | `../captures/hash_TCP.png` | Affichage et contrôle du hash TCP |
| Figure 4 | `../captures/partie_UDP.png` | Partie UDP à deux joueurs |
| Figure 5 | `../captures/make_test.png` | Résultat des tests unitaires |
| Figure 6 | `../captures/spectateurs_TCP.png` | Spectateur TCP en lecture seule |

![Figure 1 — Partie TCP](../captures/partie_TCP.png)
*Figure 1 — Partie TCP à deux joueurs sur la boucle locale.*

![Figure 2 — Partie TCP avancée](../captures/partie_TCP_avancee.png)
*Figure 2 — Déroulement avancé d'une partie TCP.*

![Figure 3 — Hash TCP](../captures/hash_TCP.png)
*Figure 3 — Comparaison des hash d'état pendant une partie TCP.*

![Figure 4 — Partie UDP](../captures/partie_UDP.png)
*Figure 4 — Partie UDP à deux joueurs.*

![Figure 5 — Tests unitaires](../captures/make_test.png)
*Figure 5 — Sortie de la cible de tests unitaires.*

![Figure 6 — Spectateur TCP](../captures/spectateurs_TCP.png)
*Figure 6 — Flux d'état reçu par un spectateur TCP.*

---

## 5. Analyse Wireshark

Les captures utilisent l'interface locale `lo`. Pour TCP, `Follow TCP Stream`
lis les lignes applicatives ; pour UDP, Wireshark affiche le champ `Data`.

| Transport | Trames | Observation vérifiable |
|---|---:|---|
| TCP | 299–301 | Handshake SYN, SYN/ACK, ACK ; 14,940 s |
| TCP | 302 | `HELLO TANKDUEL/4 0 2 101 1`, Len 27, 93 octets au total |
| TCP | 304 | `HELLO TANKDUEL/4 1 2 101 1`, Len 27 |
| TCP | 306 | `ACTION 101 0 0 MOVE_DOWN 0fffc5be1f70628f`, Len 42 |
| TCP | 307 | `ACK 101 0 ce9b37455b3806be`, Len 27 |
| UDP | 1 | Première `ACTION`, Len 42, sans handshake ni `HELLO` |
| UDP | 2 | Premier `ACK`, Len 27 |
| UDP | 13–14 | `BYE 101`, Len 8, départ volontaire |
| TCP | 329–331 | FIN/ACK, ACK ; fermeture propre à 52,017 s |

La chaîne TCP observée sur les tours 0 à 5 était :

| Tour | Action | Hash précédent → suivant |
|---|---|---|
| 0 | P0 `MOVE_DOWN` | `0fffc5be1f70628f` → `ce9b37455b3806be` |
| 1 | P1 `MOVE_UP` | `ce9b37455b3806be` → `417e41090fccdd5f` |
| 2 | P0 `MOVE_DOWN` | `417e41090fccdd5f` → `9b2fac2c490dfa14` |
| 3 | P1 `MOVE_UP` | `9b2fac2c490dfa14` → `0599f46be88de2af` |
| 4 | P0 `FIRE_DOWN` | `0599f46be88de2af` → `1929b8c595a635bf` |
| 5 | P1 `FIRE_LEFT` | `1929b8c595a635bf` → `092345ea619c15e9` |

Dans la capture UDP normale, 6 échanges ont été observés en 12 trames.
Les délais de réponse se situaient entre 0,095 ms et 0,134 ms. Aucune perte n'a
été observée sur `lo`, donc aucune retransmission n'a été déclenchée.

À la fin de partie, aucun message de vainqueur n'est échangé. Un pair quittant
la partie envoie simplement `BYE <game_id>`, en complément de l'état final local.

![Figure 7 — Capture TCP](../captures/wireShark1.png)
*Figure 7 — Flux TCP avec handshake, premières actions et fermeture.*

![Figure 8 — Écoute passive TCP](../captures/wireShark2.png)
*Figure 8 — Messages TCP lisibles en clair dans Wireshark.*

![Figure 9 — Capture UDP](../captures/wireShark3.png)
*Figure 9 — Actions, ACK et départ volontaire observés en UDP.*

---

## 6. Analyse de sécurité et scénarios d'exploitation

Les scénarios suivants ont été réalisés dans un laboratoire isolé sur
`127.0.0.1` ; ils sont présentés pour identifier les faiblesses du protocole.

### 6.1 Injection `ACTION` UDP forgée

**Principe.** UDP n'authentifie ni l'émetteur ni le contenu. Un paquet construit
avec le bon numéro de tour et le bon hash peut être envoyé directement au port
du pair destinataire.

**Exécution à deux joueurs.** P0 et P1 utilisent respectivement les ports
`6000` et `6001`, avec la partie `101` et le tour `0`. Le paquet forgé était :

```text
ACTION 101 0 0 FIRE_DOWN 0fffc5be1f70628f
```

P1 accepte puis acquitte immédiatement l'action. P1 passe au tour 1 et affiche
le hash `85759e2d930bcd9f`, tandis que P0 reste au tour 0. Les deux interfaces
peuvent afficher simultanément `À VOUS DE JOUER`, ce qui démontre une
désynchronisation. P1 retransmet ses `MOVE_UP` toutes les 300 ms, pendant
le timeout UDP global d'environ 30 s, faute d'`ACK` cohérent de P0.

Dans un réseau réel à trois joueurs ou sur un commutateur, l'attaquant devrait
aussi intercepter ou retarder le vrai paquet de la victime, ou gagner la course
avant sa retransmission.

![Figure 10 — Effet de l'injection](../captures/attaque.png)
*Figure 10 — Désynchronisation visible après l'action UDP forgée.*

![Figure 11 — Script Scapy](../captures/script_scapy.png)
*Figure 11 — Construction du datagramme forgé avec Scapy.*

![Figure 12 — Trame forgée](../captures/wireShark4.png)
*Figure 12 — Trame ACTION forgée, ACK immédiat et retransmissions UDP.*

**Mitigation.** Ajouter une authentification HMAC aux messages, préférer DTLS,
associer chaque nonce à la séquence de tour et rejeter les anciennes actions.

### 6.2 Écoute passive

**Principe.** Les messages sont transmis en ASCII en clair. Une capture réseau
permet de lire le plateau logique, les coups, les numéros de tour et les
`prev_hash`, puis de préparer une injection.

**Preuve.** `wireShark2.png` montre les trames lisibles. La commande suivante
extrait les charges utiles TCP sans utiliser `data.text` :

```bash
tshark -r captures/tcp-demo.pcapng -Y 'frame contains "ACTION"' -T fields \
  -e tcp.srcport -e tcp.payload | while read port hex; do
  echo "$port -> $(echo "$hex" | xxd -r -p)"
done
```

Dans Wireshark, `Follow TCP Stream` offre également la lecture directe du flux.

**Mitigation.** Utiliser TLS pour TCP et DTLS pour UDP afin de chiffrer les
messages et authentifier les pairs.

### 6.3 Réinitialisation TCP forcée `RST`

**Principe.** Un paquet TCP avec le numéro de séquence attendu peut forcer
la fermeture de la connexion sans passer par une fin propre.

**Exécution.** Tshark a intercepté un paquet `PSH` de P0 vers P1 sur le port
`5001`, avec `sport=35482`, `tcp.seq_raw=795185691` et `tcp.len=43`. Le numéro
de séquence suivant est `795185734`.

```python
IP(src="127.0.0.1", dst="127.0.0.1") / \
TCP(sport=35482, dport=5001, flags="R", seq=795185734)
```

Scapy a envoyé le paquet avec `Sent 1 packets.`. La réinitialisation déconnecte
brutalement les deux pairs ; aucune reprise automatique n'est prévue.

![Figure 13 — Réinitialisation RST](../captures/script8_3.png)
*Figure 13 — Script Scapy configurant un RST TCP avec le vrai numéro de séquence.*

**Mitigation.** Filtrer les paquets RST inattendus, ajouter une reprise et une
authentification des sessions, et protéger la relation de séquence TCP.

| Risque | Comportement observé |
|---|---|
| Rejeu | Une action ancienne peut être rejouée si aucun nonce ni contrôle cryptographique n'est ajouté |
| Faux `ACK` UDP | Un datagramme forgé peut acquitter un mauvais résultat sans authentification |
| Faux `REJECT` UDP | Un émetteur peut provoquer un refus de la victime sans preuve d'identité |

---

## 7. Limites et conclusion

| Limite | Conséquence |
|---|---|
| Graphe P2P complet | La complexité et le trafic augmentent avec le nombre de pairs |
| Pas d'authentification | Les identités réseau ne garantissent pas l'identité applicative |
| Pas de chiffrement | Les coups et l'état sont visibles sur le réseau |
| FNV-1a non cryptographique | Le hash détecte les divergences mais ne protège pas contre les falsifications |
| Topologie locale/pratique | Le laboratoire 127.0.0.1 ne démontre pas toutes les pertes réseau |

Tank Duel P2P atteint les objectifs principaux : partie P2P sans serveur central,
TCP et UDP, deux à quatre joueurs, spectateur passif et état déterministe.
Le protocole ASCII reste simple à vérifier et à capturer. Le système détecte
les divergences locales grâce aux numéros de tour, aux `prev_hash` et aux
`ACK`; il demeure vulnérable aux attaques actives décrites ci-dessus.
Les évolutions prioritaires sont l'authentification HMAC ou DTLS, le chiffrement
des échanges, les nonce/compteurs anti-rejeu et une reprise sécurisée après RST.
