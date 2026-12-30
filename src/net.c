#define _POSIX_C_SOURCE 200809L

#include "net.h"

#include <arpa/inet.h>
#include "game.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"

#define printf ui_log

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void sleep_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

int net_parse_peer(const char *text, int *id_out, char *host_out,
                   size_t host_cap, int *port_out)
{
    const char *eq;
    const char *colon;
    char host[PEER_HOST_MAX];
    size_t host_len;
    char *end = NULL;
    long id;
    long port;

    if (text == NULL || id_out == NULL || host_out == NULL || port_out == NULL) {
        return -1;
    }
    eq = strchr(text, '=');
    colon = strrchr(text, ':');
    if (eq == NULL || colon == NULL || colon < eq + 2) {
        return -1;
    }

    host_len = (size_t)(colon - (eq + 1));
    if (host_len == 0 || host_len >= sizeof(host) || host_len >= host_cap) {
        return -1;
    }
    memcpy(host, eq + 1, host_len);
    host[host_len] = '\0';

    errno = 0;
    id = strtol(text, &end, 10);
    if (errno != 0 || end != eq || id < 0 || id >= MAX_PEERS) {
        return -1;
    }
    errno = 0;
    port = strtol(colon + 1, &end, 10);
    if (errno != 0 || end == colon + 1 || *end != '\0' || port < 1 ||
        port > 65535) {
        return -1;
    }

    *id_out = (int)id;
    snprintf(host_out, host_cap, "%s", host);
    *port_out = (int)port;
    return 0;
}

static int resolve_ipv4(const char *host, int port, struct sockaddr_in *out)
{
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    char port_text[16];
    int rc;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(port_text, sizeof(port_text), "%d", port);

    rc = getaddrinfo(host, port_text, &hints, &res);
    if (rc != 0 || res == NULL) {
        return -1;
    }
    memcpy(out, res->ai_addr, sizeof(*out));
    freeaddrinfo(res);
    return 0;
}

static int set_reuseaddr(int fd)
{
    int yes = 1;
    return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
}

static int find_peer_index(const Net *net, int peer_id)
{
    int i;
    for (i = 0; i < net->peer_count; i++) {
        if (net->peers[i].id == peer_id) {
            return i;
        }
    }
    return -1;
}

static int send_all(int fd, const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static int read_line_timeout(int fd, char *buf, size_t cap, int timeout_ms)
{
    size_t len = 0;
    long long deadline = now_ms() + timeout_ms;

    while (len + 1 < cap) {
        struct pollfd pfd;
        long long remaining = deadline - now_ms();
        int rc;
        char c;
        ssize_t n;

        if (remaining <= 0) {
            return -1;
        }
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        rc = poll(&pfd, 1, (int)remaining);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (rc == 0) {
            return -1;
        }
        n = recv(fd, &c, 1, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        buf[len++] = c;
        if (c == '\n') {
            buf[len] = '\0';
            return (int)len;
        }
    }
    return -1;
}

static int tcp_send_hello(int fd, const Net *net, char *err, size_t err_cap)
{
    char out[PROTO_LINE_MAX];

    if (proto_format_hello(out, sizeof(out), net->cfg.id, net->cfg.nplayers,
                           net->cfg.game_id, net->cfg.map_id) < 0 ||
        send_all(fd, out, strlen(out)) != 0) {
        snprintf(err, err_cap, "impossible d'envoyer HELLO");
        return -1;
    }
    return 0;
}

static int tcp_handshake(int fd, const Net *net, int expected_peer, char *err,
                         size_t err_cap)
{
    char in[PROTO_LINE_MAX];
    Message msg;

    if (tcp_send_hello(fd, net, err, err_cap) != 0) {
        return -1;
    }
    if (read_line_timeout(fd, in, sizeof(in), 15000) < 0) {
        snprintf(err, err_cap, "delai d'attente depasse en attendant HELLO");
        return -1;
    }
    if (proto_parse(in, &msg) != 0 || msg.type != MSG_HELLO) {
        snprintf(err, err_cap, "HELLO recu invalide");
        return -1;
    }
    if (msg.peer_id != expected_peer) {
        snprintf(err, err_cap, "identifiant du pair HELLO incorrect (recu %d, attendu %d)",
                 msg.peer_id, expected_peer);
        return -1;
    }
    if (msg.nplayers != net->cfg.nplayers || msg.game_id != net->cfg.game_id ||
        msg.map_id != net->cfg.map_id) {
        snprintf(err, err_cap, "configuration HELLO incoherente");
        return -1;
    }
    return 0;
}

static int tcp_connect_peer(Net *net, Peer *peer, char *err, size_t err_cap)
{
    long long deadline = now_ms() + 20000;
    int last_errno = 0;

    while (now_ms() < deadline) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        int flags;
        int rc;

        if (fd < 0) {
            snprintf(err, err_cap, "socket : %s", strerror(errno));
            return -1;
        }
        flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        rc = connect(fd, (struct sockaddr *)&peer->addr, sizeof(peer->addr));
        if (rc < 0 && errno == EINPROGRESS) {
            struct pollfd pfd;
            int so_error = 0;
            socklen_t so_len = sizeof(so_error);

            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            rc = poll(&pfd, 1, 1000);
            if (rc > 0 &&
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &so_len) == 0 &&
                so_error == 0) {
                rc = 0;
            } else {
                errno = (rc > 0 && so_error != 0) ? so_error : ECONNREFUSED;
                rc = -1;
            }
        }
        if (rc == 0) {
            fcntl(fd, F_SETFL, flags);
            if (tcp_handshake(fd, net, peer->id, err, err_cap) != 0) {
                close(fd);
                return -1;
            }
            peer->fd = fd;
            peer->connected = 1;
            printf("[tcp] connecte a P%d sur %s:%d\n", peer->id, peer->host,
                   peer->port);
            fflush(stdout);
            return 0;
        }
        last_errno = errno;
        close(fd);
        sleep_ms(100);
    }

    snprintf(err, err_cap, "impossible de se connecter a P%d sur %s:%d (%s)", peer->id,
             peer->host, peer->port,
             last_errno != 0 ? strerror(last_errno) : "delai depasse");
    return -1;
}

