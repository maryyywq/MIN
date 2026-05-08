#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdbool.h>
#include "thread_pool.h"
#include "protocol.h"
#include "logger.h"

static pthread_t *threads = NULL;
static size_t pool_size = 0;
static task_queue_t queue;
static volatile bool pool_running = true;

/*
 * Initializes the circular task queue.
 * Allocates the socket array and sets up the synchronization primitives.
 */
static void queue_init(task_queue_t *q, size_t capacity) {
    q->sockets = malloc(capacity * sizeof(int));
    q->capacity = capacity;
    q->size = 0;
    q->head = 0;
    q->tail = 0;
    pthread_mutex_init(&q->mutex, NULL);
    pthread_cond_init(&q->cond, NULL);
}

/*
 * Destroys the task queue, freeing memory and releasing synchronization primitives.
 */
static void queue_destroy(task_queue_t *q) {
    free(q->sockets);
    pthread_mutex_destroy(&q->mutex);
    pthread_cond_destroy(&q->cond);
}

/*
 * Adds a new socket descriptor to the tail of the circular queue.
 * If the queue is full, the calling thread blocks until space becomes available.
 * Signals one waiting worker thread once the item is added.
 */
static void queue_push(task_queue_t *q, int fd) {
    pthread_mutex_lock(&q->mutex);
    
    // Wait while the queue is full and the pool is active
    while (q->size == q->capacity && pool_running) {
        pthread_cond_wait(&q->cond, &q->mutex);
    }
    
    // Abort if the pool is shutting down
    if (!pool_running) {
        pthread_mutex_unlock(&q->mutex);
        return;
    }
    
    q->sockets[q->tail] = fd;
    q->tail = (q->tail + 1) % q->capacity;
    q->size++;
    
    // Notify an idle worker thread that a new task is available
    pthread_cond_signal(&q->cond);
    pthread_mutex_unlock(&q->mutex);
}

/*
 * Retrieves and removes a socket descriptor from the head of the circular queue.
 * If the queue is empty, the worker thread sleeps until notified.
 * Returns the client file descriptor, or -1 if the pool is shutting down.
 */
static int queue_pop(task_queue_t *q) {
    pthread_mutex_lock(&q->mutex);
    
    // Wait while the queue is empty and the pool is active
    while (q->size == 0 && pool_running) {
        pthread_cond_wait(&q->cond, &q->mutex);
    }
    
    // Exit gracefully if the pool is shutting down and no tasks remain
    if (!pool_running && q->size == 0) {
        pthread_mutex_unlock(&q->mutex);
        return -1;
    }
    
    int fd = q->sockets[q->head];
    q->head = (q->head + 1) % q->capacity;
    q->size--;
    
    // Notify producers that space is now available in the queue
    pthread_cond_signal(&q->cond);
    pthread_mutex_unlock(&q->mutex);
    
    return fd;
}

/*
 * The main execution routine for background worker threads.
 * Continuously fetches tasks from the queue and handles client communication.
 */
static void* worker_thread(void *arg) {
    (void)arg;
    
    while (pool_running) {
        int client_fd = queue_pop(&queue);
        if (client_fd < 0) break; // Exit loop if shutting down
        
        // Process the client connection using the protocol handler
        handle_client((void*)(intptr_t)client_fd);
        
        // Ensure the socket is closed after the interaction ends
        close(client_fd);
    }
    
    return NULL;
}

void thread_pool_init(size_t num_threads, size_t max_queue_size) {
    pool_size = num_threads;
    threads = malloc(num_threads * sizeof(pthread_t));
    queue_init(&queue, max_queue_size);

    // Spawn the requested number of worker threads
    for (size_t i = 0; i < num_threads; i++) {
        if (pthread_create(&threads[i], NULL, worker_thread, NULL) != 0) {
            logger_write("Failed to create thread %zu", i);
        }
    }
}

void thread_pool_add_task(int client_fd) {
    queue_push(&queue, client_fd);
}

void thread_pool_destroy(void) {
    pool_running = false;
    
    // Wake up all sleeping worker threads so they can check the running flag and exit
    pthread_mutex_lock(&queue.mutex);
    pthread_cond_broadcast(&queue.cond);
    pthread_mutex_unlock(&queue.mutex);

    // Wait for all threads to terminate safely
    for (size_t i = 0; i < pool_size; i++) {
        pthread_join(threads[i], NULL);
    }
    
    free(threads);
    queue_destroy(&queue);
}