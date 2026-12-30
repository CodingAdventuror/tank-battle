#include <stdio.h>
#include <string.h>

#include "game.h"
#include "protocol.h"

static int checks = 0;
static int failures = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        checks++;                                                           \
        if (!(cond)) {                                                      \
            failures++;                                                     \
            fprintf(stderr, "ECHEC %s:%d : %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

static void test_initial_state(void)
{
    GameState a;
    GameState b;
    GameState c;

    game_init(&a, 2, 7);
    game_init(&b, 2, 7);
    game_init(&c, 3, 7);

    CHECK(a.nplayers == 2);
    CHECK(a.game_id == 7);
    CHECK(a.turn == 0);
    CHECK(a.current == 0);
    CHECK(a.finished == 0);
    CHECK(a.winner == -1);
    CHECK(game_alive_count(&a) == 2);
    CHECK(a.tanks[0].x == 1 && a.tanks[0].y == 1);
    CHECK(a.tanks[0].hp == TANK_HP && a.tanks[0].alive == 1);
    CHECK(a.tanks[1].x == 9 && a.tanks[1].y == 9);
    CHECK(a.flags[0].x == 1 && a.flags[0].y == 1 && a.flags[0].alive);
    CHECK(a.flags[1].x == 9 && a.flags[1].y == 9 && a.flags[1].alive);
    CHECK(game_hash(&a) == game_hash(&b));
    CHECK(game_hash(&a) != game_hash(&c));
}

static void test_validation(void)
{
    GameState g;

    game_init(&g, 2, 1);

    CHECK(game_validate(&g, 0, 0, ACT_FIRE_N) == NULL);
    CHECK(strcmp(game_validate(&g, 1, 0, ACT_FIRE_N), "wrong_sequence") == 0);
    CHECK(strcmp(game_validate(&g, 0, 1, ACT_FIRE_N), "not_your_turn") == 0);
    CHECK(strcmp(game_validate(&g, 0, 9, ACT_FIRE_N), "bad_player") == 0);
    CHECK(strcmp(game_validate(&g, 0, 0, (Action)99), "bad_action") == 0);

    CHECK(strcmp(game_validate(&g, 0, 0, ACT_MOVE_N), "blocked") == 0);
    CHECK(game_validate(&g, 0, 0, ACT_MOVE_E) == NULL);

    /* Une collision avec un autre char consomme le tour sans deplacement. */
    game_init(&g, 2, 1);
    g.tanks[0].x = 8;
    g.tanks[0].y = 9;
    CHECK(game_validate(&g, 0, 0, ACT_MOVE_E) == NULL);
    CHECK(game_apply(&g, 0, ACT_MOVE_E) == 0);
    CHECK(g.tanks[0].x == 8 && g.tanks[0].y == 9);
    CHECK(g.turn == 1 && g.current == 1);

    /* Une action apres la fin de la partie doit etre refusee. */
    g.finished = 1;
    CHECK(strcmp(game_validate(&g, 0, 0, ACT_FIRE_N), "game_over") == 0);
}

static void test_apply_and_hashes(void)
{
    GameState g;
    GameState before;
    uint64_t original_hash;

    game_init(&g, 2, 3);
    before = g;
    original_hash = game_hash(&g);

    CHECK(game_apply(&g, 0, ACT_MOVE_E) == 0);
    CHECK(g.tanks[0].x == 2 && g.tanks[0].y == 1);
    CHECK(g.turn == 1 && g.current == 1);
    CHECK(game_hash(&before) == original_hash);
    CHECK(game_hash(&g) != original_hash);

    {
        uint64_t h = game_hash(&g);
        CHECK(game_apply(&g, 0, ACT_FIRE_N) == -1); /* ce n'est pas le tour de P0 */
        CHECK(game_hash(&g) == h);
    }

    CHECK(game_apply(&g, 1, ACT_MOVE_W) == 0);
    CHECK(g.tanks[1].x == 8 && g.tanks[1].y == 9);
    CHECK(g.turn == 2 && g.current == 0);

    /* Une action illegale ne modifie pas l'etat local. */
    game_init(&g, 2, 3);
    before = g;
    CHECK(game_apply(&g, 0, ACT_MOVE_N) == -1);
    CHECK(memcmp(&g, &before, sizeof(g)) == 0);
}

static void test_fire_miss_and_wall(void)
{
    GameState g;

    game_init(&g, 2, 1);

    /* P0 tire vers l'est sur y=1 : aucun char n'est sur cette ligne. */
    CHECK(game_apply(&g, 0, ACT_FIRE_E) == 0);
    CHECK(g.tanks[1].hp == TANK_HP);
    CHECK(g.turn == 1 && g.current == 1);

    game_init(&g, 2, 1);
    CHECK(game_apply(&g, 0, ACT_FIRE_N) == 0);
    CHECK(g.tanks[0].hp == TANK_HP);
    CHECK(g.tanks[1].hp == TANK_HP);
}

static void test_combat_to_victory(void)
{
    GameState g;
    int y;

    game_init(&g, 2, 42);
    for (y = 1; y < BOARD_H - 1; y++) {
        g.board[y][4] = '.';
    }
    g.tanks[0].x = 4;
    g.tanks[1].x = 4;
    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.tanks[1].hp == 1);
    CHECK(g.tanks[1].alive == 1);
    CHECK(g.finished == 0 && g.current == 1);
    CHECK(game_apply(&g, 1, ACT_MOVE_N) == 0);
    CHECK(g.tanks[1].y == 8);
    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.turn == 3);
    CHECK(g.finished == 1);
    CHECK(g.winner == 0);
    CHECK(g.current == 0);
    CHECK(g.tanks[0].alive == 1 && g.tanks[0].hp == TANK_HP);
    CHECK(g.tanks[1].alive == 0 && g.tanks[1].hp == 0);
    CHECK(game_alive_count(&g) == 1);
    CHECK(game_apply(&g, 0, ACT_FIRE_N) == -1);

    /* Rejouer les memes actions directionnelles produit le meme hash. */
    {
        GameState replay;
        game_init(&replay, 2, 42);
        for (y = 1; y < BOARD_H - 1; y++) replay.board[y][4] = '.';
        replay.tanks[0].x = 4;
        replay.tanks[1].x = 4;
        CHECK(game_apply(&replay, 0, ACT_FIRE_S) == 0);
        CHECK(game_apply(&replay, 1, ACT_MOVE_N) == 0);
        CHECK(game_apply(&replay, 0, ACT_FIRE_S) == 0);
        CHECK(game_hash(&g) == game_hash(&replay));
    }
}

