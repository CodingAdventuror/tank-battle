# Specification du protocole — Tank Duel P2P

## 1. Vue generale

Tank Duel P2P utilise le protocole applicatif `TANKDUEL/4`. Chaque pair
conserve une copie locale de la partie et applique uniquement les actions
validées. Tous les échanges sont constitués de lignes ASCII terminées par `\n`,
limitées à 512 octets.

- De 2 à 4 joueurs.
- Aucun serveur central ni coordinateur.
- Même format applicatif sur TCP et UDP.
- Aucun chiffrement ni aucune authentification.

## 2. Messages

| Message | Format |
|---|---|
| `HELLO` | `HELLO TANKDUEL/4 <id> <nplayers> <game_id> <map_id>` |
| `ACTION` | `ACTION <game_id> <turn> <player> <action> <prev_hash>` |
| `ACK` | `ACK <game_id> <turn> <post_hash>` |
| `REJECT` | `REJECT <game_id> <turn> <player> <reason>` |
| `BYE` | `BYE <game_id>` |
| `STATE` | `STATE <game_id> <map_id> <nplayers> <turn> <current> <finished> <winner> <hash> <données>` |

### Champs

- `<id>` et `<player>` : identifiant décimal de 0 à `nplayers - 1`.
- `<nplayers>` : entier de 2 à 4.
- `<game_id>` : identifiant entier sans signe sur 32 bits.
- `<map_id>` : `1` classic, `2` crossroads, `3` fortress ou `4` random.
- `<turn>` : numéro de séquence de l'action, commençant à 0.
- `<action>` : une action de mouvement ou de tir :
  `MOVE_UP`, `MOVE_RIGHT`, `MOVE_DOWN`, `MOVE_LEFT`,
  `FIRE_UP`, `FIRE_RIGHT`, `FIRE_DOWN`, `FIRE_LEFT`.
- `<prev_hash>` et `<post_hash>` : exactement 16 chiffres hexadécimaux
  minuscules représentant un hash 64 bits.

Les champs supplémentaires, inconnus ou mal formés sont rejetés.

## 3. TCP

Chaque joueur écoute sur `--port`. Pour éviter une double connexion, le pair
d'identifiant minimal se connecte aux identifiants supérieurs :

```text
nombre de connexions = N × (N - 1) / 2
```

Après chaque connexion TCP :

1. Le pair sortant envoie `HELLO`.
2. Les deux extrémités vérifient `nplayers`, `game_id` et `map_id`.
3. Toute configuration différente entraîne l'arrêt de la connexion.

Les lignes sont séparées par `\n`. Les données partielles sont conservées entre
deux lectures jusqu'à recevoir une ligne complète. TCP garantit la livraison
des octets, mais `ACK` reste obligatoire pour confirmer l'application de
l'action et son hash résultant.

## 4. UDP

Chaque pair lie une socket UDP à `--port` et envoie les messages directement
aux ports des autres pairs configurés dans `--peer`.

- UDP n'utilise pas de `HELLO`.
- Un datagramme contient exactement une ligne.
- Une `ACTION` est réémise toutes les 300 ms jusqu'à l'acquittement.
- Le timeout global est fixé à 30 secondes.
- La dernière action appliquée est mémorisée pour éviter les doubles applications.
- Un paquet d'une adresse ou d'un port non configuré est ignoré.

Si une copie identique arrive après une perte d'`ACK`, le pair renvoie
`ACK` avec le hash mémorisé. Une ancienne action ou une action modifiée reçoit
`REJECT wrong_sequence`.

## 5. Spectateur

`--spectator-port PORT` ouvre un serveur TCP séparé. Un observateur utilise :

```text
./tank_battle --spectate HOST:PORT
```

Le spectateur reçoit uniquement des lignes `STATE` :

- snapshot initial ;
- nouveau snapshot après chaque action appliquée.

Il ne participe ni aux tours ni aux `ACK`. Ce flux reste en TCP même lorsque
la partie utilise UDP.

## 6. Validation d'une ACTION

À la réception d'une `ACTION`, le pair vérifie dans l'ordre :

1. Que `game_id` correspond à la partie locale.
2. Que `player` correspond à l'identité réseau du pair émetteur.
3. Que le message n'est pas un doublon déjà appliqué.
4. Que la partie n'est pas terminée.
5. Que `turn` correspond à `game.turn`.
6. Que `prev_hash` correspond au hash local courant.
7. Que l'action respecte les règles du jeu.

Une erreur produit `REJECT <game_id> <turn> <player> <reason>` ou déclenche
`[DIVERGENCE]` pour une différence de hash. Les principales raisons sont :

- `not_your_turn`
- `wrong_sequence`
- `game_over`
- `sender_mismatch`
- `hash_mismatch`
- `bad_player`
- `dead_player`
- `bad_action`
- `blocked`

Après validation, le pair applique l'action, calcule le nouveau hash et envoie :

```text
ACK <game_id> <turn> <post_hash>
```

Le joueur actif attend les `ACK` des autres pairs. Un `ACK` sans le hash final
attendu déclenche une divergence.

## 7. Règles déterministes

L'état contient :

- nombre de joueurs, partie, carte, tour et joueur courant ;
- état terminé et vainqueur ;
- char de chaque emplacement : position, PV et statut ;
- drapeau de chaque emplacement : position et statut ;
- plateau de 11 × 11.

Chaque action consommant un tour :

- un déplacement avance d'une case ou est bloqué par un mur ou un char ;
- toucher un char adverse ne le déplace pas ;
- un tir parcourt sa direction jusqu'au premier mur, char vivant ou drapeau ;
- un char touché perd 1 PV ;
- toucher un drapeau adverse détruit ce drapeau et élimine son propriétaire ;
- se déplacer sur un drapeau adverse ne le capture pas.

P0 commence. Les joueurs vivants jouent dans l'ordre de leurs identifiants ;
les joueurs éliminés sont ignorés.

## 8. Cohérence FNV-1a

Le hash d'état est un FNV-1a sur 64 bits :

- base : `1469598103934665603`
- prime : `1099511628211`
- affichage : 16 chiffres hexadécimaux minuscules.

Le calcul couvre la partie, les joueurs, les positions, les PV, les drapeaux,
le joueur courant, l'état final et toutes les cases du plateau.
La chaîne attendue est :

```text
H0 -> H1 -> H2 -> ...
```

Les valeurs `prev_hash` et `post_hash` permettent de détecter les écarts entre
états locaux. Ce hash est une somme de contrôle de cohérence, pas un mécanisme
cryptographique : il ne garantit ni l'intégrité ni l'identité d'un pair.

## 9. Sécurité et limites

Le protocole est volontairement vulnérable aux usages suivants :

- lecture passive des messages en clair ;
- usurpation d'une identité ou d'une adresse réseau ;
- injection ou rejeu d'une `ACTION` ;
- envoi d'un faux `ACK` ou `REJECT` ;
- déconnexion forcée ou déni de service.

Une protection réelle nécessiterait TLS ou DTLS, une authentification des
messages avec clés partagées ou certificats, des compteurs anti-rejeu et une
procédure décentralisée de reprise.
