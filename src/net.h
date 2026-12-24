#ifndef TANK_BATTLE_NET_H
#define TANK_BATTLE_NET_H

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define MAX_PEERS 8
#define PEER_HOST_MAX 128
#define NET_LINE_MAX 512
#define TCP_RX_CAP 4096

typedef enum {
    NET_TCP = 0,
    NET_UDP = 1
} NetProtocol;

typedef struct {
    NetProtocol proto;
    int id;
    int nplayers;
    uint32_t game_id;
    int map_id;
    int port;
    int has_ansi;
    int use_ui;
    int spectator_port;
    int watch_mode;
    char watch_host[PEER_HOST_MAX];
    int watch_port;
    struct {
        int id;
        char host[PEER_HOST_MAX];
        int port;
    } peers[MAX_PEERS];
    int peer_count;
} NetConfig;

typedef struct {
    int id;
    char host[PEER_HOST_MAX];
    int port;
    struct sockaddr_in addr;
    int fd;                 /* TCP only */
    int connected;
    char rx[TCP_RX_CAP];
    size_t rx_len;
} Peer;

typedef struct {
    NetConfig cfg;
    int listen_fd;          /* TCP only */
    int udp_fd;             /* UDP only */
    Peer peers[MAX_PEERS];
    int peer_count;
} Net;

int net_parse_peer(const char *text, int *id_out, char *host_out,
                   size_t host_cap, int *port_out);

/*
 * Binds the local socket and, for TCP, connects / accepts and completes the
 * HELLO handshake with every peer. Returns 0 on success, -1 on error.
 */
int net_setup(Net *net, const NetConfig *cfg, char *err, size_t err_cap);
void net_close(Net *net);

/* Sends one complete protocol line to a peer. Returns 0 on success. */
int net_send_line(Net *net, int peer_id, const char *line);

/* Sends one line to every peer. TCP failures are fatal (-1). */
int net_broadcast(Net *net, const char *line);

/*
 * Waits up to timeout_ms for one protocol line.
 * Returns 1 when a line was stored in buf, 0 on timeout, -1 on socket error
 * or disconnection.
 */
int net_poll_line(Net *net, char *buf, size_t cap, int *from_peer,
                  int timeout_ms);

const char *net_peer_label(const Net *net, int peer_id);

#endif
