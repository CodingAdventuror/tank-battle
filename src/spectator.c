#define _POSIX_C_SOURCE 200809L

#include "spectator.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "protocol.h"
#include "ui.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static long long monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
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

static int accept_pending(SpectatorServer *server)
{
    int first_new = server->client_count;

    for (;;) {
        int fd = accept(server->listen_fd, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            return -1;
        }
        if (server->client_count == SPECTATOR_MAX_CLIENTS) {
            ui_log("[spectator] nombre maximal de connexions atteint");
            close(fd);
            continue;
        }
        server->clients[server->client_count++] = fd;
        ui_log("[spectator] observateur connecte");
    }
    return first_new;
}

static void remove_client(SpectatorServer *server, int index)
{
    close(server->clients[index]);
    server->client_count--;
    if (index != server->client_count) {
        server->clients[index] = server->clients[server->client_count];
    }
}

static void send_snapshot(SpectatorServer *server, int index,
                          const char *line, size_t line_len)
{
    if (send_all(server->clients[index], line, line_len) != 0) {
        ui_log("[spectator] observateur deconnecte");
        remove_client(server, index);
    }
}

int spectator_server_init(SpectatorServer *server, int port,
                          char *err, size_t err_cap)
{
    struct sockaddr_in addr;
    int flags;
    int yes = 1;
    int i;

    memset(server, 0, sizeof(*server));
    server->listen_fd = -1;
    for (i = 0; i < SPECTATOR_MAX_CLIENTS; i++) {
        server->clients[i] = -1;
    }
    if (port == 0) {
        return 0;
    }
    server->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server->listen_fd < 0) {
        snprintf(err, err_cap, "socket du spectateur : %s", strerror(errno));
        return -1;
    }
    if (setsockopt(server->listen_fd, SOL_SOCKET, SO_REUSEADDR,
                   &yes, sizeof(yes)) != 0) {
        snprintf(err, err_cap, "option SO_REUSEADDR du spectateur : %s", strerror(errno));
        spectator_server_close(server);
        return -1;
    }
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(server->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(server->listen_fd, SPECTATOR_MAX_CLIENTS) != 0) {
        snprintf(err, err_cap, "port du spectateur %d : %s", port, strerror(errno));
        spectator_server_close(server);
        return -1;
    }
    flags = fcntl(server->listen_fd, F_GETFL, 0);
    if (flags < 0 ||
        fcntl(server->listen_fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        snprintf(err, err_cap, "options d'ecoute du spectateur : %s", strerror(errno));
        spectator_server_close(server);
        return -1;
    }
    ui_log("[spectator] flux TCP en lecture seule a l'ecoute sur le port %d", port);
    return 0;
}

static int format_snapshot(const GameState *game, char *line, size_t cap)
{
    int n = proto_format_state(line, cap, game);
    return n < 0 ? -1 : n;
}

void spectator_server_publish(SpectatorServer *server, const GameState *game)
{
    char line[PROTO_LINE_MAX];
    int line_len;
    int i;

    if (server == NULL || server->listen_fd < 0 || game == NULL) {
        return;
    }
    if (accept_pending(server) < 0) {
        ui_log("[spectator] echec de l'acceptation : %s", strerror(errno));
        return;
    }
    line_len = format_snapshot(game, line, sizeof(line));
    if (line_len < 0) {
        ui_log("[spectator] impossible de formater un snapshot d'etat");
        return;
    }
    for (i = 0; i < server->client_count;) {
        int old_count = server->client_count;
        send_snapshot(server, i, line, (size_t)line_len);
        if (server->client_count == old_count) {
            i++;
        }
    }
}

void spectator_server_pump(SpectatorServer *server, const GameState *game)
{
    char line[PROTO_LINE_MAX];
    int line_len;
    int first_new;
    int i;

    if (server == NULL || server->listen_fd < 0 || game == NULL) {
        return;
    }
    first_new = accept_pending(server);
    if (first_new < 0) {
        ui_log("[spectator] echec de l'acceptation : %s", strerror(errno));
        return;
    }
    if (first_new == server->client_count) {
        return;
    }
    line_len = format_snapshot(game, line, sizeof(line));
    if (line_len < 0) {
        ui_log("[spectator] impossible de formater un snapshot d'etat");
        return;
    }
    for (i = first_new; i < server->client_count;) {
        int old_count = server->client_count;
        send_snapshot(server, i, line, (size_t)line_len);
        if (server->client_count == old_count) {
            i++;
        }
    }
}

void spectator_server_close(SpectatorServer *server)
{
    int i;

    if (server == NULL) {
        return;
    }
    for (i = 0; i < server->client_count; i++) {
        if (server->clients[i] >= 0) {
            close(server->clients[i]);
        }
    }
    server->client_count = 0;
    if (server->listen_fd >= 0) {
        close(server->listen_fd);
        server->listen_fd = -1;
    }
}

int spectator_client_connect(SpectatorClient *client, const char *host,
                             int port, char *err, size_t err_cap)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    char port_text[16];
    long long deadline = monotonic_ms() + 30000;
    int rc;

    if (client == NULL || host == NULL || port < 1 || port > 65535) {
        snprintf(err, err_cap, "adresse du spectateur invalide");
        return -1;
    }
    memset(client, 0, sizeof(*client));
    client->fd = -1;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(port_text, sizeof(port_text), "%d", port);
    rc = getaddrinfo(host, port_text, &hints, &addresses);
    if (rc != 0 || addresses == NULL) {
        snprintf(err, err_cap, "impossible de resoudre l'hote du spectateur '%s' : %s",
                 host, gai_strerror(rc));
        return -1;
    }

    while (monotonic_ms() < deadline) {
        struct addrinfo *address;
        for (address = addresses; address != NULL; address = address->ai_next) {
            int fd = socket(address->ai_family, address->ai_socktype,
                            address->ai_protocol);
            if (fd < 0) {
                continue;
            }
            if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) {
                client->fd = fd;
                freeaddrinfo(addresses);
                return 0;
            }
            close(fd);
        }
        {
            struct timespec pause = {0, 250000000L};
            nanosleep(&pause, NULL);
        }
    }
    freeaddrinfo(addresses);
    snprintf(err, err_cap, "delai depasse lors de la connexion au flux du spectateur %s:%d",
             host, port);
    return -1;
}

int spectator_client_next(SpectatorClient *client, char *line, size_t cap,
                          int timeout_ms)
{
    long long deadline = monotonic_ms() + timeout_ms;

    if (client == NULL || client->fd < 0 || line == NULL || cap < 2) {
        return -1;
    }
    for (;;) {
        struct pollfd pfd;
        long long remaining = deadline - monotonic_ms();
        int rc;
        char ch;
        ssize_t n;

        if (remaining < 0) {
            remaining = 0;
        }
        pfd.fd = client->fd;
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
        n = recv(client->fd, &ch, 1, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        if (client->rx_len + 1 >= sizeof(client->rx)) {
            return -1;
        }
        client->rx[client->rx_len++] = ch;
        if (ch == '\n') {
            if (client->rx_len >= cap) {
                return -1;
            }
            memcpy(line, client->rx, client->rx_len);
            line[client->rx_len] = '\0';
            client->rx_len = 0;
            return 1;
        }
        if (monotonic_ms() >= deadline) {
            return 0;
        }
    }
}

void spectator_client_close(SpectatorClient *client)
{
    if (client != NULL && client->fd >= 0) {
        close(client->fd);
        client->fd = -1;
    }
}
