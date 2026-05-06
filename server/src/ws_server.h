#ifndef WS_SERVER_H
#define WS_SERVER_H

#include <libwebsockets.h>

void* ws_server_thread(void *arg);

// Работа с активными WebSocket-соединениями
void init_active_users(void);
void add_active_user(int user_id, struct lws *wsi);
void remove_active_user(int user_id);
struct lws* get_wsi_by_user_id(int user_id);
void send_to_user(int user_id, const char *data, size_t len);

#endif