#define _POSIX_C_SOURCE 200809L

#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"

static int format_result(int written, size_t cap)
{
    if (written < 0 || (size_t)written >= cap) {
        return -1;
    }
    return written;
}

static int only_trailing_space(const char *text)
{
    while (*text != '\0') {
        if (!isspace((unsigned char)*text)) {
            return 0;
        }
        text++;
    }
    return 1;
}

int proto_format_hello(char *buf, size_t cap, int peer_id, int nplayers,
                       uint32_t game_id, int map_id)
{
    int n = snprintf(buf, cap, "HELLO %s %d %d %" PRIu32 " %d\n",
                     PROTO_MAGIC, peer_id, nplayers, game_id, map_id);
    return format_result(n, cap);
}

int proto_format_action(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                        int player, int action, uint64_t prev_hash)
{
    int n;

    if (action < ACT_MOVE_N || action > ACT_FIRE_W) {
        return -1;
    }
    n = snprintf(buf, cap, "ACTION %" PRIu32 " %" PRIu32 " %d %s %016" PRIx64 "\n",
                 game_id, turn, player, game_action_name((Action)action),
                 prev_hash);
    return format_result(n, cap);
}

int proto_format_ack(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                     uint64_t post_hash)
{
    int n = snprintf(buf, cap, "ACK %" PRIu32 " %" PRIu32 " %016" PRIx64 "\n",
                     game_id, turn, post_hash);
    return format_result(n, cap);
}

int proto_format_reject(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                        int player, const char *reason)
{
    int n;
    const char *safe = (reason != NULL && reason[0] != '\0') ? reason : "invalid";

    n = snprintf(buf, cap, "REJECT %" PRIu32 " %" PRIu32 " %d %s\n",
                 game_id, turn, player, safe);
    return format_result(n, cap);
}

int proto_format_bye(char *buf, size_t cap, uint32_t game_id)
{
    int n = snprintf(buf, cap, "BYE %" PRIu32 "\n", game_id);
    return format_result(n, cap);
}

int proto_format_state(char *buf, size_t cap, const GameState *game)
{
    size_t used;
    int i;
    int n;

    if (buf == NULL || game == NULL || cap == 0) {
        return -1;
    }
    n = snprintf(buf, cap,
                 "STATE %" PRIu32 " %d %d %" PRIu32 " %d %d %d %016" PRIx64,
                 game->game_id, game->map_id, game->nplayers, game->turn,
                 game->current, game->finished, game->winner,
                 game_hash(game));
    if (n < 0 || (size_t)n >= cap) {
        return -1;
    }
    used = (size_t)n;
    for (i = 0; i < MAX_PLAYERS; i++) {
        const Tank *tank = &game->tanks[i];
        const Flag *flag = &game->flags[i];
        n = snprintf(buf + used, cap - used, " %d %d %d %d %d %d %d",
                     tank->x, tank->y, tank->hp, tank->alive,
                     flag->x, flag->y, flag->alive);
        if (n < 0 || (size_t)n >= cap - used) {
            return -1;
        }
        used += (size_t)n;
    }
    if (used + 1 >= cap) {
        return -1;
    }
    buf[used++] = '\n';
    buf[used] = '\0';
    return (int)used;
}

static int parse_int_token(const char *token, int min_value, int max_value,
                           int *out)
{
    char *end = NULL;
    long value;

    if (token == NULL || *token == '\0') {
        return -1;
    }
    errno = 0;
    value = strtol(token, &end, 10);
    if (errno != 0 || end == token || *end != '\0' ||
        value < min_value || value > max_value) {
        return -1;
    }
    *out = (int)value;
    return 0;
}

static int parse_u32_token(const char *token, uint32_t *out)
{
    char *end = NULL;
    unsigned long value;

    if (token == NULL || *token == '\0' || *token == '-') {
        return -1;
    }
    errno = 0;
    value = strtoul(token, &end, 10);
    if (errno != 0 || end == token || *end != '\0' || value > UINT32_MAX) {
        return -1;
    }
    *out = (uint32_t)value;
    return 0;
}

static int parse_hash_token(const char *token, uint64_t *out)
{
    size_t i;
    char *end = NULL;
    unsigned long long value;

    if (token == NULL || strlen(token) != 16) {
        return -1;
    }
    for (i = 0; i < 16; i++) {
        if (!((token[i] >= '0' && token[i] <= '9') ||
              (token[i] >= 'a' && token[i] <= 'f'))) {
            return -1;
        }
    }
    errno = 0;
    value = strtoull(token, &end, 16);
    if (errno != 0 || end == token || *end != '\0') {
        return -1;
    }
    *out = (uint64_t)value;
    return 0;
}