static int tcp_accept_one(Net *net, char *err, size_t err_cap)
{
    for (;;) {
        struct pollfd pfd;
        int fd;
        char in[PROTO_LINE_MAX];
        Message msg;
        int idx;

        pfd.fd = net->listen_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 20000) <= 0) {
            snprintf(err, err_cap, "delai d'attente depasse pour un pair entrant");
            return -1;
        }
        fd = accept(net->listen_fd, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            snprintf(err, err_cap, "acceptation de connexion : %s", strerror(errno));
            return -1;
        }
        if (read_line_timeout(fd, in, sizeof(in), 8000) < 0 ||
            proto_parse(in, &msg) != 0 || msg.type != MSG_HELLO) {
            close(fd);
            continue;
        }
        if (msg.peer_id >= net->cfg.id || msg.peer_id < 0 ||
            msg.nplayers != net->cfg.nplayers ||
            msg.game_id != net->cfg.game_id || msg.map_id != net->cfg.map_id) {
            close(fd);
            continue;
        }
        idx = find_peer_index(net, msg.peer_id);
        if (idx < 0 || net->peers[idx].connected) {
            close(fd);
            continue;
        }
        if (tcp_send_hello(fd, net, err, err_cap) != 0) {
            close(fd);
            continue;
        }
        net->peers[idx].fd = fd;
        net->peers[idx].connected = 1;
        printf("[tcp] connexion acceptee de P%d (%s:%d)\n", net->peers[idx].id,
               net->peers[idx].host, net->peers[idx].port);
        fflush(stdout);
        return 0;
    }
}