static void test_flag_destruction_eliminates_owner(void)
{
    GameState g;
    int y;

    game_init(&g, 2, 12);
    for (y = 1; y < BOARD_H - 1; y++) {
        g.board[y][4] = '.';
    }
    g.tanks[0].x = 4;
    g.tanks[0].y = 1;
    g.flags[1].x = 4;
    g.flags[1].y = 9;
    g.tanks[1].x = 4;
    g.tanks[1].y = 9;

    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.flags[1].alive == 0);
    CHECK(g.tanks[1].alive == 0 && g.tanks[1].hp == 0);
    CHECK(g.finished == 1 && g.winner == 0);

    game_init(&g, 3, 13);
    for (y = 1; y < BOARD_H - 1; y++) {
        g.board[y][4] = '.';
    }
    g.tanks[0].x = 4;
    g.tanks[0].y = 1;
    g.flags[1].x = 4;
    g.flags[1].y = 9;
    g.tanks[1].x = 4;
    g.tanks[1].y = 9;

    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.flags[1].alive == 0);
    CHECK(g.tanks[1].alive == 0 && g.tanks[1].hp == 0);
    CHECK(g.current == 2 && g.finished == 0);
    CHECK(g.tanks[2].alive);
}

static void test_moving_onto_flag_does_not_capture(void)
{
    GameState g;

    game_init(&g, 2, 14);
    g.flags[1].x = 2;
    g.flags[1].y = 1;

    CHECK(game_apply(&g, 0, ACT_MOVE_E) == 0);
    CHECK(g.tanks[0].x == 2 && g.tanks[0].y == 1);
    CHECK(g.flags[1].alive == 1);
    CHECK(g.tanks[1].alive == 1);
    CHECK(g.current == 1 && g.turn == 1);
}

