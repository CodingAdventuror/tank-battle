#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "game.h"
#include "net.h"
#include "protocol.h"
#include "spectator.h"
#include "ui.h"

#define printf ui_log

#define ACK_TIMEOUT_MS 30000
#define UDP_RETRY_MS 300

typedef struct {
    int valid;
    uint32_t turn;
    int sender;
    int action;
    uint64_t prev_hash;
    uint64_t post_hash;
} LastApplied;

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void usage(FILE *out, const char *prog)
{
    fprintf(out,
            "Tank Duel P2P - turn-based tank battle over TCP or UDP\n"
            "\n"
            "Usage:\n"
            "  %s --proto tcp|udp --id ID --players N --port PORT \\\n"
            "     --peer ID=HOST:PORT [--peer ...] [--game ID] [--map MAP] \\\n"
            "     [--spectator-port PORT] [--plain-ui]\n"
            "  %s --spectate HOST:PORT [--plain-ui]\n"
            "\n"
            "Options:\n"
            "  --proto tcp|udp     Transport protocol (required)\n"
            "  --id ID             This peer's player id: 0..N-1 (required)\n"
            "  --players N         Number of players: 2..4 (default: 2)\n"
            "  --port PORT         Local port to listen on (required)\n"
            "  --peer ID=HOST:PORT Address and listen port of another peer;\n"
            "                      repeat once for every other player\n"
            "  --game ID           Shared game identifier (default: 1)\n"
            "  --map MAP           classic, crossroads, fortress, or random\n"
            "  --spectator-port N  Optional read-only TCP observer feed\n"
            "  --spectate HOST:PORT  Watch a game without joining its turns\n"
            "  --plain-ui          Use the basic ASCII interface\n"
            "  --help              Show this help\n"
            "\n"
            "Example (2 players, TCP, on one machine):\n"
            "  %s --proto tcp --id 0 --players 2 --port 5000 \\\n"
            "     --peer 1=127.0.0.1:5001\n"
            "  %s --proto tcp --id 1 --players 2 --port 5001 \\\n"
            "     --peer 0=127.0.0.1:5000\n",
            prog, prog, prog, prog);
}

static int parse_long(const char *text, long *out)
{
    char *end = NULL;
    long value;

    if (text == NULL || *text == '\0') {
        return -1;
    }
    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') {
        return -1;
    }
    *out = value;
    return 0;
}

/*
 * Returns 0 when parsing succeeded, 1 when help was printed, -1 on error.
 */
