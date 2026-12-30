#ifndef TANK_BATTLE_SPECTATOR_H
#define TANK_BATTLE_SPECTATOR_H

#include <stddef.h>

#include "game.h"

#define SPECTATOR_MAX_CLIENTS 8

typedef struct {
    int listen_fd;
    int clients[SPECTATOR_MAX_CLIENTS];
    int client_count;
} SpectatorServer;

typedef struct {
    int fd;
    char rx[512];
    size_t rx_len;
} SpectatorClient;

int spectator_server_init(SpectatorServer *server, int port,
                          char *err, size_t err_cap);
void spectator_server_publish(SpectatorServer *server, const GameState *game);
void spectator_server_pump(SpectatorServer *server, const GameState *game);
void spectator_server_close(SpectatorServer *server);

int spectator_client_connect(SpectatorClient *client, const char *host,
                             int port, char *err, size_t err_cap);
int spectator_client_next(SpectatorClient *client, char *line, size_t cap,
                          int timeout_ms);
void spectator_client_close(SpectatorClient *client);

#endif
