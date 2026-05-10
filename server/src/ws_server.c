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

/*
 * Internal structure linking a database user ID to their active WebSocket connection.
 */
typedef struct {
    int user_id;
    struct lws *wsi;
} active_user_t;

/* Global registry of currently connected and authenticated WebSocket users */
static active_user_t active_users[MAX_ACTIVE_USERS];
static int active_count = 0;

/* Mutex to ensure thread-safe access to the active users registry */
static pthread_mutex_t active_mutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * Initializes the thread-safe registry used to track active users.
 */
void init_active_users(void) {
    pthread_mutex_lock(&active_mutex);
    active_count = 0;
    pthread_mutex_unlock(&active_mutex);
}

/*
 * Registers an authenticated user in the active users list.
 * Updates the connection instance if the user is already registered.
 */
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

/*
 * Removes a user from the active users list and shifts the array to fill the gap.
 */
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

/*
 * Looks up an active Libwebsockets connection instance by the user's database ID.
 * Returns the pointer to the connection instance, or NULL if the user is offline.
 */
struct lws* get_wsi_by_user_id(int user_id) {
    pthread_mutex_lock(&active_mutex);
    struct lws *wsi = NULL;
    
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            wsi = active_users[i].wsi;
            break;
        }
    }
    
    pthread_mutex_unlock(&active_mutex);
    return wsi;
}

/*
 * Configuration for the built-in HTTP server to serve static files.
 * Used exclusively to serve public avatar images from the "uploads" directory.
 */
static const struct lws_http_mount mount = {
    .mount_next = NULL,
    .mountpoint = "/uploads",
    .origin = "./uploads",
    .def = NULL,
    .mountpoint_len = 8,
    .origin_protocol = LWSMPRO_FILE,
};

/*
 * Ensures the client's dynamic buffer has enough allocated space to hold incoming data.
 */
static void ensure_buffer_capacity(client_state_t *state, size_t required) {
    if (state->ws_buffer_capacity >= required) return;
    
    size_t new_cap = state->ws_buffer_capacity ? state->ws_buffer_capacity : (1 * 1024 * 1024);
    while (new_cap < required) {
        new_cap += (1 * 1024 * 1024);
    }
    
    char *new_buf = realloc(state->ws_buffer, new_cap);
    if (!new_buf) {
        logger_write("[ERROR] Out of memory allocating %zu bytes for ws_buffer", new_cap);
        return;
    }
    
    state->ws_buffer = new_buf;
    state->ws_buffer_capacity = new_cap;
}

/*
 * Appends a new chunk of incoming WebSocket data to the client's persistent buffer.
 */
static void append_to_buffer(client_state_t *state, const void *data, size_t len) {
    ensure_buffer_capacity(state, state->ws_buffer_len + len + 1);
    if (state->ws_buffer) {
        memcpy(state->ws_buffer + state->ws_buffer_len, data, len);
        state->ws_buffer_len += len;
        state->ws_buffer[state->ws_buffer_len] = '\0';
    }
}

/*
 * The core Libwebsockets callback function.
 * Manages the lifecycle of a WebSocket connection, reading data, sending data via queues, 
 * and handling cleanups.
 */
static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason,
                       void *user, void *in, size_t len) {
    
    client_state_t *state = (client_state_t *)user;

    switch (reason) {
        case LWS_CALLBACK_ESTABLISHED:
            memset(state, 0, sizeof(client_state_t));
            state->fd = -1;
            state->wsi = wsi;
            
            // Initialize circular queue pointers
            state->out_head = 0;
            state->out_tail = 0;
            
            // ИСПРАВЛЕНИЕ 1: Имя переменной - write_lock
            pthread_mutex_init(&state->write_lock, NULL);
            
            state->db_conn = db_connect(config.db_conninfo);
            if (!state->db_conn) return -1; 
            
            lws_set_timeout(wsi, PENDING_TIMEOUT_AWAITING_CLIENT_HS_SEND, 0);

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

        case LWS_CALLBACK_SERVER_WRITEABLE:
            if (!state) break;
            
            // ИСПРАВЛЕНИЕ 1: Имя переменной - write_lock
            pthread_mutex_lock(&state->write_lock);
            
            // Check if there are messages waiting in the circular output queue
            if (state->out_head != state->out_tail) {
                char *buf = state->out_queue[state->out_head];
                size_t msg_len = state->out_queue_len[state->out_head];
                
                // Transmit the payload
                lws_write(wsi, (unsigned char *)buf + LWS_PRE, msg_len, LWS_WRITE_TEXT);
                free(buf);
                
                // Move the queue head forward
                state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
                
                // If the queue still has messages, request another writable callback
                if (state->out_head != state->out_tail) {
                    lws_callback_on_writable(wsi);
                }
            }
            
            pthread_mutex_unlock(&state->write_lock);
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

                // Cleanup any pending messages in the output queue to prevent memory leaks
                pthread_mutex_lock(&state->write_lock);
                while (state->out_head != state->out_tail) {
                    free(state->out_queue[state->out_head]);
                    state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
                }
                pthread_mutex_unlock(&state->write_lock);
                
                pthread_mutex_destroy(&state->write_lock);
            }
            break;

        default: 
            break;
    }
    return 0;
}

/*
 * Definition of the protocols supported by this server.
 */
static struct lws_protocols protocols[] = {
    {
        "messenger-protocol",
        callback_ws,
        sizeof(client_state_t),
        10 * 1024 * 1024,
        0, NULL, 0
    },
    { 
        "http", 
        lws_callback_http_dummy, 
        0, 0, 0, NULL, 0 
    },
    { NULL, NULL, 0, 0, 0, NULL, 0 }
};

/*
 * Entry point for the dedicated WebSocket server thread.
 * Initializes the Libwebsockets context, configures SSL/TLS, 
 * and runs the main event loop for handling real-time connections.
 */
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
    
    info.pt_serv_buf_size = 10 * 1024 * 1024;
   
    info.options |= LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT;
    info.alpn = "http/1.1"; 

    info.ssl_cert_filepath = "cert.pem"; 
    info.ssl_private_key_filepath = "key.pem";

    struct lws_context *context = lws_create_context(&info);
    if (!context) {
        logger_write("[ERROR] Failed to create LWS context. Check cert.pem and key.pem!");
        return NULL;
    }

    logger_write("[SYSTEM] Secure WebSocket (WSS - HTTP/1.1) server started on port %d", config.ws_port);
    
    while (server_running) {
        lws_service(context, 50);
    }
    
    lws_context_destroy(context);
    return NULL;
}