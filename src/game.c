#include "game.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char *const BOARD_CLASSIC[BOARD_H] = {
    "###########",
    "#.........#",
    "#.#.....#.#",
    "#....#....#",
    "#..#...#..#",
    "#....#....#",
    "#..#...#..#",
    "#....#....#",
    "#.#.....#.#",
    "#.........#",
    "###########"
};

static const char *const BOARD_CROSSROADS[BOARD_H] = {
    "###########",
    "#.........#",
    "#..#...#..#",
    "#..#...#..#",
    "#....#....#",
    "#.........#",
    "#....#....#",
    "#..#...#..#",
    "#..#...#..#",
    "#.........#",
    "###########"
};

static const char *const BOARD_FORTRESS[BOARD_H] = {
    "###########",
    "#.........#",
    "#.#.....#.#",
    "#.........#",
    "#..#...#..#",
    "#....#....#",
    "#..#...#..#",
    "#.........#",
    "#.#.....#.#",
    "#.........#",
    "###########"
};

static const int START_X[MAX_PLAYERS] = {1, 9, 9, 1};
static const int START_Y[MAX_PLAYERS] = {1, 9, 1, 9};

static const int DX[4] = {0, 1, 0, -1};
static const int DY[4] = {-1, 0, 1, 0};

const char *game_map_name(int map_id)
{
    switch (map_id) {
    case MAP_CLASSIC: return "Classique";
    case MAP_CROSSROADS: return "Carrefour";
    case MAP_FORTRESS: return "Forteresse";
    case MAP_RANDOM: return "Arene aleatoire";
    }
    return "Inconnue";
}

static uint32_t next_random(uint32_t *state)
{
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    *state = value;
    return value;
}

static void generate_random_board(GameState *game)
{
    uint32_t rng = game->game_id ^ UINT32_C(0x9e3779b9);
    int walls;
    int placed = 0;
    int y;
    int x;

    if (rng == 0) {
        rng = UINT32_C(0x6d2b79f5);
    }
    for (y = 0; y < BOARD_H; y++) {
        for (x = 0; x < BOARD_W; x++) {
            game->board[y][x] =
                (x == 0 || y == 0 || x == BOARD_W - 1 || y == BOARD_H - 1)
                    ? '#' : '.';
        }
        game->board[y][BOARD_W] = '\0';
    }

    walls = 4 + (int)(next_random(&rng) % 3U);
    while (placed < walls) {
        static const int rx[4] = {0, 1, 2, 3};
        int x0 = 2 + (int)(next_random(&rng) % 3U);
        int y0 = 2 + (int)(next_random(&rng) % 3U);
        int i;
        int added = 0;

        for (i = 0; i < 4; i++) {
            int x1;
            int y1;
            switch (rx[i]) {
            case 0: x1 = x0;     y1 = y0;     break;
            case 1: x1 = 10-y0;  y1 = x0;     break;
            case 2: x1 = 10-x0;  y1 = 10-y0;  break;
            default:x1 = y0;     y1 = 10-x0;  break;
            }
            if (game->board[y1][x1] == '.') {
                game->board[y1][x1] = '#';
                added = 1;
            }
        }
        if (added) {
            placed++;
        }
    }
}

const char *game_action_name(Action action)
{
    switch (action) {
    case ACT_MOVE_N: return "MOVE_UP";
    case ACT_MOVE_E: return "MOVE_RIGHT";
    case ACT_MOVE_S: return "MOVE_DOWN";
    case ACT_MOVE_W: return "MOVE_LEFT";
    case ACT_FIRE_N: return "FIRE_UP";
    case ACT_FIRE_E: return "FIRE_RIGHT";
    case ACT_FIRE_S: return "FIRE_DOWN";
    case ACT_FIRE_W: return "FIRE_LEFT";
    }
    return "?";
}

int game_action_from_name(const char *name, Action *out)
{
    if (name == NULL || out == NULL) {
        return -1;
    }
    for (int action = ACT_MOVE_N; action <= ACT_FIRE_W; action++) {
        if (strcmp(name, game_action_name((Action)action)) == 0) {
            *out = (Action)action;
            return 0;
        }
    }
    return -1;
}

static int is_wall(const GameState *game, int x, int y)
{
    if (x < 0 || x >= BOARD_W || y < 0 || y >= BOARD_H) {
        return 1;
    }
    return game->board[y][x] == '#';
}

static int tank_at(const GameState *game, int x, int y, int ignore_player)
{
    int i;
    for (i = 0; i < game->nplayers; i++) {
        if (i == ignore_player) {
            continue;
        }
        if (game->tanks[i].alive && game->tanks[i].x == x &&
            game->tanks[i].y == y) {
            return i;
        }
    }
    return -1;
}