int proto_parse(const char *line, Message *out)
{
    char clean[PROTO_LINE_MAX + 1];
    size_t len;
    int used = 0;
    int matched;

    if (line == NULL || out == NULL) {
        return -1;
    }

    len = strlen(line);
    if (len == 0 || len > PROTO_LINE_MAX) {
        return -1;
    }
    memcpy(clean, line, len + 1);
    while (len > 0 && (clean[len - 1] == '\n' || clean[len - 1] == '\r')) {
        clean[--len] = '\0';
    }
    if (len == 0) {
        return -1;
    }

    memset(out, 0, sizeof(*out));

    if (strncmp(clean, "HELLO ", 6) == 0) {
        char magic[32];
        int id = -1;
        int nplayers = -1;
        int map_id = 0;
        unsigned int game_id = 0;

        matched = sscanf(clean, "HELLO %31s %d %d %u %d %n", magic, &id,
                         &nplayers, &game_id, &map_id, &used);
        if (matched != 5 || strcmp(magic, PROTO_MAGIC) != 0 ||
            nplayers < MIN_PLAYERS || nplayers > MAX_PLAYERS ||
            id < 0 || id >= nplayers || game_id == 0 ||
            map_id < MAP_CLASSIC || map_id > MAP_RANDOM ||
            !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_HELLO;
        out->peer_id = id;
        out->nplayers = nplayers;
        out->game_id = (uint32_t)game_id;
        out->map_id = map_id;
        return 0;
    }

    if (strncmp(clean, "STATE ", 6) == 0) {
        char *tokens[9 + MAX_PLAYERS * 7];
        char *save = NULL;
        char *token;
        size_t count = 0;
        size_t i;
        uint32_t turn;

        token = strtok_r(clean, " \t", &save);
        while (token != NULL) {
            if (count >= sizeof(tokens) / sizeof(tokens[0])) {
                return -1;
            }
            tokens[count++] = token;
            token = strtok_r(NULL, " \t", &save);
        }
        if (count != sizeof(tokens) / sizeof(tokens[0]) ||
            parse_u32_token(tokens[1], &out->game_id) != 0 ||
            out->game_id == 0 ||
            parse_int_token(tokens[2], MAP_CLASSIC, MAP_RANDOM,
                            &out->map_id) != 0 ||
            parse_int_token(tokens[3], MIN_PLAYERS, MAX_PLAYERS,
                            &out->nplayers) != 0 ||
            parse_u32_token(tokens[4], &turn) != 0 ||
            parse_int_token(tokens[5], 0, MAX_PLAYERS - 1,
                            &out->current) != 0 ||
            parse_int_token(tokens[6], 0, 1, &out->finished) != 0 ||
            parse_int_token(tokens[7], -1, MAX_PLAYERS - 1,
                            &out->winner) != 0 ||
            parse_hash_token(tokens[8], &out->hash) != 0) {
            return -1;
        }
        out->turn = turn;
        for (i = 0; i < MAX_PLAYERS; i++) {
            Tank *tank = &out->tanks[i];
            Flag *flag = &out->flags[i];
            size_t base = 9 + i * 7;
            if (parse_int_token(tokens[base], -1, BOARD_W - 1,
                                &tank->x) != 0 ||
                parse_int_token(tokens[base + 1], -1, BOARD_H - 1,
                                &tank->y) != 0 ||
                parse_int_token(tokens[base + 2], 0, TANK_HP,
                                &tank->hp) != 0 ||
                parse_int_token(tokens[base + 3], 0, 1,
                                &tank->alive) != 0 ||
                parse_int_token(tokens[base + 4], -1, BOARD_W - 1,
                                &flag->x) != 0 ||
                parse_int_token(tokens[base + 5], -1, BOARD_H - 1,
                                &flag->y) != 0 ||
                parse_int_token(tokens[base + 6], 0, 1,
                                &flag->alive) != 0) {
                return -1;
            }
        }
        if (out->current >= out->nplayers ||
            (!out->finished && out->winner != -1) ||
            (out->finished && out->winner >= out->nplayers)) {
            return -1;
        }
        out->type = MSG_STATE;
        return 0;
    }

    if (strncmp(clean, "ACTION ", 7) == 0) {
        unsigned int game_id = 0;
        unsigned int turn = 0;
        int player = -1;
        char action_name[32];
        unsigned long long hash = 0;
        Action action;

        matched = sscanf(clean, "ACTION %u %u %d %31s %llx %n", &game_id,
                         &turn, &player, action_name, &hash, &used);
        if (matched != 5 || game_id == 0 || player < 0 ||
            player >= MAX_PLAYERS ||
            game_action_from_name(action_name, &action) != 0 ||
            !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_ACTION;
        out->game_id = (uint32_t)game_id;
        out->turn = (uint32_t)turn;
        out->player = player;
        out->action = (int)action;
        out->hash = (uint64_t)hash;
        return 0;
    }

    if (strncmp(clean, "ACK ", 4) == 0) {
        unsigned int game_id = 0;
        unsigned int turn = 0;
        unsigned long long hash = 0;

        matched = sscanf(clean, "ACK %u %u %llx %n", &game_id, &turn, &hash,
                         &used);
        if (matched != 3 || game_id == 0 || !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_ACK;
        out->game_id = (uint32_t)game_id;
        out->turn = (uint32_t)turn;
        out->hash = (uint64_t)hash;
        return 0;
    }

    if (strncmp(clean, "REJECT ", 7) == 0) {
        unsigned int game_id = 0;
        unsigned int turn = 0;
        int player = -1;
        char reason[64];

        matched = sscanf(clean, "REJECT %u %u %d %63s %n", &game_id, &turn,
                         &player, reason, &used);
        if (matched != 4 || game_id == 0 || player < 0 ||
            !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_REJECT;
        out->game_id = (uint32_t)game_id;
        out->turn = (uint32_t)turn;
        out->player = player;
        snprintf(out->reason, sizeof(out->reason), "%s", reason);
        return 0;
    }

    if (strncmp(clean, "BYE ", 4) == 0) {
        unsigned int game_id = 0;

        matched = sscanf(clean, "BYE %u %n", &game_id, &used);
        if (matched != 1 || game_id == 0 || !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_BYE;
        out->game_id = (uint32_t)game_id;
        return 0;
    }

    return -1;
}
