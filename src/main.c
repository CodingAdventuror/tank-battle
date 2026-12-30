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
            "Tank Duel P2P - combat de chars au tour par tour sur TCP ou UDP\n"
            "\n"
            "Utilisation :\n"
            "  %s --proto tcp|udp --id ID --players N --port PORT \\\n"
            "     --peer ID=HOST:PORT [--peer ...] [--game ID] [--map MAP] \\\n"
            "     [--spectator-port PORT] [--plain-ui]\n"
            "  %s --spectate HOST:PORT [--plain-ui]\n"
            "\n"
            "Options :\n"
            "  --proto tcp|udp     Protocole de transport (obligatoire)\n"
            "  --id ID             Identifiant du joueur local : 0..N-1 (obligatoire)\n"
            "  --players N         Nombre de joueurs : 2..4 (defaut : 2)\n"
            "  --port PORT         Port local d'ecoute (obligatoire)\n"
            "  --peer ID=HOST:PORT Identifiant, adresse et port d'un autre pair ;\n"
            "                      repeter pour chaque autre joueur\n"
            "  --game ID           Identifiant partage de la partie (defaut : 1)\n"
            "  --map MAP           classic, crossroads, fortress ou random\n"
            "  --spectator-port N  Flux d'observation TCP en lecture seule (facultatif)\n"
            "  --spectate HOST:PORT  Observer une partie sans jouer\n"
            "  --plain-ui          Utiliser l'interface texte simple\n"
            "  --help              Afficher cette aide\n"
            "\n"
            "Exemple (2 joueurs, TCP, sur la meme machine) :\n"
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
 * Renvoie 0 si l'analyse reussit, 1 si l'aide a ete affichee, -1 en cas d'erreur.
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
            fprintf(stderr, "erreur : valeur manquante pour %s\n", arg);
            return -1;
        }

        if (strcmp(arg, "--proto") == 0) {
            const char *value = argv[++i];
            if (strcmp(value, "tcp") == 0) {
                cfg->proto = NET_TCP;
            } else if (strcmp(value, "udp") == 0) {
                cfg->proto = NET_UDP;
            } else {
                fprintf(stderr, "erreur : --proto doit etre tcp ou udp\n");
                return -1;
            }
            saw_proto = 1;
        } else if (strcmp(arg, "--id") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 0 || v >= MAX_PLAYERS) {
                fprintf(stderr, "erreur : --id invalide\n");
                return -1;
            }
            cfg->id = (int)v;
            saw_id = 1;
        } else if (strcmp(arg, "--players") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < MIN_PLAYERS ||
                v > MAX_PLAYERS) {
                fprintf(stderr, "erreur : --players doit etre compris entre %d et %d\n",
                        MIN_PLAYERS, MAX_PLAYERS);
                return -1;
            }
            cfg->nplayers = (int)v;
        } else if (strcmp(arg, "--game") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 4294967295L) {
                fprintf(stderr, "erreur : --game doit etre compris entre 1 et 4294967295\n");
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
                fprintf(stderr, "erreur : --map doit etre classic, crossroads, fortress ou random\n");
                return -1;
            }
        } else if (strcmp(arg, "--port") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 65535) {
                fprintf(stderr, "erreur : --port doit etre compris entre 1 et 65535\n");
                return -1;
            }
            cfg->port = (int)v;
            saw_port = 1;
        } else if (strcmp(arg, "--spectator-port") == 0) {
            long v;
            if (parse_long(argv[++i], &v) != 0 || v < 1 || v > 65535) {
                fprintf(stderr, "erreur : --spectator-port invalide\n");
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
                fprintf(stderr, "erreur : --spectate ne peut etre indique qu'une seule fois\n");
                return -1;
            }
            written = snprintf(peer_text, sizeof(peer_text), "0=%s", argv[++i]);
            if (written < 0 || written >= (int)sizeof(peer_text) ||
                net_parse_peer(peer_text, &id, host, sizeof(host), &port) != 0) {
                fprintf(stderr, "erreur : --spectate doit etre au format HOST:PORT\n");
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
                fprintf(stderr, "erreur : trop d'options --peer\n");
                return -1;
            }
            if (net_parse_peer(argv[++i], &id, host, sizeof(host), &port) != 0) {
                fprintf(stderr, "erreur : --peer doit etre au format ID=HOST:PORT\n");
                return -1;
            }
            cfg->peers[cfg->peer_count].id = id;
            cfg->peers[cfg->peer_count].port = port;
            snprintf(cfg->peers[cfg->peer_count].host,
                     sizeof(cfg->peers[cfg->peer_count].host), "%s", host);
            cfg->peer_count++;
        } else {
            fprintf(stderr, "erreur : option inconnue %s\n", arg);
            return -1;
        }
    }

    if (cfg->watch_mode) {
        if (saw_proto || saw_id || saw_port || cfg->peer_count != 0 ||
            cfg->spectator_port != 0) {
            fprintf(stderr, "erreur : --spectate ne peut pas etre combine aux options joueur\n");
            return -1;
        }
        return 0;
    }
    if (!saw_proto || !saw_id || !saw_port) {
        fprintf(stderr, "erreur : --proto, --id et --port sont obligatoires\n");
        return -1;
    }
    if (cfg->spectator_port == cfg->port) {
        fprintf(stderr, "erreur : --spectator-port doit etre different de --port\n");
        return -1;
    }
    return 0;
}