static int flag_at(const GameState *game, int x, int y, int ignore_player)
{
    int i;
    for (i = 0; i < game->nplayers; i++) {
        if (i != ignore_player && game->flags[i].alive &&
            game->flags[i].x == x && game->flags[i].y == y) {
            return i;
        }
    }
    return -1;
}

int game_alive_count(const GameState *game)
{
    int i;
    int alive = 0;
    for (i = 0; i < game->nplayers; i++) {
        if (game->tanks[i].alive) {
            alive++;
        }
    }
    return alive;
}

void game_init(GameState *game, int nplayers, uint32_t game_id)
{
    (void)game_init_map(game, nplayers, game_id, MAP_CLASSIC);
}

int game_init_map(GameState *game, int nplayers, uint32_t game_id, int map_id)
{
    int i;

    if (game == NULL || nplayers < MIN_PLAYERS || nplayers > MAX_PLAYERS ||
        map_id < MAP_CLASSIC || map_id > MAP_RANDOM) {
        return -1;
    }

    memset(game, 0, sizeof(*game));
    game->nplayers = nplayers;
    game->game_id = game_id;
    game->map_id = map_id;
    game->turn = 0;
    game->current = 0;
    game->finished = 0;
    game->winner = -1;

    if (map_id == MAP_RANDOM) {
        generate_random_board(game);
    } else {
        const char *const *template = map_id == MAP_CLASSIC ? BOARD_CLASSIC :
            (map_id == MAP_CROSSROADS ? BOARD_CROSSROADS : BOARD_FORTRESS);
        for (i = 0; i < BOARD_H; i++) {
            memcpy(game->board[i], template[i], BOARD_W);
            game->board[i][BOARD_W] = '\0';
        }
    }

    for (i = 0; i < MAX_PLAYERS; i++) {
        if (i < nplayers) {
            game->tanks[i].x = START_X[i];
            game->tanks[i].y = START_Y[i];
            game->tanks[i].hp = TANK_HP;
            game->tanks[i].alive = 1;
            game->flags[i].x = START_X[i];
            game->flags[i].y = START_Y[i];
            game->flags[i].alive = 1;
        } else {
            game->tanks[i].x = -1;
            game->tanks[i].y = -1;
            game->tanks[i].hp = 0;
            game->tanks[i].alive = 0;
            game->flags[i].x = -1;
            game->flags[i].y = -1;
            game->flags[i].alive = 0;
        }
    }
    return 0;
}

const char *game_validate(const GameState *game, uint32_t turn, int player,
                          Action action)
{
    const Tank *tank;
    int direction;
    int is_move;

    if (game->finished) {
        return "game_over";
    }
    if (turn != game->turn) {
        return "wrong_sequence";
    }
    if (player < 0 || player >= game->nplayers) {
        return "bad_player";
    }
    if (player != game->current) {
        return "not_your_turn";
    }
    if (!game->tanks[player].alive) {
        return "dead_player";
    }
    if (action < ACT_MOVE_N || action > ACT_FIRE_W) {
        return "bad_action";
    }

    tank = &game->tanks[player];
    is_move = action <= ACT_MOVE_W;
    direction = is_move ? (int)action - ACT_MOVE_N :
                          (int)action - ACT_FIRE_N;
    if (is_move) {
        int nx = tank->x + DX[direction];
        int ny = tank->y + DY[direction];
        if (is_wall(game, nx, ny)) {
            return "blocked";
        }
    }

    return NULL;
}

int game_apply(GameState *game, int player, Action action)
{
    Tank *tank;
    int direction;
    int i;

    if (game_validate(game, game->turn, player, action) != NULL) {
        return -1;
    }

    tank = &game->tanks[player];
    if (action <= ACT_MOVE_W) {
        direction = (int)action - ACT_MOVE_N;
        {
            int nx = tank->x + DX[direction];
            int ny = tank->y + DY[direction];
            if (tank_at(game, nx, ny, player) < 0) {
                tank->x = nx;
                tank->y = ny;
            }
        }
    } else {
        direction = (int)action - ACT_FIRE_N;
        {
            int cx = tank->x + DX[direction];
            int cy = tank->y + DY[direction];
            while (!is_wall(game, cx, cy)) {
                int flag = flag_at(game, cx, cy, player);
                if (flag >= 0) {
                    game->flags[flag].alive = 0;
                    game->tanks[flag].hp = 0;
                    game->tanks[flag].alive = 0;
                    break;
                }
                {
                    int hit = tank_at(game, cx, cy, player);
                    if (hit >= 0) {
                        game->tanks[hit].hp--;
                        if (game->tanks[hit].hp <= 0) {
                            game->tanks[hit].hp = 0;
                            game->tanks[hit].alive = 0;
                        }
                        break;
                    }
                }
                cx += DX[direction];
                cy += DY[direction];
            }
        }
    }

    game->turn++;

    {
        int alive = game_alive_count(game);
        if (alive <= 1) {
            game->finished = 1;
            game->winner = -1;
            for (i = 0; i < game->nplayers; i++) {
                if (game->tanks[i].alive) {
                    game->winner = i;
                    break;
                }
            }
            if (game->winner >= 0) {
                game->current = game->winner;
            }
        } else {
            int next = (player + 1) % game->nplayers;
            while (!game->tanks[next].alive) {
                next = (next + 1) % game->nplayers;
            }
            game->current = next;
        }
    }

    return 0;
}

