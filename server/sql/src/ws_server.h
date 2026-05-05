#ifndef WS_SERVER_H
#define WS_SERVER_H

#include <stdbool.h>

// Запуск WebSocket сервера в отдельном потоке
void* ws_server_thread(void *arg);

#endif