int net_setup(Net *net, const NetConfig *cfg, char *err, size_t err_cap)
{
    int i;
    int j;

    memset(net, 0, sizeof(*net));
    net->cfg = *cfg;
    net->listen_fd = -1;
    net->udp_fd = -1;
    net->peer_count = cfg->peer_count;

    if (cfg->nplayers < MIN_PLAYERS || cfg->nplayers > MAX_PLAYERS) {
        snprintf(err, err_cap, "le nombre de joueurs doit etre compris entre %d et %d",
                 MIN_PLAYERS, MAX_PLAYERS);
        return -1;
    }
    if (cfg->map_id < MAP_CLASSIC || cfg->map_id > MAP_RANDOM) {
        snprintf(err, err_cap, "l'identifiant de carte doit etre compris entre %d et %d",
                 MAP_CLASSIC, MAP_RANDOM);
        return -1;
    }
    if (cfg->id < 0 || cfg->id >= cfg->nplayers) {
        snprintf(err, err_cap, "l'identifiant doit etre compris entre 0 et %d", cfg->nplayers - 1);
        return -1;
    }
    if (cfg->port < 1 || cfg->port > 65535) {
        snprintf(err, err_cap, "le port doit etre compris entre 1 et 65535");
        return -1;
    }
    if (cfg->peer_count != cfg->nplayers - 1) {
        snprintf(err, err_cap, "%d options --peer attendues, %d recues",
                 cfg->nplayers - 1, cfg->peer_count);
        return -1;
    }

    for (i = 0; i < cfg->peer_count; i++) {
        Peer *peer = &net->peers[i];
        peer->id = cfg->peers[i].id;
        peer->port = cfg->peers[i].port;
        peer->fd = -1;
        snprintf(peer->host, sizeof(peer->host), "%s", cfg->peers[i].host);

        if (peer->id < 0 || peer->id >= cfg->nplayers || peer->id == cfg->id) {
            snprintf(err, err_cap, "identifiant de pair invalide : %d", peer->id);
            return -1;
        }
        for (j = 0; j < i; j++) {
            if (net->peers[j].id == peer->id) {
                snprintf(err, err_cap, "identifiant de pair en double : %d", peer->id);
                return -1;
            }
        }
        if (resolve_ipv4(peer->host, peer->port, &peer->addr) != 0) {
            snprintf(err, err_cap, "impossible de resoudre l'hote '%s' du pair %d",
                     peer->host, peer->id);
            return -1;
        }
    }

    if (cfg->proto == NET_UDP) {
        struct sockaddr_in bind_addr;

        net->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (net->udp_fd < 0) {
            snprintf(err, err_cap, "socket UDP : %s", strerror(errno));
            return -1;
        }
        memset(&bind_addr, 0, sizeof(bind_addr));
        bind_addr.sin_family = AF_INET;
        bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
        bind_addr.sin_port = htons((uint16_t)cfg->port);
        if (bind(net->udp_fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) != 0) {
            snprintf(err, err_cap, "liaison UDP sur le port %d : %s", cfg->port,
                     strerror(errno));
            net_close(net);
            return -1;
        }
        for (i = 0; i < net->peer_count; i++) {
            net->peers[i].connected = 1;
        }
        printf("[udp] ecoute sur 0.0.0.0:%d\n", cfg->port);
        fflush(stdout);
        return 0;
    }

    net->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (net->listen_fd < 0) {
        snprintf(err, err_cap, "socket TCP : %s", strerror(errno));
        return -1;
    }
    set_reuseaddr(net->listen_fd);
    {
        struct sockaddr_in bind_addr;
        memset(&bind_addr, 0, sizeof(bind_addr));
        bind_addr.sin_family = AF_INET;
        bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
        bind_addr.sin_port = htons((uint16_t)cfg->port);
        if (bind(net->listen_fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) != 0) {
            snprintf(err, err_cap, "liaison TCP sur le port %d : %s", cfg->port,
                     strerror(errno));
            net_close(net);
            return -1;
        }
    }
    if (listen(net->listen_fd, cfg->nplayers) != 0) {
        snprintf(err, err_cap, "ecoute : %s", strerror(errno));
        net_close(net);
        return -1;
    }
    printf("[tcp] ecoute sur 0.0.0.0:%d\n", cfg->port);
    fflush(stdout);

    /* Les identifiants inferieurs se connectent aux superieurs, qui acceptent. */
    for (i = 0; i < net->peer_count; i++) {
        if (net->peers[i].id > cfg->id &&
            tcp_connect_peer(net, &net->peers[i], err, err_cap) != 0) {
            net_close(net);
            return -1;
        }
    }
    for (i = 0; i < net->peer_count; i++) {
        if (net->peers[i].id < cfg->id &&
            tcp_accept_one(net, err, err_cap) != 0) {
            net_close(net);
            return -1;
        }
    }

    printf("[tcp] les %d connexion(s) entre pairs sont pretes\n", net->peer_count);
    fflush(stdout);
    return 0;
}

void net_close(Net *net)
{
    int i;
    if (net == NULL) {
        return;
    }
    for (i = 0; i < net->peer_count; i++) {
        if (net->peers[i].fd >= 0) {
            close(net->peers[i].fd);
            net->peers[i].fd = -1;
        }
        net->peers[i].connected = 0;
    }
    if (net->listen_fd >= 0) {
        close(net->listen_fd);
        net->listen_fd = -1;
    }
    if (net->udp_fd >= 0) {
        close(net->udp_fd);
        net->udp_fd = -1;
    }
}

int net_send_line(Net *net, int peer_id, const char *line)
{
    int idx = find_peer_index(net, peer_id);
    Peer *peer;

    if (idx < 0) {
        return -1;
    }
    peer = &net->peers[idx];
    if (net->cfg.proto == NET_TCP) {
        if (!peer->connected || peer->fd < 0) {
            return -1;
        }
        return send_all(peer->fd, line, strlen(line));
    }
    if (sendto(net->udp_fd, line, strlen(line), 0,
               (struct sockaddr *)&peer->addr, sizeof(peer->addr)) < 0) {
        return -1;
    }
    return 0;
}

int net_broadcast(Net *net, const char *line)
{
    int i;
    int failed = 0;

    for (i = 0; i < net->peer_count; i++) {
        if (net_send_line(net, net->peers[i].id, line) != 0) {
            failed++;
        }
    }
    if (net->cfg.proto == NET_TCP && failed > 0) {
        return -1;
    }
    return 0;
}

