#ifndef WS_SERVER_H
#define WS_SERVER_H

#include <stdbool.h>

#include "connection.h"

/* Поток WebSocket-сервера (WSS) и раздачи аватаров; работает, пока server_running. */
void *ws_server_thread(void *arg);

/* Будит поток сервера, чтобы он заметил сброшенный server_running. */
void ws_server_stop(void);

/* Просит libwebsockets вызвать событие writable. Можно вызывать из любого потока. */
void ws_request_write(client_state_t *state);

/*
 * Реестр вошедших WebSocket-клиентов. У пользователя может быть несколько соединений
 * (вкладки, устройства): уведомления получают все.
 */
void ws_register(client_state_t *state);
void ws_unregister(client_state_t *state);
bool ws_is_online(int user_id);
void ws_notify(int user_id, const char *status, const char *message);

#endif
