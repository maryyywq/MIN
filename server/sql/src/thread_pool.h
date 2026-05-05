#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <stddef.h>
#include <pthread.h>

// Очередь задач (клиентские сокеты)
typedef struct {
    int *sockets;
    size_t capacity;
    size_t size;
    size_t head;
    size_t tail;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
} task_queue_t;

// Инициализация пула потоков
// num_threads - количество рабочих потоков
// max_queue_size - максимальный размер очереди задач
void thread_pool_init(size_t num_threads, size_t max_queue_size);

// Добавление клиентского сокета в очередь
void thread_pool_add_task(int client_fd);

// Остановка пула и ожидание завершения потоков
void thread_pool_destroy(void);

#endif