static int extract_line(Peer *peer, char *buf, size_t cap)
{
    char *nl = memchr(peer->rx, '\n', peer->rx_len);
    size_t len;
    size_t rest;

    if (nl == NULL) {
        return 0;
    }
    len = (size_t)(nl - peer->rx);
    if (len + 1 > cap) {
        return -1;
    }
    memcpy(buf, peer->rx, len);
    buf[len] = '\0';
    if (len > 0 && buf[len - 1] == '\r') {
        buf[len - 1] = '\0';
    }
    rest = peer->rx_len - len - 1;
    memmove(peer->rx, nl + 1, rest);
    peer->rx_len = rest;
    return 1;
}

static int poll_line_udp(Net *net, char *buf, size_t cap, int *from_peer,
                         int timeout_ms)
{
    long long deadline = now_ms() + timeout_ms;

    for (;;) {
        struct pollfd pfd;
        long long remaining;
        int rc;
        char datagram[2048];
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t n;
        int i;
        int sender = -1;

        remaining = deadline - now_ms();
        if (remaining < 0) {
            remaining = 0;
        }
        pfd.fd = net->udp_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        rc = poll(&pfd, 1, (int)remaining);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (rc == 0) {
            return 0;
        }
        n = recvfrom(net->udp_fd, datagram, sizeof(datagram) - 1, 0,
                     (struct sockaddr *)&from, &from_len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        datagram[n] = '\0';

        for (i = 0; i < net->peer_count; i++) {
            if (net->peers[i].addr.sin_addr.s_addr == from.sin_addr.s_addr &&
                net->peers[i].addr.sin_port == from.sin_port) {
                sender = net->peers[i].id;
                break;
            }
        }
        if (sender < 0) {
            /* Ignorer les datagrammes provenant d'adresses inconnues. */
            continue;
        }
        if ((size_t)n >= cap) {
            continue;
        }
        memcpy(buf, datagram, (size_t)n + 1);
        *from_peer = sender;
        return 1;
    }
}

static int poll_line_tcp(Net *net, char *buf, size_t cap, int *from_peer,
                         int timeout_ms)
{
    long long deadline = now_ms() + timeout_ms;

    for (;;) {
        struct pollfd fds[MAX_PEERS];
        int map[MAX_PEERS];
        int count = 0;
        int i;
        long long remaining;
        int rc;

        for (i = 0; i < net->peer_count; i++) {
            Peer *peer = &net->peers[i];
            int got;
            if (!peer->connected) {
                continue;
            }
            got = extract_line(peer, buf, cap);
            if (got == 1) {
                *from_peer = peer->id;
                return 1;
            }
            if (got < 0) {
                return -1;
            }
        }

        remaining = deadline - now_ms();
        if (remaining < 0) {
            remaining = 0;
        }
        for (i = 0; i < net->peer_count; i++) {
            if (net->peers[i].connected && net->peers[i].fd >= 0) {
                fds[count].fd = net->peers[i].fd;
                fds[count].events = POLLIN;
                fds[count].revents = 0;
                map[count] = i;
                count++;
            }
        }
        if (count == 0) {
            return -1;
        }

        rc = poll(fds, (nfds_t)count, (int)remaining);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (rc == 0) {
            return 0;
        }

        for (i = 0; i < count; i++) {
            Peer *peer;
            char tmp[1024];
            ssize_t n;
            int got;

            if (fds[i].revents == 0) {
                continue;
            }
            peer = &net->peers[map[i]];
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                n = recv(peer->fd, tmp, sizeof(tmp), 0);
                if (n < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    return -1;
                }
                if (n == 0) {
                    return -1;
                }
                if (peer->rx_len + (size_t)n >= sizeof(peer->rx)) {
                    return -1;
                }
                memcpy(peer->rx + peer->rx_len, tmp, (size_t)n);
                peer->rx_len += (size_t)n;
                got = extract_line(peer, buf, cap);
                if (got == 1) {
                    *from_peer = peer->id;
                    return 1;
                }
                if (got < 0) {
                    return -1;
                }
            }
        }
    }
}

int net_poll_line(Net *net, char *buf, size_t cap, int *from_peer,
                  int timeout_ms)
{
    if (net->cfg.proto == NET_UDP) {
        return poll_line_udp(net, buf, cap, from_peer, timeout_ms);
    }
    return poll_line_tcp(net, buf, cap, from_peer, timeout_ms);
}

const char *net_peer_label(const Net *net, int peer_id)
{
    static char buffers[4][PEER_HOST_MAX + 24];
    static int next = 0;
    int idx = find_peer_index(net, peer_id);
    char *buf = buffers[next++ % 4];

    if (idx < 0) {
        snprintf(buf, PEER_HOST_MAX + 24, "P%d(inconnu)", peer_id);
    } else {
        snprintf(buf, PEER_HOST_MAX + 24, "P%d(%s:%d)", net->peers[idx].id,
                 net->peers[idx].host, net->peers[idx].port);
    }
    return buf;
}