static int parse_args(int argc, char **argv, NetConfig *cfg)
{
    int i;
    int saw_proto = 0;
    int saw_id = 0;
    int saw_port = 0;
    int saw_spectate = 0;

    memset(cfg, 0, sizeof(*cfg));
    cfg->proto = NET_TCP;
    cfg->id = -1;
    cfg->nplayers = 2;
    cfg->game_id = 1;
    cfg->map_id = MAP_CLASSIC;
    cfg->port = 0;
    cfg->has_ansi = isatty(STDOUT_FILENO) ? 1 : 0;
    cfg->use_ui = 1;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            usage(stdout, argv[0]);
            return 1;
        }
        if (strcmp(arg, "--no-ansi") == 0) {
            cfg->has_ansi = 0;
            continue;
        }
        if (strcmp(arg, "--plain-ui") == 0) {
            cfg->use_ui = 0;
            continue;
        }
        if (i + 1 >= argc) {
            fprintf(stderr, "error: missing value for %s\n", arg);
            return -1;
        }

        if (strcmp(arg, "--proto") == 0) {
            const char *value = argv[++i];
            if (strcmp(value, "tcp") == 0) {
                cfg->proto = NET_TCP;
            } else if (strcmp(value, "udp") == 0) {
                cfg->proto = NET_UDP;
            } else {
                fprintf(stderr, "error: --proto must be tcp or udp\n");
                return -1;
            }
            saw_proto = 1;
        } else if (strcmp(arg, "--id") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 0 || v >= MAX_PLAYERS) {
                fprintf(stderr, "error: invalid --id\n");
                return -1;
            }
            cfg->id = (int)v;
            saw_id = 1;
        } else if (strcmp(arg, "--players") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < MIN_PLAYERS ||
                v > MAX_PLAYERS) {
                fprintf(stderr, "error: --players must be between %d and %d\n",
                        MIN_PLAYERS, MAX_PLAYERS);
                return -1;
            }
            cfg->nplayers = (int)v;
        } else if (strcmp(arg, "--game") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 4294967295L) {
                fprintf(stderr, "error: --game must be between 1 and 4294967295\n");
                return -1;
            }
            cfg->game_id = (uint32_t)v;
        } else if (strcmp(arg, "--map") == 0) {
            const char *value = argv[++i];
            if (strcmp(value, "classic") == 0 || strcmp(value, "1") == 0) {
                cfg->map_id = MAP_CLASSIC;
            } else if (strcmp(value, "crossroads") == 0 ||
                       strcmp(value, "2") == 0) {
                cfg->map_id = MAP_CROSSROADS;
            } else if (strcmp(value, "fortress") == 0 ||
                       strcmp(value, "3") == 0) {
                cfg->map_id = MAP_FORTRESS;
            } else if (strcmp(value, "random") == 0 ||
                       strcmp(value, "4") == 0) {
                cfg->map_id = MAP_RANDOM;
            } else {
                fprintf(stderr, "error: --map must be classic, crossroads, fortress, or random\n");
                return -1;
            }
        } else if (strcmp(arg, "--port") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 65535) {
                fprintf(stderr, "error: --port must be between 1 and 65535\n");
                return -1;
            }
            cfg->port = (int)v;
            saw_port = 1;
        } else if (strcmp(arg, "--spectator-port") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 65535) {
                fprintf(stderr, "error: invalid --spectator-port\n");
                return -1;
            }
            cfg->spectator_port = (int)v;
        } else if (strcmp(arg, "--spectate") == 0) {
            char peer_text[PEER_HOST_MAX + 32];
            int id;
            int port;
            int written;
            char host[PEER_HOST_MAX];
            if (saw_spectate) {
                fprintf(stderr, "error: --spectate may only be specified once\n");
                return -1;
            }
            written = snprintf(peer_text, sizeof(peer_text), "0=%s", argv[++i]);
            if (written < 0 || written >= (int)sizeof(peer_text) ||
                net_parse_peer(peer_text, &id, host, sizeof(host), &port) != 0) {
                fprintf(stderr, "error: --spectate must look like HOST:PORT\n");
                return -1;
            }
            snprintf(cfg->watch_host, sizeof(cfg->watch_host), "%s", host);
            cfg->watch_port = port;
            cfg->watch_mode = 1;
            saw_spectate = 1;
        } else if (strcmp(arg, "--peer") == 0) {
            int id;
            int port;
            char host[PEER_HOST_MAX];
            if (cfg->peer_count >= MAX_PEERS) {
                fprintf(stderr, "error: too many --peer entries\n");
                return -1;
            }
            if (net_parse_peer(argv[++i], &id, host, sizeof(host), &port) != 0) {
                fprintf(stderr, "error: --peer must look like ID=HOST:PORT\n");
                return -1;
            }
            cfg->peers[cfg->peer_count].id = id;
            cfg->peers[cfg->peer_count].port = port;
            snprintf(cfg->peers[cfg->peer_count].host,
                     sizeof(cfg->peers[cfg->peer_count].host), "%s", host);
            cfg->peer_count++;
        } else {
            fprintf(stderr, "error: unknown option %s\n", arg);
            return -1;
        }
    }

    if (cfg->watch_mode) {
        if (saw_proto || saw_id || saw_port || cfg->peer_count != 0 ||
            cfg->spectator_port != 0) {
            fprintf(stderr, "error: --spectate cannot be combined with player options\n");
            return -1;
        }
        return 0;
    }
    if (!saw_proto || !saw_id || !saw_port) {
        fprintf(stderr, "error: --proto, --id and --port are required\n");
        return -1;
    }
    if (cfg->spectator_port == cfg->port) {
        fprintf(stderr, "error: --spectator-port must differ from --port\n");
        return -1;
    }
    return 0;
}

