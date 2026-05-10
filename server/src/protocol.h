#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <libpq-fe.h>
#include <libwebsockets.h>
#include <pthread.h>

#define MAX_OUT_QUEUE 100

/*
 * Client State Structure
 * Holds all necessary information for an active connection.
 * This structure is designed to be protocol-agnostic, supporting both
 * raw TCP sockets (via 'fd') and Secure WebSockets (via 'wsi').
 */
typedef struct client_state {
    int fd;                     // File descriptor for legacy raw TCP connections
    struct lws *wsi;            // Libwebsockets instance pointer for WSS connections
    int user_id;                // Database ID of the authenticated user (0 if guest)
    char login[64];             // Username of the authenticated user
    PGconn *db_conn;            // Dedicated PostgreSQL connection for this client
    
    char *ws_buffer;            // Dynamic buffer for accumulating fragmented WebSocket frames
    size_t ws_buffer_len;       // Current length of the data inside ws_buffer
    size_t ws_buffer_capacity;  // Total allocated memory size for ws_buffer

    // A circular buffer queue to hold outgoing messages.
    // This prevents Libwebsockets from choking on massive E2E files 
    // when multiple threads try to write simultaneously.
    char *out_queue[MAX_OUT_QUEUE];
    size_t out_queue_len[MAX_OUT_QUEUE];
    int out_head;
    int out_tail;

    pthread_mutex_t write_lock; // Thread to write safely
} client_state_t;

/*
 * Main Command Router
 * Parses the incoming text command from the client, identifies the requested 
 * action (e.g., LOGIN, SEND, CREATE_GROUP), interacts with the database, 
 * and sends the appropriate response back to the client.
 * Modifies the input 'cmd' string in place during tokenization.
 */
void process_command(client_state_t *state, char *cmd);

/*
 * Response Formatter and Sender
 * Formats a status and an optional message into a single string (e.g., "OK Success\n")
 * and writes it to the appropriate client stream (TCP or WebSocket).
 */
void send_response(client_state_t *state, const char *status, const char *message);

/*
 * TCP Client Handler
 * The entry point for threads managing raw TCP connections.
 * It initializes the client state, handles the receive loop, and cleans up upon disconnect.
 */
void* handle_client(void *arg);

#endif