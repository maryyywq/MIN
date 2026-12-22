#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <stdbool.h>
#include <stddef.h>

/* Обрабатывает одного клиента от начала до конца. Сокет закрывает сам пул. */
typedef void (*client_handler_t)(int fd);

bool thread_pool_init(size_t num_threads, size_t queue_size, client_handler_t handler);

/* Передаёт сокет рабочему потоку. Если очередь полна, закрывает сокет и возвращает false. */
bool thread_pool_add_task(int fd);

/* Разрывает соединения, которые сейчас обслуживаются, и дожидается завершения потоков. */
void thread_pool_destroy(void);

#endif