static void print_input_help(void)
{
    ui_log("Commands: move, left, right, fire, state, help, quit");
}

static void render_game(const GameState *game, int local_id,
                        const char *transport, int use_ansi)
{
    if (ui_is_active()) {
        ui_render_game(game, local_id, transport);
    } else {
        game_render(game, local_id, transport, use_ansi);
    }
}

typedef struct {
    SpectatorServer *server;
    const GameState *game;
} SpectatorIdleContext;

static void pump_spectators(void *context)
{
    SpectatorIdleContext *idle = context;
    spectator_server_pump(idle->server, idle->game);
}

static int parse_command(const char *text, Action *action, int *control)
{
    char cmd[32];
    size_t i;

    while (*text == ' ' || *text == '\t') {
        text++;
    }
    for (i = 0; i + 1 < sizeof(cmd) && text[i] != '\0' &&
                !isspace((unsigned char)text[i]); i++) {
        cmd[i] = (char)tolower((unsigned char)text[i]);
    }
    cmd[i] = '\0';

    *control = 0;
    if (cmd[0] == '\0') {
        return 0; /* empty line: just reprompt */
    }
    if (strcmp(cmd, "l") == 0 || strcmp(cmd, "left") == 0 ||
        strcmp(cmd, "a") == 0) {
        *action = ACT_ROT_L;
        return 1;
    }
    if (strcmp(cmd, "r") == 0 || strcmp(cmd, "right") == 0 ||
        strcmp(cmd, "d") == 0) {
        *action = ACT_ROT_R;
        return 1;
    }
    if (strcmp(cmd, "m") == 0 || strcmp(cmd, "move") == 0 ||
        strcmp(cmd, "w") == 0) {
        *action = ACT_MOVE;
        return 1;
    }
    if (strcmp(cmd, "f") == 0 || strcmp(cmd, "fire") == 0) {
        *action = ACT_FIRE;
        return 1;
    }
    if (strcmp(cmd, "h") == 0 || strcmp(cmd, "help") == 0) {
        *control = 1;
        return 0;
    }
    if (strcmp(cmd, "s") == 0 || strcmp(cmd, "state") == 0) {
        *control = 2;
        return 0;
    }
    if (strcmp(cmd, "q") == 0 || strcmp(cmd, "quit") == 0) {
        *control = 3;
        return 0;
    }
    return -1;
}

/*
 * Handles one ACTION message from from_peer.
 * Returns 1 when applied, 0 when rejected/ignored/duplicate, -1 on divergence
 * or fatal send failure.
 */
