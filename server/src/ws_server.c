// =====================================================
// ws_server.c - WebSocket сервер на libwebsockets
// =====================================================

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <libwebsockets.h>

#include "ws_server.h"
#include "protocol.h"
#include "logger.h"
#include "config.h"
#include "db.h"

extern server_config_t config;
extern volatile bool server_running;

#define INITIAL_BUFFER_CAPACITY (1024 * 1024)   // 1 МБ начальный буфер

static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason,
                       void *user, void *in, size_t len) {
    (void)user;
    client_state_t *state = (client_state_t *)lws_wsi_user(wsi);

    switch (reason) {
        case LWS_CALLBACK_ESTABLISHED:
            state = calloc(1, sizeof(client_state_t));
            if (!state) return -1;
            state->fd = -1;
            state->wsi = wsi;
            state->user_id = 0;
            state->login[0] = '\0';

            state->db_conn = db_connect(config.db_conninfo);
            if (!state->db_conn) {
                free(state);
                return -1;
            }

            state->ws_buffer = malloc(INITIAL_BUFFER_CAPACITY);
            if (!state->ws_buffer) {
                db_disconnect(state->db_conn);
                free(state);
                return -1;
            }
            state->ws_buffer[0] = '\0';
            state->ws_buffer_len = 0;
            state->ws_buffer_capacity = INITIAL_BUFFER_CAPACITY;

            lws_set_wsi_user(wsi, state);
            logger_write("WebSocket client connected");
            send_response(state, "WELCOME", "Messenger Server v1.0 (WebSocket)");
            break;

        case LWS_CALLBACK_RECEIVE:
            state = (client_state_t *)lws_wsi_user(wsi);
            if (!state || !in || len == 0) break;

            if (state->ws_buffer_len + len + 1 > state->ws_buffer_capacity) {
                size_t new_capacity = state->ws_buffer_capacity * 2;
                while (state->ws_buffer_len + len + 1 > new_capacity)
                    new_capacity *= 2;
                char *new_buf = realloc(state->ws_buffer, new_capacity);
                if (!new_buf) {
                    logger_write("WebSocket buffer realloc failed, dropping connection");
                    return -1;
                }
                state->ws_buffer = new_buf;
                state->ws_buffer_capacity = new_capacity;
            }

            memcpy(state->ws_buffer + state->ws_buffer_len, in, len);
            state->ws_buffer_len += len;
            state->ws_buffer[state->ws_buffer_len] = '\0';

            char *start = state->ws_buffer;
            char *newline;
            while ((newline = strchr(start, '\n')) != NULL) {
                *newline = '\0';
                char *cmd = strdup(start);
                if (cmd) {
                    char *cr = strchr(cmd, '\r');
                    if (cr) *cr = '\0';

                    logger_write("[WS, user=%s] CMD: %s",
                                 state->login[0] ? state->login : "<anon>",
                                 cmd);

                    process_command(state, cmd);
                    free(cmd);
                }
                start = newline + 1;
            }

            size_t remaining = state->ws_buffer_len - (start - state->ws_buffer);
            if (remaining > 0) {
                memmove(state->ws_buffer, start, remaining);
                state->ws_buffer_len = remaining;
                state->ws_buffer[remaining] = '\0';
            } else {
                state->ws_buffer_len = 0;
                state->ws_buffer[0] = '\0';
            }
            break;

        case LWS_CALLBACK_CLOSED:
            state = (client_state_t *)lws_wsi_user(wsi);
            if (state) {
                logger_write("WebSocket client disconnected");
                if (state->user_id != 0) {
                    db_log_event(state->db_conn, "user_logout", state->user_id, NULL, "websocket closed");
                    char query[128];
                    snprintf(query, sizeof(query),
                             "UPDATE users SET status = 'offline', last_seen = NOW() WHERE id = %d",
                             state->user_id);
                    PQexec(state->db_conn, query);
                }
                db_disconnect(state->db_conn);
                free(state->ws_buffer);
                free(state);
            }
            break;

        default:
            break;
    }
    return 0;
}

static struct lws_protocols protocols[] = {
    {
        .name = "messenger-protocol",
        .callback = callback_ws,
        .per_session_data_size = sizeof(client_state_t),
        .rx_buffer_size = 2 * 1024 * 1024,   // 2 МБ
    },
    { NULL, NULL, 0, 0 }
};

void* ws_server_thread(void *arg) {
    (void)arg;
    struct lws_context_creation_info info;
    memset(&info, 0, sizeof(info));
    info.port = config.ws_port;
    info.protocols = protocols;
    info.gid = -1;
    info.uid = -1;
    info.max_http_header_data = 1024 * 1024;      // 1 MB
    info.pt_serv_buf_size = 2 * 1024 * 1024;      // 2 MB

    struct lws_context *context = lws_create_context(&info);
    if (!context) {
        logger_write("Failed to create WebSocket context");
        return NULL;
    }

    logger_write("WebSocket server started on port %d", config.ws_port);

    while (server_running) {
        lws_service(context, 50);
    }

    lws_context_destroy(context);
    logger_write("WebSocket server stopped");
    return NULL;
}