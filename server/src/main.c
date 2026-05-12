#include <stdio.h>      
#include <stdlib.h>     
#include <signal.h>     
#include <unistd.h>     
#include <pthread.h>    
#include <string.h>    
#include <errno.h>      

#include "server.h"     // объявления функций server_init, server_run, переменная server_running
#include "thread_pool.h"// функции thread_pool_init, thread_pool_add_task, thread_pool_destroy
#include "logger.h"     // логирование: logger_init, logger_write, logger_close
#include "config.h"     // структура server_config_t, config_load, глобальная переменная config
#include "ws_server.h"  // функция ws_server_thread (запуск WebSocket-сервера в отдельном потоке)

/* 
 * Глобальный флаг, управляющий работой основного цикла сервера.
 * Объявлен как volatile, чтобы компилятор не оптимизировал его чтение,
 * так как флаг изменяется асинхронно из обработчика сигналов.
 */
volatile bool server_running = true;

/* 
 * Глобальный экземпляр конфигурации.
 * Разделяется между разными модулями через extern в config.h.
 */
server_config_t config;

/* 
 * Обработчик сигналов для корректного завершения работы.
 * Перехватывает SIGINT (Ctrl+C) и SIGTERM, устанавливает флаг server_running в false,
 * чтобы основные циклы могли выйти чисто.
 */
static void signal_handler(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        server_running = false;   // сигнал остановки – завершаем работу
        logger_write("Received signal %d, initiating graceful shutdown...", sig);
    }
}

int main(int argc, char *argv[]) {
    // Имя файла конфигурации по умолчанию
    const char *config_file = "config.conf";
    // Если в командной строке передан аргумент, используем его как имя файла конфигурации
    if (argc > 1) {
        config_file = argv[1];
    }

    // Загружаем настройки сервера из конфигурационного файла
    if (!config_load(config_file, &config)) {
        fprintf(stderr, "Failed to load configuration from %s\n", config_file);
        return EXIT_FAILURE;   // завершаем с кодом ошибки
    }

    // Настраиваем обработчики сигналов для перехвата сигналов завершения
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));      // обнуляем структуру
    sa.sa_handler = signal_handler;  // устанавливаем наш обработчик
    sigemptyset(&sa.sa_mask);        // не блокируем дополнительные сигналы во время обработки
    sa.sa_flags = 0;                 // без специальных флагов
    sigaction(SIGINT, &sa, NULL);    // перехватываем Ctrl+C
    sigaction(SIGTERM, &sa, NULL);   // перехватываем сигнал завершения от системы

    // Инициализируем систему логирования
    logger_init(config.log_file);
    logger_write("=== Messenger Server Starting ===");
    logger_write("Configuration loaded:");
    logger_write("  TCP port: %d", config.port);
    logger_write("  WebSocket port: %d", config.ws_port);
    logger_write("  Thread pool size: %d", config.thread_pool_size);
    logger_write("  Max clients backlog: %d", config.max_clients);
    logger_write("  Log file: %s", config.log_file);

    // Создаём и инициализируем основной TCP-серверный сокет 
    int server_fd = server_init(config.port, config.max_clients);
    if (server_fd < 0) {
        logger_write("Failed to initialize TCP server socket");
        return EXIT_FAILURE;
    }
    logger_write("TCP server listening on port %d", config.port);

    // Инициализируем пул потоков для асинхронной обработки входящих TCP-подключений
    thread_pool_init(config.thread_pool_size, config.max_clients * 2);
    logger_write("Thread pool initialized with %d threads", config.thread_pool_size);

    // Запускаем отдельный поток для работы Secure WebSocket (WSS) сервера
    pthread_t ws_thread;
    if (pthread_create(&ws_thread, NULL, ws_server_thread, NULL) != 0) { 
        logger_write("Failed to create WebSocket thread: %s", strerror(errno));
        // поток не создан, но сервер продолжит работу без WebSocket
    } else {
        logger_write("WebSocket thread started successfully");
    }

    // Запускаем основной цикл приёма TCP-подключений 
    server_run(server_fd);

    /* 
     * ПОСЛЕДОВАТЕЛЬНОСТЬ ЗАВЕРШЕНИЯ
     * Сюда мы попадаем только после того, как обработчик сигналов установит server_running = false.
     */
    logger_write("Shutting down the server...");

    // Останавливаем пул потоков: дожидаемся завершения всех задач и закрываем потоки
    thread_pool_destroy();
    logger_write("Thread pool stopped");

    // Дожидаемся завершения потока WebSocket (если он был создан)
    if (ws_thread) {
        pthread_join(ws_thread, NULL); // Блокируем текущий поток до тех пор, пока поток ws_thread не завершится, NULL - сохраняемое значение потока
        logger_write("WebSocket thread stopped");
    }

    // Закрываем основной серверный сокет
    close(server_fd);
    logger_write("TCP server socket closed");

    logger_write("=== Messenger Server Shutdown Complete ===");
    
    // Закрываем лог-файл и освобождаем ресурсы
    logger_close();

    return EXIT_SUCCESS;
}