static void test_three_players_skip_dead(void)
{
    GameState g;

    game_init(&g, 3, 9);
    /* Preparer une elimination en un tir de P0 sur P1, hors de la ligne de P2. */
    g.tanks[0].x = 4;
    g.tanks[0].y = 1;
    g.tanks[1].x = 4;
    g.tanks[1].y = 9;
    g.tanks[1].hp = 1;
    /* P2 commence a cote de la ligne de tir et s'y deplace a son tour. */
    g.tanks[2].x = 5;
    g.tanks[2].y = 2;
    g.tanks[2].hp = 1;

    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.tanks[1].alive == 0);
    CHECK(g.turn == 1);
    CHECK(g.current == 2); /* P1 est ignore */
    CHECK(g.finished == 0);

    CHECK(game_apply(&g, 2, ACT_MOVE_W) == 0);
    CHECK(g.tanks[2].x == 4 && g.tanks[2].y == 2);
    CHECK(g.turn == 2);
    CHECK(g.current == 0);
    CHECK(g.finished == 0);

    CHECK(game_apply(&g, 0, ACT_FIRE_S) == 0);
    CHECK(g.tanks[2].alive == 0);
    CHECK(g.finished == 1);
    CHECK(g.winner == 0);
}

static void test_four_player_order(void)
{
    GameState g;
    int i;

    game_init(&g, 4, 11);
    CHECK(game_alive_count(&g) == 4);
    CHECK(g.tanks[2].x == 9 && g.tanks[2].y == 1);
    CHECK(g.tanks[3].x == 1 && g.tanks[3].y == 9);

    {
        static const Action moves[] = {
            ACT_MOVE_E, ACT_MOVE_W, ACT_MOVE_W, ACT_MOVE_E,
            ACT_MOVE_E, ACT_MOVE_W, ACT_MOVE_W, ACT_MOVE_E
        };
        for (i = 0; i < 8; i++) {
        int expected_player = i % 4;
        CHECK(g.current == expected_player);
            CHECK(game_apply(&g, expected_player, moves[i]) == 0);
        }
    }
    CHECK(g.turn == 8);
    CHECK(g.current == 0);
    CHECK(g.finished == 0);
}

static void test_map_selection(void)
{
    GameState maps[4];
    GameState random_copy;
    int map;
    int i;

    for (map = MAP_CLASSIC; map <= MAP_RANDOM; map++) {
        CHECK(game_init_map(&maps[map - 1], 4, 314, map) == 0);
        CHECK(maps[map - 1].map_id == map);
        for (i = 0; i < MAX_PLAYERS; i++) {
            CHECK(maps[map - 1].board[maps[map - 1].tanks[i].y]
                                      [maps[map - 1].tanks[i].x] == '.');
        }
        CHECK(strcmp(game_map_name(map), "Inconnue") != 0);
    }
    CHECK(memcmp(maps[0].board, maps[1].board, sizeof(maps[0].board)) != 0);
    CHECK(memcmp(maps[0].board, maps[2].board, sizeof(maps[0].board)) != 0);
    CHECK(memcmp(maps[1].board, maps[2].board, sizeof(maps[0].board)) != 0);
    CHECK(game_init_map(&random_copy, 4, 314, MAP_RANDOM) == 0);
    CHECK(memcmp(maps[3].board, random_copy.board,
                 sizeof(random_copy.board)) == 0);
    CHECK(game_init_map(&random_copy, 2, 314, 99) == -1);
    for (i = 1; i < BOARD_H - 1; i++) {
        int x;
        for (x = 1; x < BOARD_W - 1; x++) {
            CHECK(maps[3].board[i][x] ==
                  maps[3].board[BOARD_H - 1 - i][BOARD_W - 1 - x]);
        }
    }
}

static void test_action_names(void)
{
    static const Action actions[] = {
        ACT_MOVE_N, ACT_MOVE_E, ACT_MOVE_S, ACT_MOVE_W,
        ACT_FIRE_N, ACT_FIRE_E, ACT_FIRE_S, ACT_FIRE_W
    };
    size_t i;

    for (i = 0; i < sizeof(actions) / sizeof(actions[0]); i++) {
        Action parsed = ACT_FIRE_E;
        CHECK(game_action_from_name(game_action_name(actions[i]), &parsed) == 0);
        CHECK(parsed == actions[i]);
    }
    {
        Action parsed;
        CHECK(game_action_from_name("TELEPORT", &parsed) == -1);
        CHECK(game_action_from_name(NULL, &parsed) == -1);
    }
}

