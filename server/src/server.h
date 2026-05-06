#ifndef SERVER_H
#define SERVER_H

#include <stdbool.h>

// Инициализация серверного сокета, backlog - максимальная длина очереди ожидающих соединений
int server_init(int port, int backlog);

// Приём входящих соединений (основной цикл)
void server_run(int server_fd);

// Завершение работы сервера
void server_shutdown(void);

// Глобальный флаг работы сервера
extern volatile bool server_running;

#endif