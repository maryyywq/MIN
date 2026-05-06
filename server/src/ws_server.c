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

// ---------- Управление активными пользователями ----------
#define MAX_ACTIVE_USERS 256

typedef struct {
    int user_id;
    struct lws *wsi;
} active_user_t;

static active_user_t active_users[MAX_ACTIVE_USERS];
static int active_count = 0;
static pthread_mutex_t active_mutex = PTHREAD_MUTEX_INITIALIZER;

void init_active_users(void) {
    pthread_mutex_lock(&active_mutex);
    active_count = 0;
    pthread_mutex_unlock(&active_mutex);
}

void add_active_user(int user_id, struct lws *wsi) {
    pthread_mutex_lock(&active_mutex);
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            for (int j = i; j < active_count - 1; j++) {
                active_users[j] = active_users[j + 1];
            }
            active_count--;
            break;
        }
    }
    if (active_count < MAX_ACTIVE_USERS) {
        active_users[active_count].user_id = user_id;
        active_users[active_count].wsi = wsi;
        active_count++;
        logger_write("User %d is now online", user_id);
    } else {
        logger_write("Too many active users, cannot add %d", user_id);
    }
    pthread_mutex_unlock(&active_mutex);
}

void remove_active_user(int user_id) {
    pthread_mutex_lock(&active_mutex);
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            for (int j = i; j < active_count - 1; j++) {
                active_users[j] = active_users[j + 1];
            }
            active_count--;
            logger_write("User %d is now offline", user_id);
            break;
        }
    }
    pthread_mutex_unlock(&active_mutex);
}

struct lws* get_wsi_by_user_id(int user_id) {
    pthread_mutex_lock(&active_mutex);
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            struct lws *wsi = active_users[i].wsi;
            pthread_mutex_unlock(&active_mutex);
            return wsi;
        }
    }
    pthread_mutex_unlock(&active_mutex);
    return NULL;
}

void send_to_user(int user_id, const char *data, size_t len) {
    struct lws *wsi = get_wsi_by_user_id(user_id);
    if (!wsi) return;
    unsigned char *buf = malloc(LWS_PRE + len);
    if (!buf) return;
    memcpy(buf + LWS_PRE, data, len);
    lws_write(wsi, buf + LWS_PRE, len, LWS_WRITE_TEXT);
    free(buf);
}
// -------------------------------------------------------

// Вспомогательные функции для динамического буфера
static void ensure_buffer_capacity(client_state_t *state, size_t required) {
    if (state->ws_buffer_capacity >= required) return;
    size_t new_cap = state->ws_buffer_capacity ? state->ws_buffer_capacity * 2 : 4096;
    while (new_cap < required) new_cap *= 2;
    char *new_buf = realloc(state->ws_buffer, new_cap);
    if (!new_buf) {
        logger_write("Failed to expand WebSocket buffer");
        return;
    }
    state->ws_buffer = new_buf;
    state->ws_buffer_capacity = new_cap;
}

static void append_to_buffer(client_state_t *state, const void *data, size_t len) {
    ensure_buffer_capacity(state, state->ws_buffer_len + len + 1);
    if (state->ws_buffer_capacity < state->ws_buffer_len + len + 1) return;
    memcpy(state->ws_buffer + state->ws_buffer_len, data, len);
    state->ws_buffer_len += len;
    state->ws_buffer[state->ws_buffer_len] = '\0';
}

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
            state->ws_buffer = NULL;
            state->ws_buffer_len = 0;
            state->ws_buffer_capacity = 0;
            state->db_conn = db_connect(config.db_conninfo);
            if (!state->db_conn) {
                free(state);
                return -1;
            }
            lws_set_wsi_user(wsi, state);
            logger_write("WebSocket client connected");
            send_response(state, "WELCOME", "Messenger Server v1.0 (WebSocket)");
            break;

        case LWS_CALLBACK_RECEIVE:
            state = (client_state_t *)lws_wsi_user(wsi);
            if (!state || !in || len == 0) break;

            append_to_buffer(state, in, len);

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
                    remove_active_user(state->user_id);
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
        .rx_buffer_size = 4 * 1024 * 1024,
    },
    { NULL, NULL, 0, 0 }
};

void* ws_server_thread(void *arg) {
    (void)arg;
    init_active_users();
    struct lws_context_creation_info info;
    memset(&info, 0, sizeof(info));
    info.port = config.ws_port;
    info.protocols = protocols;
    info.gid = -1;
    info.uid = -1;
    info.max_http_header_data = 4 * 1024 * 1024;      // 4 MB
    info.pt_serv_buf_size = 4 * 1024 * 1024;          // 4 MB
    // max_frame_size отсутствует в версии 4.3, не используем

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