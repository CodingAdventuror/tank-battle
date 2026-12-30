# Tank Duel P2P — specification du protocole et de la coherence

Ce document decrit le protocole reseau, la machine a etats des tours, l'ordre
des verifications, la negociation de carte et le flux des spectateurs en lecture
seule. Il correspond a la version `TANKDUEL/4` implementee dans
`src/protocol.c`, `src/net.c`, `src/spectator.c` et `src/main.c`.

## 1. Objectifs et exclusions

Objectifs :

- un programme par joueur, sans serveur central ni coordinateur ;
- chaque pair conserve une copie complete de l'etat de la partie ;
- seul le joueur dont c'est le tour peut proposer une action ;
- les autres pairs verifient cette action avant de l'appliquer ;
- tous les pairs honnetes atteignent le meme etat ; tout ecart est detecte et
  signale plutot que masque ;
- le meme protocole applicatif fonctionne sur TCP et UDP ;
- de 2 a 4 joueurs, afin de satisfaire l'extension multi-pairs ;
- les spectateurs recoivent des snapshots complets verifies sans participer a
  l'ordre des tours ni au quorum d'ACK des joueurs.

Exclusions volontaires (pour l'analyse de securite du cours) : authentification,
confidentialite, protection d'integrite contre un attaquant actif, traversee
NAT et reprise apres la deconnexion d'un pair. Le protocole est en ASCII afin
que Wireshark puisse afficher chaque message.

## 2. Messages

Chaque message est une ligne ASCII terminee par `\n`. Sa longueur maximale est
de 511 caracteres, plus le caractere de fin (`PROTO_LINE_MAX = 512`). Les
champs sont separes par des espaces. Le parseur refuse les champs manquants,
supplementaires, inconnus ou hors limites ; il n'accepte jamais de correspondance
partielle.

| Message | Format | Emetteur | Signification |
|---|---|---|---|
| `HELLO` | `HELLO TANKDUEL/4 <id> <nplayers> <game_id> <map_id>` | les deux extremites d'une connexion TCP | identifie l'emetteur et verifie la configuration de partie et de carte commune |
| `ACTION` | `ACTION <game_id> <turn> <player> <ACTION> <prev_hash>` | joueur actif vers chaque pair | propose l'action pour le numero de sequence `turn` |
| `ACK` | `ACK <game_id> <turn> <post_hash>` | chaque recepteur vers le joueur actif | confirme l'application de l'action et renvoie le hash resultant |
| `REJECT` | `REJECT <game_id> <turn> <player> <reason>` | recepteur vers l'emetteur | refuse une action avec une raison lisible par la machine |
| `BYE` | `BYE <game_id>` | joueur qui quitte, vers tous les pairs | signale un depart volontaire |
| `STATE` | `STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <28 champs chars/drapeaux>` | pair de jeu vers un spectateur, TCP uniquement | snapshot deterministe complet destine a l'observateur |

Regles des champs :

- `<id>`, `<player>` : identifiants decimaux des joueurs ;
  `0 <= id < nplayers <= 4`.
- `<nplayers>` : entier decimal entre 2 et 4 ; `<game_id>` : entier decimal
  non signe sur 32 bits.
- `<map_id>` : `1` classique, `2` crossroads, `3` fortress ou `4` aleatoire
  deterministe. Pour la carte `random`, `game_id` partage sert de graine ; tous
  les pairs construisent ainsi le meme plateau.
- `<turn>` : entier decimal non signe sur 32 bits. C'est le **numero de
  sequence de l'action, a partir de 0**, egal au nombre d'actions deja
  appliquees. La premiere action porte `turn 0`.
- `<ACTION>` : `MOVE_UP`, `MOVE_RIGHT`, `MOVE_DOWN`, `MOVE_LEFT`, `FIRE_UP`,
  `FIRE_RIGHT`, `FIRE_DOWN` ou `FIRE_LEFT`.
- Chaque joueur a un drapeau de base sur sa case de depart. Un tir parcourt la
  direction indiquee et s'arrete au premier mur, char ou drapeau adverse. Sur
  une case qui contient a la fois un char et un drapeau, le drapeau est
  verifie en premier ; sa destruction elimine son proprietaire. Un tir qui
  touche un char lui inflige un degat.
- Un deplacement dans un mur est refuse. Un deplacement vers un autre char
  vivant ne deplace pas le joueur, consomme son tour et signale une collision.
  Un deplacement sur un drapeau adverse signale le contact mais ne capture pas
  le drapeau.
- `<prev_hash>`, `<post_hash>` : exactement 16 chiffres hexadecimaux minuscules
  (valeur 64 bits, zeros de tete conserves). Les majuscules, valeurs trop
  courtes ou longues et prefixes `0x` sont mal formes.
- `<reason>` : un seul mot, sans espaces. Raisons emises par cette version :
  `not_your_turn`, `wrong_sequence`, `game_over`, `sender_mismatch`,
  `hash_mismatch`, `bad_player`, `dead_player`, `bad_action`, `blocked`.

Le parseur (`proto_parse`) distingue les lignes mal formees des messages
valides. Une ligne invalide est signalee par
`[warn] message mal forme ... ignore` et ne modifie pas l'etat de la partie.

### Exemple d'echange

Deux joueurs, partie 101, au debut du jeu :

```text
HELLO TANKDUEL/4 0 2 101 1       (P0 -> P1, TCP uniquement)
HELLO TANKDUEL/4 1 2 101 1       (P1 -> P0, TCP uniquement)
ACTION 101 0 0 MOVE_RIGHT <hash_initial>
ACK 101 0 <hash_apres_action>
ACTION 101 1 1 FIRE_UP <hash_apres_action>
ACK 101 1 <hash_suivant>
```

`turn 0` correspond a la premiere action de P0 ; `prev_hash` est le hash de
l'etat initial ; l'ACK transporte le hash apres l'application. La ligne de
journal de l'emetteur pour la meme action est :

```text
[send] P0, tour 0, MOVE_RIGHT | avant <hash_initial> -> apres <hash_apres_action>
```

## 3. Comportement des transports

### 3.1 TCP

- Chaque pair associe son socket a son propre `--port`
  (`SO_REUSEADDR`, `listen`).
- Pour eviter deux connexions par paire sans choisir de chef, le pair au
  **plus petit identifiant se connecte** a chaque identifiant superieur ; les
  identifiants superieurs acceptent les connexions. Avec `N` joueurs, on
  obtient le graphe complet de `N(N-1)/2` connexions, sans doublon.
- Le cote sortant envoie `HELLO` immediatement apres `connect`. Le cote qui
  accepte le lit, verifie que l'identifiant est configure et pas deja connecte,
  puis verifie `nplayers`, `game_id` et `map_id` avant de repondre avec son
  propre `HELLO`. Le cote sortant verifie egalement la reponse. Un delai
  depasse (15 s pour connexion/lecture, 20 s pour acceptation) ou une
  incoherence arrete le demarrage avec une erreur.
- Apres l'initialisation, les messages sont delimites par des retours a la
  ligne sur chaque connexion. Les tampons de reception sont propres a chaque
  pair ; une ligne partielle est conservee jusqu'a l'arrivee de `\n`. Une
  lecture courte, un EOF ou une ligne trop longue est fatal.
- TCP ne requiert pas d'accuse de reception applicatif pour la livraison, car
  il retransmet deja les donnees. Les messages `ACK` applicatifs restent
  necessaires pour confirmer que le pair a **applique** l'action et accepte
  le nouveau hash.

### 3.2 UDP

- Chaque pair lie une socket UDP a son `--port` et peut envoyer des messages a
  chaque autre pair.
- Un datagramme contient exactement une ligne de message. Un datagramme vide
  ou trop long, ou provenant d'une adresse/port absent de la liste `--peer`,
  est ignore (les sources inconnues ne recoivent pas de reponse).
- L'emetteur est identifie grace au pair configure dont le couple
  (IP, port) correspond a la source du datagramme. Cet identifiant sert a
  toutes les verifications : le champ `player` ne peut pas revendiquer un autre
  joueur.
- UDP ne garantit ni livraison, ni ordre, ni suppression des doublons ;
  l'application s'en charge :
  - le pair actif envoie immediatement `ACTION` a chaque pair qui ne l'a pas
    encore acquitte, puis **reemet le message toutes les 300 ms** ;
  - l'attente complete est limitee a **30 s** (`ACK_TIMEOUT_MS`) ;
  - chaque recepteur memorise la derniere action appliquee
    (`turn`, `sender`, `action`, `prev_hash`, `post_hash`). Si une copie
    identique arrive parce que l'ACK a ete perdu, il ne l'applique pas une
    seconde fois ; il renvoie `ACK <game> <turn> <post_hash>` si le hash
    memorise correspond toujours a l'etat courant ;
  - un ancien message ou un message altere qui n'est pas un doublon exact est
    refuse avec `wrong_sequence` ;
  - si le hash memorise ne correspond plus a l'etat courant, le doublon est
    refuse avec `wrong_sequence` au lieu de confirmer un hash perime.

Le mode TCP conserve egalement la derniere action appliquee, meme si un flux
fiable ne devrait pas produire de doublon.

### 3.3 Accord sur la carte

Tous les joueurs lancent le programme avec le meme choix `--map`. En TCP,
`map_id` est verifie dans la negociation `HELLO` et toute carte differente est
refusee avant le debut de la partie. En UDP, il n'y a pas de negociation de
connexion ; le hash d'etat initial transmis avec la premiere `ACTION` revele
une difference de carte, qui est refusee avec `hash_mismatch`. La carte
aleatoire est determinee par `game_id` et n'est pas tiree independamment sur
chaque pair.

### 3.4 Flux des spectateurs en lecture seule

L'option `--spectator-port` ouvre un serveur TCP distinct dans le processus
d'un joueur. Un observateur lance `--spectate HOST:PORT`. Chaque ligne `STATE`
contient les identifiants de partie et de carte, les metadonnees de tour, le
hash d'etat et les enregistrements fixes des chars et drapeaux
(`tank_x tank_y hp tank_alive flag_x flag_y flag_alive` pour chacun des quatre
emplacements). Le plateau est reconstruit a partir de `map_id` ; l'observateur
recalcule le hash et le verifie avant d'afficher l'etat.

L'hote envoie un snapshot initial puis un nouveau snapshot apres chaque action
appliquee. Les observateurs n'envoient jamais `ACTION`, `ACK` ou `REJECT` et ne
comptent pas dans la limite de 2 a 4 joueurs ni dans le quorum d'ACK. Ce flux
utilise TCP meme quand la partie utilise UDP ; il s'agit d'un canal d'affichage
passif, pas d'une autorite de jeu. Comme le protocole de jeu, il n'est pas
authentifie et ne doit etre expose que sur un reseau de confiance.

## 4. Machine a etats des tours

Tous les pairs demarrent avec `game_init_map(nplayers, game_id, map_id)` :
`turn = 0`, `current = 0`, plateau deterministe selectionne et positions de
depart fixes. P0 joue en premier. Aucun message de demarrage distinct n'est
necessaire : la configuration et l'etat initial deterministe suffisent.

```text
                 +-----------------------------+
                 |       ATTENTE_DISTANTE      |
                 | (pas mon tour : lire reseau)|
                 +--------------+--------------+
                                | ACTION valide pour le tour courant
                                v
                       appliquer, envoyer ACK, afficher
                                |
              +-----------------+------------------+
              |                                    |
              | c'est mon tour                     | c'est le tour d'un autre
              v                                    v
       +--------------+                    +-----------------------------+
       | SAISIE_LOCALE|                    |       ATTENTE_DISTANTE      |
       | lire commande|                    +-----------------------------+
       +------+-------+
              | action legale
              v
       appliquer localement, diffuser ACTION
       +---------------------------------+
       | ATTENTE_ACK (delai de 30 s)     |
       | UDP : nouvel essai toutes 300 ms|
       +----------------+----------------+
                        | ACK de tous, meme hash final
                        v
                 journaliser l'etat, afficher
                        |
                        v
          joueur suivant : moi -> SAISIE_LOCALE
                            autre -> ATTENTE_DISTANTE
```

Regles des deux etats d'attente :

- **ATTENTE_DISTANTE** (`wait_for_remote_turn`) : accepte une `ACTION`
  uniquement du joueur dont c'est le tour. Apres l'application de l'action, la
  fonction revient a la boucle principale, qui reevalue `game.current` : le
  pair saisit sa propre commande ou continue d'attendre. Ce retour est
  important si l'action appliquee fait passer le tour a ce pair.
- **ATTENTE_ACK** (`wait_for_acks`) : l'action locale est deja appliquee et
  diffusee. Seuls les messages `ACK`, `REJECT` ou `BYE` associes a cet echange
  sont pertinents. Toute `ACTION` recue est refusee (`not_your_turn`,
  `wrong_sequence` ou `game_over`, selon le cas) et n'est pas appliquee ; le
  joueur suivant ne peut donc pas modifier l'etat avant la fin des ACK du pair
  actif. Les `ACK`/`REJECT` perimes d'un autre tour sont ignores.
- Un ACK n'est compte qu'une fois par pair, et uniquement pour le `game_id` et
  le `turn` en cours. Si son `post_hash` differe, `[DIVERGENCE]` est signale et
  la partie s'arrete.
- Un `REJECT` pour l'echange courant arrete la partie avec une erreur : des
  pairs honnetes ne doivent pas continuer apres un desaccord.
- `BYE`, EOF, une erreur de socket ou le delai de 30 s arrete la partie avec
  une erreur locale et le code de sortie 1.

## 5. Ordre de verification d'une `ACTION` recue

`process_incoming_action` execute ces verifications dans l'ordre et s'arrete a
la premiere erreur :

1. **Identifiant de partie** — une action pour une autre partie est ignoree
   silencieusement (pas de `REJECT`).
2. **Identite de l'emetteur** — `player` doit correspondre a l'emetteur deduit
   de la connexion TCP ou de l'adresse UDP. Sinon : `REJECT sender_mismatch`,
   avec journalisation `[security]`.
3. **Cache de doublons** — si `turn`, `sender`, `action` et `prev_hash`
   correspondent a la derniere action appliquee :
   - si la partie a exactement une action d'avance et que le hash courant
     correspond au `post_hash` memorise, renvoyer l'ACK et terminer le
     traitement (nouvel essai apres perte de l'ACK) ;
   - sinon, envoyer `REJECT wrong_sequence`.
4. **Fin de partie** — aucune action n'est acceptee apres `finished = 1` ;
   envoyer `REJECT game_over`.
5. **Sequence** — `turn` doit correspondre a `game.turn` local ; sinon,
   envoyer `REJECT wrong_sequence` (le journal indique la valeur attendue).
6. **Hash precedent** — `prev_hash` doit correspondre au hash local courant.
   Sinon, envoyer `REJECT hash_mismatch`, journaliser `[DIVERGENCE]` avec les
   deux valeurs et arreter la partie avec une erreur.
7. **Regles deterministes** (`game_validate`) : partie non terminee, sequence
   correcte, identifiant de joueur valide, bon joueur, char vivant, action
   valide et, pour un deplacement, destination hors des murs. Une case occupee
   par un char provoque une collision : le char reste en place et le tour est
   consomme. Les tirs suivent leur direction et s'arretent a la premiere cible
   ou au premier mur. Un drapeau adverse touche est detruit et son proprietaire
   est elimine.
   En cas d'echec : envoyer `REJECT <raison>` sans modifier l'etat. (Le pair
   actif local verifie aussi les regles avant la diffusion et un emetteur
   honnete n'envoie donc pas d'action illegale.)
8. **Application et accuse** — `game_apply` fait avancer l'etat, le pair
   memorise l'action appliquee, calcule `post_hash = game_hash(game)`, envoie
   `ACK <game> <turn> <post_hash>` a l'emetteur, journalise l'action et l'etat,
   puis redessine le plateau.

Le pair actif effectue les memes verifications avant d'appliquer sa propre
action. Il fait confiance a son etat local et exige que le `post_hash` de
chaque ACK corresponde au sien.

## 6. Etat du jeu, hash et detection des divergences

`GameState` contient le nombre de joueurs, l'identifiant de partie,
l'identifiant de carte selectionnee, `turn`, `current`, `finished`, `winner`,
un enregistrement `Tank` par emplacement (x, y, PV, vivant), un enregistrement
`Flag` par emplacement (x, y de base, vivant) et le plateau de 11 × 11. Les
regles de `src/game.c` sont pures et deterministes : un meme etat et une meme
action produisent le meme etat suivant sur chaque pair.

`game_hash` calcule un hash 64 bits de style FNV-1a (base
`1469598103934665603`, nombre premier `1099511628211`) sur un flux d'octets
determine :

1. l'etiquette `0x54414e4b` (`"TANK"`), `nplayers`, `game_id`, `turn`,
   `current`, `finished`, `winner + 1` ;
2. pour les quatre emplacements de char (y compris les emplacements inutilises) :
   `x + 1`, `y + 1`, PV, vivant, puis `x + 1`, `y + 1`, vivant pour le drapeau ;
3. chaque case du plateau, dans l'ordre des lignes.

L'identifiant numerique `map_id` est negocie dans le `HELLO` TCP ; les cases du
plateau resultant sont incluses dans le hash d'etat. En UDP, le `prev_hash` de
la premiere action detecte donc une carte differente avant son application.

Les champs de plusieurs octets sont ajoutes du plus significatif au moins
significatif. Le resultat s'affiche sous forme de 16 chiffres hexadecimaux
minuscules. Ce hash est une somme de controle de coherence, **pas un hash
cryptographique** : il detecte les divergences accidentelles ou d'implementation
et permet a un attaquant passif ou actif de verifier un etat devine, mais ne
garantit pas l'authenticite.

Detection des divergences :

- **Cote recepteur :** un `prev_hash` different du hash courant declenche
  `[DIVERGENCE]` et `REJECT hash_mismatch`. Une regle non respectee declenche
  `REJECT <raison>`.
- **Cote emetteur :** apres la diffusion, le pair actif compare le `post_hash`
  de chaque ACK au sien. Une difference declenche `[DIVERGENCE]` ; un `REJECT`
  recu arrete la partie. L'emetteur ne masque jamais un desaccord et n'accepte
  jamais un ensemble partiel d'ACK.
- **Doublons/rejeu :** un nouvel essai exactement identique n'est acquitte a
  nouveau que si l'etat memorise correspond toujours. Les anciens tours et les
  essais modifies sont refuses ; un paquet rejoue ne peut donc pas deplacer un
  char deux fois ou effacer un etat ulterieur.
- **Arret :** en cas d'erreur, le pair affiche le hash local, se termine avec
  le code 1 et n'envoie plus d'action. Les autres pairs apprennent le probleme
  grace au `REJECT`, a l'absence d'ACK (ou au delai depasse) ou a la fermeture
  de la connexion. Le logiciel ne tente ni annulation ni resynchronisation ;
  cela sortirait du sujet et necessiterait un protocole d'accord distinct.

## 7. Taille des messages et securite de l'analyse

- Les lignes sont construites avec un formatage borne de type `snprintf` dans
  un tampon de 512 octets ; toute troncature est refusee.
- Les donnees TCP sont accumulees dans un tampon borne par connexion ; une
  ligne incomplete depassant la limite est une erreur fatale de protocole.
- Les donnees UDP sont lues dans un tampon de 2048 octets ; les datagrammes qui
  ne contiennent pas exactement une ligne valide et de taille autorisee sont
  ignores.
- Les identifiants, tailles et nombres analyses sont verifies avant utilisation.
- `SIGPIPE` est ignore afin que la fermeture d'un pair TCP renvoie une erreur au
  lieu d'arreter le processus silencieusement.

## 8. Limites de securite

Le protocole n'integre volontairement aucune authentification. Consequences
presentees comme scenarios de laboratoire dans `docs/RAPPORT.md` :

| Propriete | Comportement actuel | Risque |
|---|---|---|
| Confidentialite | ASCII en clair sur le reseau | toute personne situee sur le chemin peut lire les actions et reconstruire le plateau |
| Authentification de l'emetteur | correspondance de connexion TCP ou adresse/port source UDP | usurpation ou injection sur le chemin pouvant imiter le joueur actif |
| Integrite des messages | somme de controle non cle dans `prev_hash`, sans MAC | un attaquant connaissant l'etat peut forger une action coherente |
| Protection contre le rejeu | numero de tour, chaine de hash precedent et cache de la derniere action | empeche les rejeux simples, mais pas une nouvelle action forgee pour le tour courant |
| Disponibilite | deconnexion, `REJECT`, expiration du delai ou paquet incorrect arretent la partie | deni de service facile |
| Gestion des cles | aucune | une solution par HMAC/signatures exige une cle prepartagee ou des cles publiques |

Pour une version de production, on pourrait authentifier chaque message avec
HMAC-SHA256 et une cle prepartagee (ou signer les actions avec des cles par
joueur), deriver des cles de session a partir d'un nonce negocie, utiliser TLS
en TCP et DTLS en UDP (ou un protocole de type Noise), inclure le hash complet
du message precedent ou un nonce par tour dans les donnees authentifiees, et
definir une regle decentralisee de reprise apres deconnexion. Meme avec ces
mesures, un jeu entierement pair a pair sans configuration de confiance doit
encore definir a qui appartiennent les identites des joueurs.