static int process_incoming_action(Net *net, GameState *game, uint64_t *hashp,
                                   int from_peer, const Message *msg,
                                   LastApplied *last,
                                   SpectatorServer *spectators)
{
    char out[PROTO_LINE_MAX];
    const char *reason;

    if (msg->game_id != net->cfg.game_id) {
        printf("[drop] P%d sent an action for another game (%" PRIu32 ")\n",
               from_peer, msg->game_id);
        fflush(stdout);
        return 0;
    }

    if (msg->player != from_peer) {
        printf("[security] P%d tried to send an action as P%d: rejected\n",
               from_peer, msg->player);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "sender_mismatch");
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return 0;
    }

    if (last->valid && msg->turn == last->turn &&
        last->sender == from_peer && msg->action == last->action &&
        msg->hash == last->prev_hash) {
        if (game->turn == last->turn + 1 && *hashp == last->post_hash) {
            /* Duplicate caused by a lost ACK (mainly UDP): confirm again. */
            proto_format_ack(out, sizeof(out), net->cfg.game_id, last->turn,
                             last->post_hash);
            net_send_line(net, from_peer, out);
            printf("[duplicate] re-sent ACK for turn %" PRIu32 " to P%d\n",
                   last->turn, from_peer);
            fflush(stdout);
            return 0;
        }
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "wrong_sequence");
        net_send_line(net, from_peer, out);
        return 0;
    }

    if (game->finished) {
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "game_over");
        net_send_line(net, from_peer, out);
        return 0;
    }

    if (msg->turn != game->turn) {
        printf("[reject] P%d turn %" PRIu32 " %s: wrong_sequence (expected %" PRIu32 ")\n",
               from_peer, msg->turn, game_action_name((Action)msg->action),
               game->turn);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "wrong_sequence");
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return 0;
    }

    if (msg->hash != *hashp) {
        printf("[DIVERGENCE] before turn %" PRIu32 ": P%d has prev hash %016" PRIx64
               ", local state is %016" PRIx64 "\n",
               msg->turn, from_peer, msg->hash, *hashp);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "hash_mismatch");
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return -1;
    }

    reason = game_validate(game, msg->turn, from_peer, (Action)msg->action);
    if (reason != NULL) {
        printf("[reject] P%d turn %" PRIu32 " %s: %s\n",
               from_peer, msg->turn, game_action_name((Action)msg->action),
               reason);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, reason);
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return 0;
    }

    if (game_apply(game, from_peer, (Action)msg->action) != 0) {
        printf("[error] local apply failed for a previously valid action\n");
        return -1;
    }

    last->valid = 1;
    last->turn = msg->turn;
    last->sender = from_peer;
    last->action = msg->action;
    last->prev_hash = msg->hash;
    last->post_hash = game_hash(game);
    *hashp = last->post_hash;

    proto_format_ack(out, sizeof(out), net->cfg.game_id, msg->turn,
                     last->post_hash);
    if (net_send_line(net, from_peer, out) != 0) {
        printf("[error] could not send ACK to P%d\n", from_peer);
        return -1;
    }

    printf("[action] P%d turn %" PRIu32 " %s -> %s | state hash %016" PRIx64 "\n",
           from_peer, msg->turn, game_action_name((Action)msg->action),
           net_peer_label(net, from_peer), *hashp);
    spectator_server_publish(spectators, game);
    fflush(stdout);
    return 1;
}

/*
 * Waits for ACK/REJECT from every peer after broadcasting the local action.
 * UDP retransmits the action until every peer has acknowledged it.
 */
static int wait_for_acks(Net *net, GameState *game, const char *action_line,
                         uint32_t turn, uint64_t post_hash)
{
    int acked[MAX_PLAYERS];
    int ack_count = 0;
    long long deadline = now_ms() + ACK_TIMEOUT_MS;
    long long next_retry = now_ms() + UDP_RETRY_MS;
    int i;

    memset(acked, 0, sizeof(acked));

    for (;;) {
        char line[NET_LINE_MAX];
        int from_peer = -1;
        long long current = now_ms();
        int timeout;

        if (ack_count == net->peer_count) {
            return 0;
        }
        if (current >= deadline) {
            printf("[error] timeout waiting for acknowledgements on turn %" PRIu32 "\n",
                   turn);
            return -1;
        }

        if (net->cfg.proto == NET_UDP && current >= next_retry) {
            for (i = 0; i < net->peer_count; i++) {
                int id = net->peers[i].id;
                if (id >= 0 && id < MAX_PLAYERS && !acked[id]) {
                    net_send_line(net, id, action_line);
                }
            }
            next_retry = current + UDP_RETRY_MS;
        }

        timeout = 250;
        if (net->cfg.proto == NET_UDP) {
            long long until_retry = next_retry - now_ms();
            if (until_retry < 1) {
                until_retry = 1;
            }
            if (until_retry < timeout) {
                timeout = (int)until_retry;
            }
        }
        if (deadline - now_ms() < timeout) {
            timeout = (int)(deadline - now_ms());
            if (timeout < 1) {
                timeout = 1;
            }
        }

        {
            int rc = net_poll_line(net, line, sizeof(line), &from_peer, timeout);
            if (rc < 0) {
                printf("[error] connection lost while waiting for ACK\n");
                return -1;
            }
            if (rc == 0) {
                continue;
            }
        }

        {
            Message msg;
            if (proto_parse(line, &msg) != 0) {
                printf("[warn] malformed message from P%d ignored\n", from_peer);
                continue;
            }
            if (msg.type == MSG_ACK) {
                if (msg.game_id != net->cfg.game_id || msg.turn != turn ||
                    from_peer < 0 || from_peer >= net->cfg.nplayers) {
                    continue;
                }
                if (acked[from_peer]) {
                    continue;
                }
                if (msg.hash != post_hash) {
                    printf("[DIVERGENCE] P%d ACK for turn %" PRIu32
                           " has post hash %016" PRIx64 ", local is %016" PRIx64 "\n",
                           from_peer, turn, msg.hash, post_hash);
                    return -1;
                }
                acked[from_peer] = 1;
                ack_count++;
                printf("[ack] P%d confirmed turn %" PRIu32 "\n", from_peer, turn);
                fflush(stdout);
            } else if (msg.type == MSG_REJECT) {
                if (msg.game_id != net->cfg.game_id || msg.player != from_peer) {
                    continue;
                }
                printf("[reject] P%d refused turn %" PRIu32 ": %s\n",
                       from_peer, msg.turn, msg.reason);
                printf("[error] stopping to avoid hiding a state divergence\n");
                return -1;
            } else if (msg.type == MSG_ACTION) {
                /*
                 * Our own action is still awaiting acknowledgements, so no
                 * remote action can be valid yet. In particular, do not let
                 * the next player advance the state early.
                 */
                char out[PROTO_LINE_MAX];
                const char *reason = game->finished ? "game_over" :
                    (msg.turn != game->turn ? "wrong_sequence" : "not_your_turn");
                printf("[reject] P%d turn %" PRIu32 " %s: %s (local ACK pending)\n",
                       from_peer, msg.turn, game_action_name((Action)msg.action),
                       reason);
                proto_format_reject(out, sizeof(out), net->cfg.game_id,
                                    msg.turn, from_peer, reason);
                net_send_line(net, from_peer, out);
                fflush(stdout);
            } else if (msg.type == MSG_BYE) {
                printf("[error] P%d left the game\n", from_peer);
                return -1;
            }
        }
    }
}