static void print_input_help(void)
{
    ui_log("Deplacement : W/A/S/D ou fleches | Tir : I/J/K/L | plateau, aide, quitter");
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
        return 0; /* ligne vide : redemander la commande */
    }
    if (strcmp(cmd, "up") == 0 || strcmp(cmd, "haut") == 0 ||
        strcmp(cmd, "w") == 0 ||
        strcmp(cmd, "move-up") == 0) {
        *action = ACT_MOVE_N;
        return 1;
    }
    if (strcmp(cmd, "right") == 0 || strcmp(cmd, "droite") == 0 ||
        strcmp(cmd, "d") == 0 ||
        strcmp(cmd, "move-right") == 0) {
        *action = ACT_MOVE_E;
        return 1;
    }
    if (strcmp(cmd, "down") == 0 || strcmp(cmd, "bas") == 0 ||
        strcmp(cmd, "s") == 0 ||
        strcmp(cmd, "move-down") == 0) {
        *action = ACT_MOVE_S;
        return 1;
    }
    if (strcmp(cmd, "left") == 0 || strcmp(cmd, "gauche") == 0 ||
        strcmp(cmd, "a") == 0 ||
        strcmp(cmd, "move-left") == 0) {
        *action = ACT_MOVE_W;
        return 1;
    }
    if (strcmp(cmd, "i") == 0 || strcmp(cmd, "tir-haut") == 0 ||
        strcmp(cmd, "fire-up") == 0 ||
        strcmp(cmd, "shoot-up") == 0) {
        *action = ACT_FIRE_N;
        return 1;
    }
    if (strcmp(cmd, "l") == 0 || strcmp(cmd, "tir-droite") == 0 ||
        strcmp(cmd, "fire-right") == 0 ||
        strcmp(cmd, "shoot-right") == 0) {
        *action = ACT_FIRE_E;
        return 1;
    }
    if (strcmp(cmd, "k") == 0 || strcmp(cmd, "tir-bas") == 0 ||
        strcmp(cmd, "fire-down") == 0 ||
        strcmp(cmd, "shoot-down") == 0) {
        *action = ACT_FIRE_S;
        return 1;
    }
    if (strcmp(cmd, "j") == 0 || strcmp(cmd, "tir-gauche") == 0 ||
        strcmp(cmd, "fire-left") == 0 ||
        strcmp(cmd, "shoot-left") == 0) {
        *action = ACT_FIRE_W;
        return 1;
    }
    if (strcmp(cmd, "h") == 0 || strcmp(cmd, "aide") == 0 ||
        strcmp(cmd, "help") == 0) {
        *control = 1;
        return 0;
    }
    if (strcmp(cmd, "etat") == 0 || strcmp(cmd, "state") == 0 ||
        strcmp(cmd, "plateau") == 0 || strcmp(cmd, "redessiner") == 0 ||
        strcmp(cmd, "redraw") == 0) {
        *control = 2;
        return 0;
    }
    if (strcmp(cmd, "q") == 0 || strcmp(cmd, "quitter") == 0 ||
        strcmp(cmd, "quit") == 0) {
        *control = 3;
        return 0;
    }
    return -1;
}

static void report_move_contact(const GameState *game, int player,
                                Action action, int old_x, int old_y)
{
    int i;
    const Tank *tank;

    if (action < ACT_MOVE_N || action > ACT_MOVE_W) {
        return;
    }

    tank = &game->tanks[player];
    if (tank->x == old_x && tank->y == old_y) {
        printf("[collision] P%d percute un autre char : deplacement bloque, tour consomme\n",
               player);
        return;
    }

    for (i = 0; i < game->nplayers; i++) {
        const Flag *flag = &game->flags[i];
        if (i != player && flag->alive && flag->x == tank->x &&
            flag->y == tank->y) {
            printf("[flag] P%d atteint le drapeau de base de P%d ; il reste intact\n",
                   player, i);
            return;
        }
    }
}

