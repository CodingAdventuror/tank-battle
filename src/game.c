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
static const Direction START_DIR[MAX_PLAYERS] = {DIR_E, DIR_W, DIR_S, DIR_N};

static const int DX[4] = {0, 1, 0, -1};
static const int DY[4] = {-1, 0, 1, 0};

const char *game_map_name(int map_id)
{
    switch (map_id) {
    case MAP_CLASSIC: return "Classic";
    case MAP_CROSSROADS: return "Crossroads";
    case MAP_FORTRESS: return "Fortress";
    case MAP_RANDOM: return "Random arena";
    }
    return "Unknown";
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
    case ACT_ROT_L: return "ROT_L";
    case ACT_ROT_R: return "ROT_R";
    case ACT_MOVE:  return "MOVE";
    case ACT_FIRE:  return "FIRE";
    }
    return "?";
}

int game_action_from_name(const char *name, Action *out)
{
    if (name == NULL || out == NULL) {
        return -1;
    }
    if (strcmp(name, "ROT_L") == 0) {
        *out = ACT_ROT_L;
    } else if (strcmp(name, "ROT_R") == 0) {
        *out = ACT_ROT_R;
    } else if (strcmp(name, "MOVE") == 0) {
        *out = ACT_MOVE;
    } else if (strcmp(name, "FIRE") == 0) {
        *out = ACT_FIRE;
    } else {
        return -1;
    }
    return 0;
}

const char *game_dir_name(Direction dir)
{
    switch (dir) {
    case DIR_N: return "N";
    case DIR_E: return "E";
    case DIR_S: return "S";
    case DIR_W: return "W";
    }
    return "?";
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
            game->tanks[i].dir = START_DIR[i];
            game->tanks[i].hp = TANK_HP;
            game->tanks[i].alive = 1;
        } else {
            game->tanks[i].x = -1;
            game->tanks[i].y = -1;
            game->tanks[i].dir = DIR_N;
            game->tanks[i].hp = 0;
            game->tanks[i].alive = 0;
        }
    }
    return 0;
}

const char *game_validate(const GameState *game, uint32_t turn, int player,
                          Action action)
{
    const Tank *tank;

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
    if (action != ACT_ROT_L && action != ACT_ROT_R &&
        action != ACT_MOVE && action != ACT_FIRE) {
        return "bad_action";
    }

    tank = &game->tanks[player];

    if (action == ACT_MOVE) {
        int nx = tank->x + DX[tank->dir];
        int ny = tank->y + DY[tank->dir];
        if (is_wall(game, nx, ny) || tank_at(game, nx, ny, player) >= 0) {
            return "blocked";
        }
    }

    return NULL;
}

int game_apply(GameState *game, int player, Action action)
{
    Tank *tank;
    int i;

    if (game_validate(game, game->turn, player, action) != NULL) {
        return -1;
    }

    tank = &game->tanks[player];

    switch (action) {
    case ACT_ROT_L:
        tank->dir = (Direction)((tank->dir + 3) % 4);
        break;
    case ACT_ROT_R:
        tank->dir = (Direction)((tank->dir + 1) % 4);
        break;
    case ACT_MOVE:
        tank->x += DX[tank->dir];
        tank->y += DY[tank->dir];
        break;
    case ACT_FIRE: {
        int cx = tank->x + DX[tank->dir];
        int cy = tank->y + DY[tank->dir];

        while (!is_wall(game, cx, cy)) {
            int hit = tank_at(game, cx, cy, player);
            if (hit >= 0) {
                game->tanks[hit].hp--;
                if (game->tanks[hit].hp <= 0) {
                    game->tanks[hit].hp = 0;
                    game->tanks[hit].alive = 0;
                }
                break;
            }
            cx += DX[tank->dir];
            cy += DY[tank->dir];
        }
        break;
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

    hash_u32(&h, 0x54414e4bU); /* "TANK" */
    hash_u32(&h, (uint32_t)game->nplayers);
    hash_u32(&h, game->game_id);
    hash_u32(&h, game->turn);
    hash_u32(&h, (uint32_t)game->current);
    hash_u32(&h, (uint32_t)game->finished);
    hash_u32(&h, (uint32_t)(game->winner + 1));

    for (i = 0; i < MAX_PLAYERS; i++) {
        hash_u32(&h, (uint32_t)(game->tanks[i].x + 1));
        hash_u32(&h, (uint32_t)(game->tanks[i].y + 1));
        hash_u32(&h, (uint32_t)game->tanks[i].dir);
        hash_u32(&h, (uint32_t)game->tanks[i].hp);
        hash_u32(&h, (uint32_t)game->tanks[i].alive);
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
    printf("Game %" PRIu32 " | %s | You: P%d | Turn: %" PRIu32 " | ",
           game->game_id, proto_name, local_id, game->turn);
    if (game->finished) {
        if (game->winner >= 0) {
            printf("WINNER: P%d\n", game->winner);
        } else {
            printf("DRAW (no tank left)\n");
        }
    } else {
        printf("To play: P%d\n", game->current);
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
        printf(" P%d: %-6s HP %d  pos (%d,%d)  dir %s",
               i, t->alive ? "ALIVE" : "DEAD", t->hp, t->x, t->y,
               game_dir_name(t->dir));
        if (i == local_id) {
            printf("  <- you");
        }
        if (!game->finished && i == game->current) {
            printf("  <- turn");
        }
        printf("\n");
    }
    printf("=======================================================\n");
    fflush(stdout);
}