/*
 * Returns 1 when the local player chose to quit, 0 when the turn completed,
 * -1 on network / protocol error.
 */
static int play_local_turn(Net *net, GameState *game, uint64_t *hashp,
                           LastApplied *last, SpectatorServer *spectators)
{
    char input[128];
    Action action = ACT_ROT_L;
    SpectatorIdleContext idle = {spectators, game};

    for (;;) {
        char *newline;
        int control = 0;
        int parsed;
        const char *reason;

        if (ui_prompt(net->cfg.id, input, sizeof(input), pump_spectators,
                      &idle) != 0) {
            printf("\n[local] end of input while waiting for a command\n");
            return -1;
        }
        newline = strchr(input, '\n');
        if (newline == NULL) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {
                /* discard the rest of an overlong line */
            }
        } else {
            *newline = '\0';
        }

        parsed = parse_command(input, &action, &control);
        if (parsed == 0) {
            if (control == 1) {
                print_input_help();
            } else if (control == 2) {
                render_game(game, net->cfg.id,
                            net->cfg.proto == NET_TCP ? "TCP" : "UDP",
                            net->cfg.has_ansi);
            } else if (control == 3) {
                char bye[PROTO_LINE_MAX];
                proto_format_bye(bye, sizeof(bye), net->cfg.game_id);
                net_broadcast(net, bye);
                printf("[local] leaving the game\n");
                return 1;
            } else if (parsed < 0) {
                printf("Unknown command. Type 'h' for help.\n");
            }
            continue;
        }
        if (parsed < 0) {
            printf("Unknown command. Type 'h' for help.\n");
            continue;
        }

        reason = game_validate(game, game->turn, net->cfg.id, action);
        if (reason != NULL) {
            printf("Illegal action: %s\n", reason);
            continue;
        }
        break;
    }

    {
        char out[PROTO_LINE_MAX];
        uint32_t turn = game->turn;
        uint64_t prev_hash = *hashp;
        uint64_t post_hash;
        int rc;

        if (game_apply(game, net->cfg.id, action) != 0) {
            printf("[error] could not apply local action\n");
            return -1;
        }
        post_hash = game_hash(game);
        *hashp = post_hash;

        last->valid = 1;
        last->turn = turn;
        last->sender = net->cfg.id;
        last->action = (int)action;
        last->prev_hash = prev_hash;
        last->post_hash = post_hash;

        proto_format_action(out, sizeof(out), net->cfg.game_id, turn,
                            net->cfg.id, (int)action, prev_hash);
        printf("[send] P%d turn %" PRIu32 " %s | prev %016" PRIx64
               " -> post %016" PRIx64 "\n",
               net->cfg.id, turn, game_action_name(action), prev_hash,
               post_hash);
        fflush(stdout);

        if (net_broadcast(net, out) != 0) {
            printf("[error] could not send ACTION to every peer\n");
            return -1;
        }
        rc = wait_for_acks(net, game, out, turn, post_hash);
        if (rc != 0) {
            return -1;
        }
        spectator_server_publish(spectators, game);
        printf("[state] P%d turn %" PRIu32 " hash %016" PRIx64 "\n",
               net->cfg.id, turn, post_hash);
        fflush(stdout);
    }

    render_game(game, net->cfg.id,
                net->cfg.proto == NET_TCP ? "TCP" : "UDP", net->cfg.has_ansi);
    return 0;
}

