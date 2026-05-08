// =====================================================
// ws_server.c - WebSocket + HTTP сервер (SSL/TLS + 25MB Buffer)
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
            active_users[i].wsi = wsi;
            pthread_mutex_unlock(&active_mutex);
            return;
        }
    }
    if (active_count < MAX_ACTIVE_USERS) {
        active_users[active_count].user_id = user_id;
        active_users[active_count].wsi = wsi;
        active_count++;
        logger_write("[SYSTEM] User %d is now online via WebSocket", user_id);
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
            logger_write("[SYSTEM] User %d is now offline from WebSocket", user_id);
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

static const struct lws_http_mount mount = {
    .mount_next = NULL,
    .mountpoint = "/uploads",
    .origin = "./uploads",
    .def = NULL,
    .mountpoint_len = 8,
    .origin_protocol = LWSMPRO_FILE,
};

static void ensure_buffer_capacity(client_state_t *state, size_t required) {
    if (state->ws_buffer_capacity >= required) return;
    size_t new_cap = state->ws_buffer_capacity ? state->ws_buffer_capacity * 2 : 4096;
    while (new_cap < required) new_cap *= 2;
    char *new_buf = realloc(state->ws_buffer, new_cap);
    if (!new_buf) return;
    state->ws_buffer = new_buf;
    state->ws_buffer_capacity = new_cap;
}

static void append_to_buffer(client_state_t *state, const void *data, size_t len) {
    ensure_buffer_capacity(state, state->ws_buffer_len + len + 1);
    memcpy(state->ws_buffer + state->ws_buffer_len, data, len);
    state->ws_buffer_len += len;
    state->ws_buffer[state->ws_buffer_len] = '\0';
}

static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason,
                       void *user, void *in, size_t len) {
    
    client_state_t *state = (client_state_t *)user;

    switch (reason) {
        case LWS_CALLBACK_ESTABLISHED:
            memset(state, 0, sizeof(client_state_t));
            state->fd = -1;
            state->wsi = wsi;
            state->db_conn = db_connect(config.db_conninfo);
            
            if (!state->db_conn) return -1; 
            
            logger_write("[NETWORK] New WebSocket client connected");
            send_response(state, "WELCOME", "Messenger Server v1.0");
            break;

        case LWS_CALLBACK_RECEIVE:
            if (!state || !in || len == 0) break;
            append_to_buffer(state, in, len);
            
            char *start = state->ws_buffer;
            char *newline;
            while ((newline = strchr(start, '\n')) != NULL) {
                *newline = '\0';
                process_command(state, start);
                start = newline + 1;
            }

            size_t processed = start - state->ws_buffer;
            if (processed > 0) {
                size_t remaining = state->ws_buffer_len - processed;
                if (remaining > 0) {
                    memmove(state->ws_buffer, start, remaining);
                    state->ws_buffer_len = remaining;
                } else {
                    state->ws_buffer_len = 0;
                }
                state->ws_buffer[state->ws_buffer_len] = '\0';
            }
            break;

        case LWS_CALLBACK_CLOSED:
            if (state) {
                logger_write("[NETWORK] WebSocket client disconnected");
                if (state->user_id != 0) {
                    remove_active_user(state->user_id);
                    char q[128]; 
                    snprintf(q, 128, "UPDATE users SET status = 'offline' WHERE id = %d", state->user_id);
                    if (state->db_conn) PQexec(state->db_conn, q);
                }
                if (state->db_conn) {
                    db_disconnect(state->db_conn);
                    state->db_conn = NULL;
                }
                if (state->ws_buffer) {
                    free(state->ws_buffer);
                    state->ws_buffer = NULL;
                }
            }
            break;

        default: break;
    }
    return 0;
}

static struct lws_protocols protocols[] = {
    {
        "messenger-protocol",
        callback_ws,
        sizeof(client_state_t),
        25 * 1024 * 1024, // Буфер 25 МБ для файлов
        0, NULL, 0
    },
    { 
        "http", 
        lws_callback_http_dummy, 
        0, 0, 0, NULL, 0 
    },
    { NULL, NULL, 0, 0, 0, NULL, 0 }
};

void* ws_server_thread(void *arg) {
    (void)arg;
    init_active_users();
    struct lws_context_creation_info info;
    memset(&info, 0, sizeof(info));
    info.port = config.ws_port;
    info.protocols = protocols;
    info.mounts = &mount;
    info.gid = -1;
    info.uid = -1;
    info.max_http_header_data = 32768;
    info.pt_serv_buf_size = 25 * 1024 * 1024; // 25 MB буфер

    // Включаем SSL/TLS шифрование (WSS)
    info.options |= LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT;
    
    info.alpn = "http/1.1"; 
    // -------------------------------------

    info.ssl_cert_filepath = "cert.pem"; 
    info.ssl_private_key_filepath = "key.pem";

    struct lws_context *context = lws_create_context(&info);
    if (!context) {
        logger_write("[ERROR] Failed to create LWS context. Check cert.pem and key.pem!");
        return NULL;
    }

    logger_write("[SYSTEM] WebSocket server started on port %d", config.ws_port);
    while (server_running) {
        lws_service(context, 50);
    }
    lws_context_destroy(context);
    return NULL;
}