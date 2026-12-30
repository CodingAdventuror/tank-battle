#ifndef TANK_BATTLE_PROTOCOL_H
#define TANK_BATTLE_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#include "game.h"

#define PROTO_MAGIC "TANKDUEL/4"
#define PROTO_LINE_MAX 512

typedef enum {
    MSG_UNKNOWN = 0,
    MSG_HELLO,
    MSG_ACTION,
    MSG_ACK,
    MSG_REJECT,
    MSG_BYE,
    MSG_STATE
} MessageType;

typedef struct {
    MessageType type;
    int peer_id;          /* HELLO : identifiant de l'emetteur */
    int player;           /* ACTION / REJECT : identifiant du joueur */
    int nplayers;         /* HELLO : nombre total de joueurs */
    int map_id;           /* HELLO / STATE : carte selectionnee */
    int current;          /* STATE : prochain joueur */
    int finished;         /* STATE : indicateur de fin de partie */
    int winner;           /* STATE : -1 tant que la partie est en cours */
    uint32_t game_id;
    uint32_t turn;
    int action;           /* ACTION : valeur de l'enumeration Action */
    uint64_t hash;        /* ACTION : hash precedent ; ACK : nouveau hash */
    char reason[64];      /* REJECT : raison lisible par la machine */
    Tank tanks[MAX_PLAYERS]; /* STATE : etat complet des joueurs */
    Flag flags[MAX_PLAYERS]; /* STATE : etat des drapeaux de base */
} Message;

int proto_format_hello(char *buf, size_t cap, int peer_id, int nplayers,
                       uint32_t game_id, int map_id);
int proto_format_action(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                        int player, int action, uint64_t prev_hash);
int proto_format_ack(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                     uint64_t post_hash);
int proto_format_reject(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                        int player, const char *reason);
int proto_format_bye(char *buf, size_t cap, uint32_t game_id);
int proto_format_state(char *buf, size_t cap, const GameState *game);

/* Renvoie 0 si la ligne est un message valide du protocole, -1 sinon. */
int proto_parse(const char *line, Message *out);

#endif