static int wait_for_remote_turn(Net *net, GameState *game, uint64_t *hashp,
                                LastApplied *last,
                                SpectatorServer *spectators)
{
    for (;;) {
        char line[NET_LINE_MAX];
        int from_peer = -1;
        int rc;
        Message msg;

        rc = net_poll_line(net, line, sizeof(line), &from_peer, 1000);
        if (rc < 0) {
            printf("[error] connection lost while waiting for P%d\n",
                   game->current);
            return -1;
        }
        if (rc == 0) {
            spectator_server_pump(spectators, game);
            continue;
        }
        if (proto_parse(line, &msg) != 0) {
            printf("[warn] malformed message from P%d ignored\n", from_peer);
            fflush(stdout);
            continue;
        }

        if (msg.type == MSG_ACTION) {
            int applied = process_incoming_action(net, game, hashp, from_peer,
                                                  &msg, last, spectators);
            if (applied < 0) {
                return -1;
            }
            if (applied > 0) {
                printf("[state] P%d turn %" PRIu32 " hash %016" PRIx64 "\n",
                       net->cfg.id, (uint32_t)(game->turn - 1),
                       game_hash(game));
                fflush(stdout);
                render_game(game, net->cfg.id,
                            net->cfg.proto == NET_TCP ? "TCP" : "UDP",
                            net->cfg.has_ansi);
                return 0; /* it may be our turn now */
            }
        } else if (msg.type == MSG_BYE) {
            printf("[error] P%d left the game\n", from_peer);
            return -1;
        } else if (msg.type == MSG_HELLO) {
            printf("[warn] unexpected HELLO from P%d ignored\n", from_peer);
        }
        /* Stale ACK/REJECT messages outside an active send are ignored. */
    }
}

static int run_game(Net *net, SpectatorServer *spectators)
{
    GameState game;
    uint64_t hash;
    LastApplied last;
    int rc = 0;
    int quit = 0;

    memset(&last, 0, sizeof(last));
    if (game_init_map(&game, net->cfg.nplayers, net->cfg.game_id,
                      net->cfg.map_id) != 0) {
        fprintf(stderr, "error: could not initialize selected map\n");
        return 1;
    }
    hash = game_hash(&game);

    printf("\nTank Duel P2P | game %" PRIu32 " | %s | P%d of %d\n",
           net->cfg.game_id, net->cfg.proto == NET_TCP ? "TCP" : "UDP",
           net->cfg.id, net->cfg.nplayers);
    printf("Map: %s\n", game_map_name(game.map_id));
    printf("Initial state hash: %016" PRIx64 "\n", hash);
    render_game(&game, net->cfg.id,
                net->cfg.proto == NET_TCP ? "TCP" : "UDP", net->cfg.has_ansi);
    spectator_server_publish(spectators, &game);
    print_input_help();

    while (!game.finished) {
        if (game.current == net->cfg.id) {
            int r = play_local_turn(net, &game, &hash, &last, spectators);
            if (r < 0) {
                rc = 1;
                break;
            }
            if (r == 1) {
                quit = 1;
                break;
            }
        } else {
            if (wait_for_remote_turn(net, &game, &hash, &last,
                                     spectators) != 0) {
                rc = 1;
                break;
            }
        }
    }

    if (!quit) {
        if (rc == 0 && game.finished) {
            if (game.winner >= 0) {
                printf("\nGame over. Winner: P%d. Final state hash: %016" PRIx64 "\n",
                       game.winner, hash);
            } else {
                printf("\nGame over. Draw. Final state hash: %016" PRIx64 "\n",
                       hash);
            }
            if (game.winner == net->cfg.id) {
                printf("You win!\n");
            } else if (game.winner >= 0) {
                printf("P%d wins.\n", game.winner);
            }
        } else {
            printf("\nGame stopped with an error. Local state hash: %016" PRIx64 "\n",
                   hash);
        }
    }

    fflush(stdout);
    return rc;
}

