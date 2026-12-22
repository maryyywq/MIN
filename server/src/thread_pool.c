#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#include "logger.h"
#include "thread_pool.h"

typedef struct {
    pthread_t thread;
    int fd;             /* обслуживаемый сокет или -1 */
} worker_t;

static worker_t *workers = NULL;
static size_t worker_count = 0;
static client_handler_t handle = NULL;

/* Кольцевая очередь принятых сокетов. Всё состояние пула защищает один мьютекс. */
static int *queue = NULL;
static size_t queue_cap = 0;
static size_t queue_len = 0;
static size_t queue_head = 0;
static bool running = false;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t has_task = PTHREAD_COND_INITIALIZER;

static int queue_pop(void) {
    int fd = queue[queue_head];
    queue_head = (queue_head + 1) % queue_cap;
    queue_len--;
    return fd;
}

static void *worker_loop(void *arg) {
    worker_t *self = arg;
    pthread_mutex_lock(&mutex);
    for (;;) {
        while (running && queue_len == 0) pthread_cond_wait(&has_task, &mutex);
        if (!running) break;
        self->fd = queue_pop();
        pthread_mutex_unlock(&mutex);

        handle(self->fd);

        /* Закрываем под мьютексом: иначе destroy мог бы разорвать чужой сокет с тем же номером. */
        pthread_mutex_lock(&mutex);
        close(self->fd);
        self->fd = -1;
    }
    pthread_mutex_unlock(&mutex);
    return NULL;
}

bool thread_pool_init(size_t num_threads, size_t queue_size, client_handler_t handler) {
    workers = calloc(num_threads, sizeof(*workers));
    queue = calloc(queue_size, sizeof(*queue));
    if (!workers || !queue) return false;

    handle = handler;
    queue_cap = queue_size;
    queue_len = queue_head = worker_count = 0;
    running = true;
    for (size_t i = 0; i < num_threads; i++) {
        worker_t *worker = &workers[worker_count];
        worker->fd = -1;
        if (pthread_create(&worker->thread, NULL, worker_loop, worker) == 0) worker_count++;
        else logger_write("[ERROR] Failed to create worker thread %zu", i);
    }
    return worker_count > 0;
}

bool thread_pool_add_task(int fd) {
    pthread_mutex_lock(&mutex);
    bool accepted = running && queue_len < queue_cap;
    if (accepted) {
        queue[(queue_head + queue_len) % queue_cap] = fd;
        queue_len++;
        pthread_cond_signal(&has_task);
    }
    pthread_mutex_unlock(&mutex);
    if (!accepted) close(fd);
    return accepted;
}

void thread_pool_destroy(void) {
    pthread_mutex_lock(&mutex);
    running = false;
    /* Рабочий поток может ждать данных в recv(): shutdown() его разбудит. */
    for (size_t i = 0; i < worker_count; i++) {
        if (workers[i].fd >= 0) shutdown(workers[i].fd, SHUT_RDWR);
    }
    while (queue_len > 0) close(queue_pop());
    pthread_cond_broadcast(&has_task);
    pthread_mutex_unlock(&mutex);

    for (size_t i = 0; i < worker_count; i++) pthread_join(workers[i].thread, NULL);
    free(workers);
    free(queue);
    workers = NULL;
    queue = NULL;
}
