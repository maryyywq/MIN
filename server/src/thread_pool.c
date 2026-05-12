#include <stdio.h>      // для fprintf, printf (не используется напрямую)
#include <stdlib.h>     // для malloc, free
#include <pthread.h>    // для работы с потоками и мьютексами
#include <unistd.h>     // для close(), sleep (не используется)
#include <string.h>     // для strerror (не используется)
#include <errno.h>      // для переменной errno
#include <stdbool.h>    // для типа bool, true, false
#include "thread_pool.h"// объявления функций и task_queue_t
#include "protocol.h"   // для handle_client
#include "logger.h"     // для logger_write

// Статические (приватные для этого файла) переменные состояния пула потоков
static pthread_t *threads = NULL;      // массив идентификаторов потоков
static size_t pool_size = 0;           // количество потоков в пуле
static task_queue_t queue;             // очередь задач (структура определена в thread_pool.h)
static volatile bool pool_running = true; // флаг работы пула (volatile для видимости между потоками)

/*
 * Инициализирует кольцевую очередь задач.
 * Выделяет память под массив сокетов, устанавливает начальные значения.
 * capacity — максимальное количество задач в очереди.
 */
static void queue_init(task_queue_t *q, size_t capacity) {
    q->sockets = malloc(capacity * sizeof(int));  // выделяем память под дескрипторы
    q->capacity = capacity;                        // Запоминаем максимальную ёмкость очереди
    q->size = 0;                                   // текущее количество задач
    q->head = 0;                                   // индекс головы (откуда извлекаем)
    q->tail = 0;                                   // индекс хвоста (куда добавляем)
    pthread_mutex_init(&q->mutex, NULL);           // инициализируем мьютекс
    pthread_cond_init(&q->cond, NULL);             // инициализируем условную переменную для ожидания изменений очереди
}

/*
 * Уничтожает очередь задач: освобождает память и синхронизационные примитивы.
 */
static void queue_destroy(task_queue_t *q) {
    free(q->sockets);                      // освобождаем массив сокетов
    pthread_mutex_destroy(&q->mutex);      // уничтожаем мьютекс
    pthread_cond_destroy(&q->cond);        // уничтожаем условную переменную
}

/*
 * Добавляет новый файловый дескриптор (сокет клиента) в хвост очереди.
 * Если очередь заполнена, вызывающий поток блокируется, пока не освободится место.
 * После добавления сигнализирует одному из ожидающих рабочих потоков.
 */
static void queue_push(task_queue_t *q, int fd) {
    pthread_mutex_lock(&q->mutex);          // захватываем мьютекс для доступа к очереди
    
    // Пока очередь заполнена и пул работает — ждём (условная переменная освободит мьютекс и заблокирует поток)
    while (q->size == q->capacity && pool_running) {
        pthread_cond_wait(&q->cond, &q->mutex); // Блокируем текущий поток, отпуская мьютекс; просыпаемся при сигнале
    }
    
    // Если пул останавливается (pool_running == false), выходим, не добавляя задачу
    if (!pool_running) {
        pthread_mutex_unlock(&q->mutex);
        return;
    }
    
    // Добавляем файловый дескриптор в хвост кольцевого буфера
    q->sockets[q->tail] = fd;
    q->tail = (q->tail + 1) % q->capacity; // сдвигаем tail по модулю (кольцо)
    q->size++;                              // увеличиваем счётчик задач
    
    // Сигнализируем одному ожидающему потоку (пробуждаем один из спящих в queue_pop)
    pthread_cond_signal(&q->cond);
    pthread_mutex_unlock(&q->mutex);        // освобождаем мьютекс
}

/*
 * Извлекает и удаляет файловый дескриптор из головы очереди.
 * Если очередь пуста, поток засыпает до появления новой задачи.
 * Возвращает дескриптор клиента, или -1, если пул завершает работу и задач больше нет.
 */
static int queue_pop(task_queue_t *q) {
    pthread_mutex_lock(&q->mutex);
    
    // Пока очередь пуста и пул активен — ждём
    while (q->size == 0 && pool_running) {
        pthread_cond_wait(&q->cond, &q->mutex);
    }
    
    // Если пул завершается и очередь пуста — выходим с кодом -1
    if (!pool_running && q->size == 0) {
        pthread_mutex_unlock(&q->mutex);
        return -1;
    }
    
    // Извлекаем головной элемент
    int fd = q->sockets[q->head]; // Берём сокет из головы очереди
    q->head = (q->head + 1) % q->capacity;   // сдвигаем head
    q->size--;                                // уменьшаем счётчик
    
    // Сигнализируем производителям (потокам, которые могут ждать в queue_push), что появилось свободное место
    pthread_cond_signal(&q->cond);
    pthread_mutex_unlock(&q->mutex);
    
    return fd;
}

/*
 * Главная функция, выполняемая каждым рабочим потоком.
 * Бесконечно извлекает задачи из очереди и обрабатывает их вызовом handle_client().
 * При завершении пула поток выходит из цикла.
 */
static void* worker_thread(void *arg) {
    (void)arg;   // игнорируем аргумент (не используется)
    
    while (pool_running) {
        int client_fd = queue_pop(&queue);   // получаем очередной сокет (блокируется, если очередь пуста)
        if (client_fd < 0) break;            // если queue_pop вернул -1 — пул выключается, выходим
        
        // Обрабатываем клиентское подключение (функция из protocol.h)
        handle_client((void*)(intptr_t)client_fd);
        
        // После завершения общения закрываем сокет со стороны сервера
        close(client_fd);
    }
    
    return NULL;   // завершение потока
}

/*
 * Инициализирует пул потоков.
 * num_threads — количество рабочих потоков.
 * max_queue_size — максимальный размер очереди задач.
 */
void thread_pool_init(size_t num_threads, size_t max_queue_size) {
    pool_size = num_threads;
    threads = malloc(num_threads * sizeof(pthread_t)); // выделяем память под идентификаторы потоков
    queue_init(&queue, max_queue_size);                // инициализируем очередь

    // Создаём заданное количество рабочих потоков
    for (size_t i = 0; i < num_threads; i++) {
        if (pthread_create(&threads[i], NULL, worker_thread, NULL) != 0) {
            logger_write("Failed to create thread %zu", i);   // ошибка создания — логируем, но продолжаем
        }
    }
}

/*
 * Добавляет задачу в пул (клиентский сокет для обработки).
 * Вызов неблокирующий, если очередь полна — будет ждать.
 */
void thread_pool_add_task(int client_fd) {
    queue_push(&queue, client_fd);
}

/*
 * Останавливает пул потоков и освобождает ресурсы.
 * Устанавливает флаг pool_running = false, будит все спящие потоки,
 * дожидается их завершения и уничтожает очередь.
 */
void thread_pool_destroy(void) {
    pool_running = false;   // сигнал остановки
    
    // Захватываем мьютекс и будим все потоки, ожидающие на cond
    pthread_mutex_lock(&queue.mutex);
    pthread_cond_broadcast(&queue.cond);   // разбудить всех, кто ждёт в queue_push или queue_pop
    pthread_mutex_unlock(&queue.mutex);

    // Дожидаемся завершения каждого рабочего потока
    for (size_t i = 0; i < pool_size; i++) {
        pthread_join(threads[i], NULL);
    }
    
    free(threads);          // освобождаем массив идентификаторов
    queue_destroy(&queue);  // уничтожаем очередь и её примитивы
}