static int run_spectator(const NetConfig *cfg)
{
    SpectatorClient client;
    char err[256];
    int saw_final_state = 0;

    ui_log("[spectator] connecting to %s:%d",
           cfg->watch_host, cfg->watch_port);
    if (spectator_client_connect(&client, cfg->watch_host, cfg->watch_port,
                                 err, sizeof(err)) != 0) {
        ui_log("[spectator] %s", err);
        return 1;
    }
    ui_log("[spectator] connected; read-only view");

    for (;;) {
        char line[PROTO_LINE_MAX];
        Message msg;
        int rc;

        if (ui_poll_quit()) {
            break;
        }
        rc = spectator_client_next(&client, line, sizeof(line), 100);
        if (rc < 0) {
            if (saw_final_state) {
                break;
            }
            ui_log("[spectator] host closed the feed before game completion");
            spectator_client_close(&client);
            return 1;
        }
        if (rc == 0) {
            continue;
        }
        if (proto_parse(line, &msg) != 0 || msg.type != MSG_STATE) {
            ui_log("[spectator] invalid state snapshot received");
            spectator_client_close(&client);
            return 1;
        }
        {
            GameState game;
            if (game_init_map(&game, msg.nplayers, msg.game_id,
                              msg.map_id) != 0) {
                ui_log("[spectator] snapshot has invalid game configuration");
                spectator_client_close(&client);
                return 1;
            }
            game.turn = msg.turn;
            game.current = msg.current;
            game.finished = msg.finished;
            game.winner = msg.winner;
            memcpy(game.tanks, msg.tanks, sizeof(game.tanks));
            if (game_hash(&game) != msg.hash) {
                ui_log("[spectator] snapshot hash mismatch; refusing inconsistent state");
                spectator_client_close(&client);
                return 1;
            }
            if (ui_is_active()) {
                ui_render_game(&game, -1, "SPECTATOR");
            } else {
                game_render(&game, -1, "SPECTATOR", 0);
            }
            saw_final_state = game.finished;
        }
    }
    spectator_client_close(&client);
    return 0;
}

int main(int argc, char **argv)
{
    NetConfig cfg;
    Net net;
    SpectatorServer spectators;
    char err[256];
    int parsed;
    int rc;

    parsed = parse_args(argc, argv, &cfg);
    if (parsed == 1) {
        return 0;
    }
    if (parsed < 0) {
        usage(stderr, argv[0]);
        return 2;
    }

    if (ui_init(cfg.use_ui) != 0) {
        fprintf(stderr, "error: could not initialize ncurses terminal UI\n");
        return 1;
    }
    if (cfg.watch_mode) {
        rc = run_spectator(&cfg);
        ui_shutdown();
        return rc;
    }

    if (spectator_server_init(&spectators, cfg.spectator_port,
                              err, sizeof(err)) != 0) {
        ui_shutdown();
        fprintf(stderr, "spectator setup failed: %s\n", err);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    if (net_setup(&net, &cfg, err, sizeof(err)) != 0) {
        spectator_server_close(&spectators);
        ui_shutdown();
        fprintf(stderr, "network setup failed: %s\n", err);
        return 1;
    }

    rc = run_game(&net, &spectators);
    net_close(&net);
    spectator_server_close(&spectators);
    ui_shutdown();
    return rc;
}
