#ifndef SERVER_H
#define SERVER_H

#include <stdatomic.h>

/* Сбрасывается обработчиком сигналов; все циклы сервера проверяют этот флаг. */
extern atomic_bool server_running;

/* Открывает слушающий TCP-сокет на IPv4-адресе address. Возвращает дескриптор или -1. */
int server_init(const char *address, int port, int backlog);

/* Принимает подключения и передаёт их пулу потоков, пока server_running. */
void server_run(int server_fd);

/* Обслуживает одного TCP-клиента до отключения. */
void handle_client(int fd);

#endif
