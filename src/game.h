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
    DIR_N = 0,
    DIR_E = 1,
    DIR_S = 2,
    DIR_W = 3
} Direction;

typedef enum {
    ACT_ROT_L = 0,
    ACT_ROT_R = 1,
    ACT_MOVE = 2,
    ACT_FIRE = 3
} Action;

typedef struct {
    int x;
    int y;
    Direction dir;
    int hp;
    int alive;
} Tank;

typedef struct {
    int nplayers;
    uint32_t game_id;
    int map_id;
    uint32_t turn;      /* sequence number of the next action */
    int current;        /* player whose turn it is */
    int finished;
    int winner;         /* -1 when there is no winner / game is running */
    Tank tanks[MAX_PLAYERS];
    char board[BOARD_H][BOARD_W + 1];
} GameState;

const char *game_action_name(Action action);
int game_action_from_name(const char *name, Action *out);
const char *game_dir_name(Direction dir);

void game_init(GameState *game, int nplayers, uint32_t game_id);
int game_init_map(GameState *game, int nplayers, uint32_t game_id, int map_id);
const char *game_map_name(int map_id);

/*
 * Returns NULL when the action is legal for this state, otherwise a short
 * machine-readable reason such as "not_your_turn" or "blocked".
 */
const char *game_validate(const GameState *game, uint32_t turn, int player,
                          Action action);

/* Validates and applies an action. Returns 0 on success, -1 when illegal. */
int game_apply(GameState *game, int player, Action action);

uint64_t game_hash(const GameState *game);
int game_alive_count(const GameState *game);

void game_render(const GameState *game, int local_id, const char *proto_name,
                 int use_ansi);

#endif