static void hash_byte(uint64_t *h, uint8_t value)
{
    *h ^= (uint64_t)value;
    *h *= UINT64_C(1099511628211);
}

static void hash_u32(uint64_t *h, uint32_t value)
{
    hash_byte(h, (uint8_t)(value >> 24));
    hash_byte(h, (uint8_t)(value >> 16));
    hash_byte(h, (uint8_t)(value >> 8));
    hash_byte(h, (uint8_t)value);
}

uint64_t game_hash(const GameState *game)
{
    uint64_t h = UINT64_C(1469598103934665603);
    int i;
    int x;
    int y;

    hash_u32(&h, 0x54414e4bU); /* « TANK » */
    hash_u32(&h, (uint32_t)game->nplayers);
    hash_u32(&h, game->game_id);
    hash_u32(&h, game->turn);
    hash_u32(&h, (uint32_t)game->current);
    hash_u32(&h, (uint32_t)game->finished);
    hash_u32(&h, (uint32_t)(game->winner + 1));

    for (i = 0; i < MAX_PLAYERS; i++) {
        hash_u32(&h, (uint32_t)(game->tanks[i].x + 1));
        hash_u32(&h, (uint32_t)(game->tanks[i].y + 1));
        hash_u32(&h, (uint32_t)game->tanks[i].hp);
        hash_u32(&h, (uint32_t)game->tanks[i].alive);
        hash_u32(&h, (uint32_t)(game->flags[i].x + 1));
        hash_u32(&h, (uint32_t)(game->flags[i].y + 1));
        hash_u32(&h, (uint32_t)game->flags[i].alive);
    }

    for (y = 0; y < BOARD_H; y++) {
        for (x = 0; x < BOARD_W; x++) {
            hash_byte(&h, (uint8_t)game->board[y][x]);
        }
    }

    return h;
}

void game_render(const GameState *game, int local_id, const char *proto_name,
                 int use_ansi)
{
    int x;
    int y;
    int i;

    if (use_ansi) {
        printf("\033[H\033[2J");
    }

    printf("==================== TANK DUEL P2P ====================\n");
    printf("Partie %" PRIu32 " | %s | Vous : P%d | Tour : %" PRIu32 " | ",
           game->game_id, proto_name, local_id, game->turn);
    if (game->finished) {
        if (game->winner >= 0) {
            printf("VAINQUEUR : P%d\n", game->winner);
        } else {
            printf("MATCH NUL (aucun joueur restant)\n");
        }
    } else {
        printf("Au tour de : P%d\n", game->current);
    }
    printf("\n");

    printf("     ");
    for (x = 0; x < BOARD_W; x++) {
        printf("%d", x % 10);
    }
    printf("\n");

    for (y = 0; y < BOARD_H; y++) {
        char row[BOARD_W + 1];
        memcpy(row, game->board[y], BOARD_W);
        row[BOARD_W] = '\0';
        for (i = 0; i < game->nplayers; i++) {
            if (game->flags[i].alive && game->flags[i].y == y &&
                game->flags[i].x >= 0 && game->flags[i].x < BOARD_W) {
                row[game->flags[i].x] = (char)('a' + i);
            }
        }
        for (i = 0; i < game->nplayers; i++) {
            if (game->tanks[i].alive && game->tanks[i].y == y &&
                game->tanks[i].x >= 0 && game->tanks[i].x < BOARD_W) {
                row[game->tanks[i].x] = (char)('0' + i);
            }
        }
        printf(" %2d  %s\n", y, row);
    }

    printf("\n");
    for (i = 0; i < game->nplayers; i++) {
        const Tank *t = &game->tanks[i];
        printf(" P%d : %-10s PV %d  pos. (%d,%d)  drapeau %s en (%d,%d)",
               i, t->alive ? "EN JEU" : "ELIMINE", t->hp, t->x, t->y,
               game->flags[i].alive ? "INTACT" : "DETRUIT",
               game->flags[i].x, game->flags[i].y);
        if (i == local_id) {
            printf("  <- vous");
        }
        if (!game->finished && i == game->current) {
            printf("  <- joue");
        }
        printf("\n");
    }
    printf("=======================================================\n");
    fflush(stdout);
}
