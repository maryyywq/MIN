#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

typedef struct {
    int port;               // порт для TCP
    int ws_port;            // порт для WebSocket
    int thread_pool_size;
    int max_clients;
    char db_conninfo[256];
    char log_file[256];
} server_config_t;

extern server_config_t config;

bool config_load(const char *filename, server_config_t *cfg);

#endif