/*
 * Traite un message ACTION recu de from_peer.
 * Renvoie 1 si l'action est appliquee, 0 si elle est refusee/ignoree/dupliquee,
 * -1 en cas de divergence ou d'echec fatal d'envoi.
 */
static int process_incoming_action(Net *net, GameState *game, uint64_t *hashp,
                                   int from_peer, const Message *msg,
                                   LastApplied *last,
                                   SpectatorServer *spectators)
{
    char out[PROTO_LINE_MAX];
    const char *reason;

    if (msg->game_id != net->cfg.game_id) {
        printf("[drop] P%d a envoye une action pour une autre partie (%" PRIu32 ")\n",
               from_peer, msg->game_id);
        fflush(stdout);
        return 0;
    }

    if (msg->player != from_peer) {
        printf("[security] P%d a tente d'agir en tant que P%d : action refusee\n",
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
            /* Doublon du a la perte d'un ACK (surtout UDP) : confirmer a nouveau. */
            proto_format_ack(out, sizeof(out), net->cfg.game_id, last->turn,
                             last->post_hash);
            net_send_line(net, from_peer, out);
            printf("[duplicate] ACK du tour %" PRIu32 " renvoye a P%d\n",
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
        printf("[reject] P%d, tour %" PRIu32 ", %s : mauvaise sequence (attendu : %" PRIu32 ")\n",
               from_peer, msg->turn, game_action_name((Action)msg->action),
               game->turn);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "wrong_sequence");
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return 0;
    }

    if (msg->hash != *hashp) {
        printf("[DIVERGENCE] avant le tour %" PRIu32 " : P%d a le hash precedent %016" PRIx64
               ", l'etat local a le hash %016" PRIx64 "\n",
               msg->turn, from_peer, msg->hash, *hashp);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, "hash_mismatch");
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return -1;
    }

    reason = game_validate(game, msg->turn, from_peer, (Action)msg->action);
    if (reason != NULL) {
        printf("[reject] P%d, tour %" PRIu32 ", %s : %s\n",
               from_peer, msg->turn, game_action_name((Action)msg->action),
               reason);
        proto_format_reject(out, sizeof(out), net->cfg.game_id, msg->turn,
                            from_peer, reason);
        net_send_line(net, from_peer, out);
        fflush(stdout);
        return 0;
    }

    {
        int old_x = game->tanks[from_peer].x;
        int old_y = game->tanks[from_peer].y;
        if (game_apply(game, from_peer, (Action)msg->action) != 0) {
            printf("[error] echec de l'application locale d'une action pourtant valide\n");
            return -1;
        }
        report_move_contact(game, from_peer, (Action)msg->action,
                            old_x, old_y);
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
        printf("[error] impossible d'envoyer l'ACK a P%d\n", from_peer);
        return -1;
    }

    printf("[action] P%d, tour %" PRIu32 ", %s -> %s | hash d'etat %016" PRIx64 "\n",
           from_peer, msg->turn, game_action_name((Action)msg->action),
           net_peer_label(net, from_peer), *hashp);
    spectator_server_publish(spectators, game);
    fflush(stdout);
    return 1;
}

/*
 * Attend ACK/REJECT de chaque pair apres la diffusion de l'action locale.
 * En UDP, l'action est retransmise jusqu'a l'acquittement de tous les pairs.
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
            printf("[error] delai d'attente des accuses de reception depasse au tour %" PRIu32 "\n",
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
                printf("[error] connexion perdue en attente de l'ACK\n");
                return -1;
            }
            if (rc == 0) {
                continue;
            }
        }

        {
            Message msg;
            if (proto_parse(line, &msg) != 0) {
                printf("[warn] message mal forme recu de P%d, ignore\n", from_peer);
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
                    printf("[DIVERGENCE] l'ACK de P%d au tour %" PRIu32
                           " contient le hash final %016" PRIx64 ", le hash local est %016" PRIx64 "\n",
                           from_peer, turn, msg.hash, post_hash);
                    return -1;
                }
                acked[from_peer] = 1;
                ack_count++;
                printf("[ack] P%d a confirme le tour %" PRIu32 "\n", from_peer, turn);
                fflush(stdout);
            } else if (msg.type == MSG_REJECT) {
                if (msg.game_id != net->cfg.game_id || msg.player != from_peer) {
                    continue;
                }
                printf("[reject] P%d a refuse le tour %" PRIu32 " : %s\n",
                       from_peer, msg.turn, msg.reason);
                printf("[error] arret pour eviter de masquer une divergence d'etat\n");
                return -1;
            } else if (msg.type == MSG_ACTION) {
                /*
                 * Notre action attend encore ses accuses de reception : aucune
                 * action distante n'est valide. Le joueur suivant ne doit pas
                 * faire avancer l'etat prematurement.
                 */
                char out[PROTO_LINE_MAX];
                const char *reason = game->finished ? "game_over" :
                    (msg.turn != game->turn ? "wrong_sequence" : "not_your_turn");
                printf("[reject] P%d, tour %" PRIu32 ", %s : %s (ACK local en attente)\n",
                       from_peer, msg.turn, game_action_name((Action)msg.action),
                       reason);
                proto_format_reject(out, sizeof(out), net->cfg.game_id,
                                    msg.turn, from_peer, reason);
                net_send_line(net, from_peer, out);
                fflush(stdout);
            } else if (msg.type == MSG_BYE) {
                printf("[error] P%d a quitte la partie\n", from_peer);
                return -1;
            }
        }
    }
}

