#ifndef TANK_BATTLE_PROTOCOL_H
#define TANK_BATTLE_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#include "game.h"

#define PROTO_MAGIC "TANKDUEL/2"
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
    int peer_id;          /* HELLO: sender id */
    int player;           /* ACTION / REJECT: player id */
    int nplayers;         /* HELLO: total number of players */
    int map_id;           /* HELLO / STATE: shared map selection */
    int current;          /* STATE: next player */
    int finished;         /* STATE: game-over flag */
    int winner;           /* STATE: -1 while the game is active */
    uint32_t game_id;
    uint32_t turn;
    int action;           /* ACTION: Action enum value */
    uint64_t hash;        /* ACTION: previous state hash; ACK: new state hash */
    char reason[64];      /* REJECT: machine-readable reason */
    Tank tanks[MAX_PLAYERS]; /* STATE: complete player snapshot */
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

/* Returns 0 when the line is a valid protocol message, -1 otherwise. */
int proto_parse(const char *line, Message *out);

#endif
