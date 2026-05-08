#ifndef WS_SERVER_H
#define WS_SERVER_H

#include <libwebsockets.h>

/*
 * Entry point for the dedicated WebSocket server thread.
 * Initializes the Libwebsockets context, configures SSL/TLS, 
 * and runs the main event loop for handling real-time connections.
 */
void* ws_server_thread(void *arg);

/*
 * Initializes the thread-safe registry used to track active users.
 * Must be called before the WebSocket server starts accepting connections.
 */
void init_active_users(void);

/*
 * Registers an authenticated user in the active users list.
 * Maps their database user ID to their current Libwebsockets connection instance.
 */
void add_active_user(int user_id, struct lws *wsi);

/*
 * Removes a user from the active users list upon disconnection.
 */
void remove_active_user(int user_id);

/*
 * Looks up an active Libwebsockets connection instance by the user's database ID.
 * Used for routing real-time notifications to specific connected clients.
 * Returns the pointer to the connection instance, or NULL if the user is offline.
 */
struct lws* get_wsi_by_user_id(int user_id);

/*
 * Helper function to send raw string data directly to a specific user's WebSocket instance.
 */
void send_to_user(int user_id, const char *data, size_t len);

#endif