/*
 * Renvoie 1 si le joueur local a choisi de quitter, 0 si le tour est termine,
 * -1 en cas d'erreur reseau ou de protocole.
 */
static int play_local_turn(Net *net, GameState *game, uint64_t *hashp,
                           LastApplied *last, SpectatorServer *spectators)
{
    char input[128];
    Action action = ACT_MOVE_N;
    SpectatorIdleContext idle = {spectators, game};

    for (;;) {
        char *newline;
        int control = 0;
        int parsed;
        const char *reason;

        if (ui_prompt(net->cfg.id, input, sizeof(input), pump_spectators,
                      &idle) != 0) {
            printf("\n[local] fin de l'entree en attente d'une commande\n");
            return -1;
        }
        newline = strchr(input, '\n');
        if (newline == NULL) {
            if (!ui_is_active()) {
                int c;
                while ((c = getchar()) != '\n' && c != EOF) {
                    /* ignorer le reste d'une ligne trop longue */
                }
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
                printf("[local] vous quittez la partie\n");
                return 1;
            } else if (parsed < 0) {
                printf("Commande inconnue. Saisissez « h » pour afficher l'aide.\n");
            }
            continue;
        }
        if (parsed < 0) {
            printf("Commande inconnue. Saisissez « h » pour afficher l'aide.\n");
            continue;
        }

        reason = game_validate(game, game->turn, net->cfg.id, action);
        if (reason != NULL) {
            printf("Action illegale : %s\n", reason);
            continue;
        }
        break;
    }

    {
        char out[PROTO_LINE_MAX];
        uint32_t turn = game->turn;
        uint64_t prev_hash = *hashp;
        uint64_t post_hash;
        int old_x = game->tanks[net->cfg.id].x;
        int old_y = game->tanks[net->cfg.id].y;
        int rc;

        if (game_apply(game, net->cfg.id, action) != 0) {
            printf("[error] impossible d'appliquer l'action locale\n");
            return -1;
        }
        report_move_contact(game, net->cfg.id, action, old_x, old_y);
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
        printf("[send] P%d, tour %" PRIu32 ", %s | avant %016" PRIx64
               " -> apres %016" PRIx64 "\n",
               net->cfg.id, turn, game_action_name(action), prev_hash,
               post_hash);
        fflush(stdout);

        if (net_broadcast(net, out) != 0) {
            printf("[error] impossible d'envoyer ACTION a tous les pairs\n");
            return -1;
        }
        rc = wait_for_acks(net, game, out, turn, post_hash);
        if (rc != 0) {
            return -1;
        }
        spectator_server_publish(spectators, game);
        printf("[state] P%d, tour %" PRIu32 ", hash %016" PRIx64 "\n",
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
        if (ui_poll_quit()) {
            char bye[PROTO_LINE_MAX];
            if (proto_format_bye(bye, sizeof(bye), net->cfg.game_id) < 0 ||
                net_broadcast(net, bye) != 0) {
                printf("[error] impossible d'informer les pairs avant de quitter\n");
                return -1;
            }
            printf("[local] vous quittez la partie\n");
            return 1;
        }
        if (rc < 0) {
            printf("[error] connexion perdue en attendant P%d\n",
                   game->current);
            return -1;
        }
        if (rc == 0) {
            spectator_server_pump(spectators, game);
            continue;
        }
        if (proto_parse(line, &msg) != 0) {
            printf("[warn] message mal forme recu de P%d, ignore\n", from_peer);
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
                printf("[state] P%d, tour %" PRIu32 ", hash %016" PRIx64 "\n",
                       net->cfg.id, (uint32_t)(game->turn - 1),
                       game_hash(game));
                fflush(stdout);
                render_game(game, net->cfg.id,
                            net->cfg.proto == NET_TCP ? "TCP" : "UDP",
                            net->cfg.has_ansi);
                return 0; /* le tour peut maintenant etre le notre */
            }
        } else if (msg.type == MSG_BYE) {
            printf("[error] P%d a quitte la partie\n", from_peer);
            return -1;
        } else if (msg.type == MSG_HELLO) {
            printf("[warn] HELLO inattendu recu de P%d, ignore\n", from_peer);
        }
        /* Les ACK/REJECT perimes hors d'un envoi actif sont ignores. */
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
        fprintf(stderr, "erreur : impossible d'initialiser la carte choisie\n");
        return 1;
    }
    hash = game_hash(&game);

    printf("\nTank Duel P2P | partie %" PRIu32 " | %s | P%d sur %d\n",
           net->cfg.game_id, net->cfg.proto == NET_TCP ? "TCP" : "UDP",
           net->cfg.id, net->cfg.nplayers);
    printf("Carte : %s\n", game_map_name(game.map_id));
    printf("Hash initial de l'etat : %016" PRIx64 "\n", hash);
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
            int r = wait_for_remote_turn(net, &game, &hash, &last,
                                         spectators);
            if (r == 1) {
                quit = 1;
                break;
            }
            if (r < 0) {
                rc = 1;
                break;
            }
        }
    }

    if (!quit) {
        if (rc == 0 && game.finished) {
            if (game.winner >= 0) {
                printf("\nPartie terminee. Vainqueur : P%d. Hash final de l'etat : %016" PRIx64 "\n",
                       game.winner, hash);
            } else {
                printf("\nPartie terminee. Match nul. Hash final de l'etat : %016" PRIx64 "\n",
                       hash);
            }
            if (game.winner == net->cfg.id) {
                printf("Vous avez gagne !\n");
            } else if (game.winner >= 0) {
                printf("P%d a gagne.\n", game.winner);
            }
            ui_wait_for_exit();
        } else {
            printf("\nPartie interrompue a cause d'une erreur. Hash de l'etat local : %016" PRIx64 "\n",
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

    ui_log("[spectator] connexion a %s:%d",
           cfg->watch_host, cfg->watch_port);
    if (spectator_client_connect(&client, cfg->watch_host, cfg->watch_port,
                                 err, sizeof(err)) != 0) {
        ui_log("[spectator] %s", err);
        return 1;
    }
    ui_log("[spectator] connecte ; affichage en lecture seule");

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
            ui_log("[spectator] l'hote a ferme le flux avant la fin de la partie");
            spectator_client_close(&client);
            return 1;
        }
        if (rc == 0) {
            continue;
        }
        if (proto_parse(line, &msg) != 0 || msg.type != MSG_STATE) {
            ui_log("[spectator] snapshot d'etat invalide recu");
            spectator_client_close(&client);
            return 1;
        }
        {
            GameState game;
            if (game_init_map(&game, msg.nplayers, msg.game_id,
                              msg.map_id) != 0) {
                ui_log("[spectator] configuration de partie invalide dans le snapshot");
                spectator_client_close(&client);
                return 1;
            }
            game.turn = msg.turn;
            game.current = msg.current;
            game.finished = msg.finished;
            game.winner = msg.winner;
            memcpy(game.tanks, msg.tanks, sizeof(game.tanks));
            memcpy(game.flags, msg.flags, sizeof(game.flags));
            if (game_hash(&game) != msg.hash) {
                ui_log("[spectator] hash du snapshot different ; etat incoherent refuse");
                spectator_client_close(&client);
                return 1;
            }
            if (ui_is_active()) {
                ui_render_game(&game, -1, "SPECTATEUR");
            } else {
                game_render(&game, -1, "SPECTATEUR", 0);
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
        fprintf(stderr, "erreur : impossible d'initialiser l'interface ncurses\n");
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
        fprintf(stderr, "echec de la configuration du spectateur : %s\n", err);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    if (net_setup(&net, &cfg, err, sizeof(err)) != 0) {
        spectator_server_close(&spectators);
        ui_shutdown();
        fprintf(stderr, "echec de la configuration reseau : %s\n", err);
        return 1;
    }

    rc = run_game(&net, &spectators);
    net_close(&net);
    spectator_server_close(&spectators);
    ui_shutdown();
    return rc;
}
