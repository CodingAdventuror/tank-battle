#include "protocol.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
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
                       uint32_t game_id)
{
    int n = snprintf(buf, cap, "HELLO %s %d %d %" PRIu32 "\n",
                     PROTO_MAGIC, peer_id, nplayers, game_id);
    return format_result(n, cap);
}

int proto_format_action(char *buf, size_t cap, uint32_t game_id, uint32_t turn,
                        int player, int action, uint64_t prev_hash)
{
    int n;

    if (action < ACT_ROT_L || action > ACT_FIRE) {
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
        unsigned int game_id = 0;

        matched = sscanf(clean, "HELLO %31s %d %d %u %n", magic, &id,
                         &nplayers, &game_id, &used);
        if (matched != 4 || strcmp(magic, PROTO_MAGIC) != 0 ||
            nplayers < MIN_PLAYERS || nplayers > MAX_PLAYERS ||
            id < 0 || id >= nplayers || game_id == 0 ||
            !only_trailing_space(clean + used)) {
            return -1;
        }
        out->type = MSG_HELLO;
        out->peer_id = id;
        out->nplayers = nplayers;
        out->game_id = (uint32_t)game_id;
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
