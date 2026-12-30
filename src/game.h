#ifndef TANK_BATTLE_GAME_H
#define TANK_BATTLE_GAME_H

#include <stddef.h>
#include <stdint.h>

#define BOARD_W 11
#define BOARD_H 11
#define MAX_PLAYERS 4
#define MIN_PLAYERS 2
#define TANK_HP 2

#define MAP_CLASSIC 1
#define MAP_CROSSROADS 2
#define MAP_FORTRESS 3
#define MAP_RANDOM 4

typedef enum {
    ACT_MOVE_N = 0,
    ACT_MOVE_E = 1,
    ACT_MOVE_S = 2,
    ACT_MOVE_W = 3,
    ACT_FIRE_N = 4,
    ACT_FIRE_E = 5,
    ACT_FIRE_S = 6,
    ACT_FIRE_W = 7
} Action;

typedef struct {
    int x;
    int y;
    int hp;
    int alive;
} Tank;

typedef struct {
    int x;
    int y;
    int alive;
} Flag;

typedef struct {
    int nplayers;
    uint32_t game_id;
    int map_id;
    uint32_t turn;      /* numero de sequence de la prochaine action */
    int current;        /* joueur dont c'est le tour */
    int finished;
    int winner;         /* -1 si la partie est en cours ou sans vainqueur */
    Tank tanks[MAX_PLAYERS];
    Flag flags[MAX_PLAYERS];
    char board[BOARD_H][BOARD_W + 1];
} GameState;

const char *game_action_name(Action action);
int game_action_from_name(const char *name, Action *out);
void game_init(GameState *game, int nplayers, uint32_t game_id);
int game_init_map(GameState *game, int nplayers, uint32_t game_id, int map_id);
const char *game_map_name(int map_id);

/*
 * Renvoie NULL si l'action est legale dans cet etat, sinon une raison courte
 * lisible par la machine, par exemple "not_your_turn" ou "blocked".
 */
const char *game_validate(const GameState *game, uint32_t turn, int player,
                          Action action);

/* Verifie et applique une action. Renvoie 0 si elle reussit, -1 sinon. */
int game_apply(GameState *game, int player, Action action);

uint64_t game_hash(const GameState *game);
int game_alive_count(const GameState *game);

void game_render(const GameState *game, int local_id, const char *proto_name,
                 int use_ansi);

#endif