static void test_protocol_roundtrip(void)
{
    char buf[PROTO_LINE_MAX];
    GameState game;
    Message m;

    CHECK(proto_format_hello(buf, sizeof(buf), 2, 4, 99,
                             MAP_CROSSROADS) > 0);
    CHECK(strcmp(buf, "HELLO TANKDUEL/4 2 4 99 2\n") == 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_HELLO && m.peer_id == 2 && m.nplayers == 4 &&
          m.game_id == 99 && m.map_id == MAP_CROSSROADS);

    CHECK(proto_format_action(buf, sizeof(buf), 99, 42, 2, ACT_FIRE_E,
                              UINT64_C(0x0123456789abcdef)) > 0);
    CHECK(strcmp(buf, "ACTION 99 42 2 FIRE_RIGHT 0123456789abcdef\n") == 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_ACTION && m.game_id == 99 && m.turn == 42 &&
          m.player == 2 && m.action == ACT_FIRE_E &&
          m.hash == UINT64_C(0x0123456789abcdef));

    CHECK(proto_format_ack(buf, sizeof(buf), 99, 42,
                           UINT64_C(0xfedcba9876543210)) > 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_ACK && m.game_id == 99 && m.turn == 42 &&
          m.hash == UINT64_C(0xfedcba9876543210));

    CHECK(proto_format_reject(buf, sizeof(buf), 99, 42, 2, "blocked") > 0);
    CHECK(strcmp(buf, "REJECT 99 42 2 blocked\n") == 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_REJECT && m.game_id == 99 && m.turn == 42 &&
          m.player == 2 && strcmp(m.reason, "blocked") == 0);

    CHECK(proto_format_bye(buf, sizeof(buf), 99) > 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_BYE && m.game_id == 99);

    CHECK(game_init_map(&game, 3, 99, MAP_RANDOM) == 0);
    CHECK(game_apply(&game, 0, ACT_MOVE_E) == 0);
    CHECK(proto_format_state(buf, sizeof(buf), &game) > 0);
    CHECK(proto_parse(buf, &m) == 0);
    CHECK(m.type == MSG_STATE && m.game_id == game.game_id &&
          m.map_id == game.map_id && m.nplayers == game.nplayers &&
          m.turn == game.turn && m.current == game.current &&
          m.hash == game_hash(&game));
    CHECK(memcmp(m.tanks, game.tanks, sizeof(game.tanks)) == 0);
    CHECK(memcmp(m.flags, game.flags, sizeof(game.flags)) == 0);
}

static void test_protocol_rejects_bad_input(void)
{
    Message m;
    char buf[32];
    char tiny[16];

    CHECK(proto_parse("", &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/1 0 2 1\n", &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/2 0 2 1 1\n", &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/3 0 2 1 1\n", &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/1 2 2 1\n", &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/1 0 1 1\n", &m) == -1);
    CHECK(proto_parse("ACTION 1 0 0 TELEPORT 0000000000000000\n", &m) == -1);
    CHECK(proto_parse("ACTION 1 0 0 MOVE_UP xyz\n", &m) == -1);
    CHECK(proto_parse("ACTION 1 0 0 MOVE_UP 0000000000000000 junk\n", &m) == -1);
    CHECK(proto_parse("ACK 0 1 0000000000000000\n", &m) == -1);
    CHECK(proto_parse("ACK 1 1 0000000000000000 junk\n", &m) == -1);
    CHECK(proto_parse("REJECT 1 0 0\n", &m) == -1);
    CHECK(proto_parse("BYE 0\n", &m) == -1);
    CHECK(proto_parse("NOPE 1 2 3\n", &m) == -1);
    CHECK(proto_parse(NULL, &m) == -1);
    CHECK(proto_parse("HELLO TANKDUEL/4 0 2 1 1\n", NULL) == -1);

    CHECK(proto_format_hello(tiny, sizeof(tiny), 0, 2, 1,
                              MAP_CLASSIC) == -1);
    CHECK(proto_parse("STATE 99 4 2 1 0 0 -1 0000000000000000\n",
                      &m) == -1);
    CHECK(proto_format_action(buf, sizeof(buf), 1, 0, 0, 99, 0) == -1);
    CHECK(proto_format_action(buf, sizeof(buf), 1, 0, 0, 99, 0) == -1);
}

int main(void)
{
    test_initial_state();
    test_validation();
    test_apply_and_hashes();
    test_fire_miss_and_wall();
    test_combat_to_victory();
    test_flag_destruction_eliminates_owner();
    test_moving_onto_flag_does_not_capture();
    test_three_players_skip_dead();
    test_four_player_order();
    test_map_selection();
    test_action_names();
    test_protocol_roundtrip();
    test_protocol_rejects_bad_input();

    if (failures == 0) {
        printf("Les %d verifications unitaires ont reussi.\n", checks);
        return 0;
    }
    fprintf(stderr, "ECHEC : %d verifications sur %d ont echoue.\n",
            failures, checks);
    return 1;
}
