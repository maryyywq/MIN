#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <libpq-fe.h>
#include <libwebsockets.h>

typedef struct client_state {
    int fd;
    struct lws *wsi;
    int user_id;
    char login[64];
    PGconn *db_conn;
} client_state_t;

void process_command(client_state_t *state, char *cmd);
void send_response(client_state_t *state, const char *status, const char *message);
void send_multiline(client_state_t *state, const char *data);
void* handle_client(void *arg);

#endif