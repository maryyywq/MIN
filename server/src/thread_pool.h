#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <stddef.h>
#include <pthread.h>

/*
 * Thread-safe circular queue structure for managing pending client connections.
 * It uses a mutex for thread synchronization and a condition variable 
 * to notify sleeping threads when new tasks arrive.
 */
typedef struct {
    int *sockets;           // Array holding the client file descriptors
    size_t capacity;        // Maximum number of items the queue can hold
    size_t size;            // Current number of items in the queue
    size_t head;            // Index of the front of the queue (pop from here)
    size_t tail;            // Index of the back of the queue (push to here)
    pthread_mutex_t mutex;  // Mutex for locking the queue structure
    pthread_cond_t cond;    // Condition variable to wake up idle worker threads
} task_queue_t;

/*
 * Initializes the thread pool and starts the worker threads.
 * Allocates necessary memory and prepares the task queue.
 */
void thread_pool_init(size_t num_threads, size_t max_queue_size);

/*
 * Pushes a new client socket descriptor into the task queue.
 * Wakes up an idle worker thread to process the new connection.
 */
void thread_pool_add_task(int client_fd);

/*
 * Gracefully shuts down the thread pool.
 * Signals all threads to exit, waits for them to finish processing,
 * and releases all allocated memory.
 */
void thread_pool_destroy(void);

#endif