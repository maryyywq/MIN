// =====================================================
// main.c - точка входа сервера мессенджера
// =====================================================

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
#include <string.h>
#include <errno.h>

#include "server.h"
#include "thread_pool.h"
#include "logger.h"
#include "config.h"
#include "ws_server.h"

// Глобальный флаг работы сервера
volatile bool server_running = true;

// Глобальная конфигурация (определена здесь, extern в других модулях)
server_config_t config;

// Обработчик сигналов для graceful shutdown
static void signal_handler(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        server_running = false;
        logger_write("Received signal %d, shutting down...", sig);
    }
}

int main(int argc, char *argv[]) {
    const char *config_file = "config.conf";
    if (argc > 1) {
        config_file = argv[1];
    }

    // Загрузка конфигурации
    if (!config_load(config_file, &config)) {
        fprintf(stderr, "Failed to load configuration from %s\n", config_file);
        return EXIT_FAILURE;
    }

    // Настройка обработчиков сигналов
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Инициализация логгера
    logger_init(config.log_file);
    logger_write("=== Messenger Server Starting ===");
    logger_write("Configuration:");
    logger_write("  TCP port: %d", config.port);
    logger_write("  WebSocket port: %d", config.ws_port);
    logger_write("  Thread pool size: %d", config.thread_pool_size);
    logger_write("  Max clients backlog: %d", config.max_clients);
    logger_write("  DB connection: %s", config.db_conninfo);
    logger_write("  Log file: %s", config.log_file);

    // Инициализация TCP сервера
    int server_fd = server_init(config.port, config.max_clients);
    if (server_fd < 0) {
        logger_write("Failed to initialize TCP server socket");
        return EXIT_FAILURE;
    }
    logger_write("TCP server listening on port %d", config.port);

    // Инициализация пула потоков для обработки TCP клиентов
    thread_pool_init(config.thread_pool_size, config.max_clients * 2);
    logger_write("Thread pool initialized with %d threads", config.thread_pool_size);

    // Запуск WebSocket сервера в отдельном потоке
    pthread_t ws_thread;
    if (pthread_create(&ws_thread, NULL, ws_server_thread, NULL) != 0) {
        logger_write("Failed to create WebSocket thread: %s", strerror(errno));
    } else {
        logger_write("WebSocket thread started");
    }

    // Основной цикл приёма TCP соединений
    server_run(server_fd);

    // Завершение работы
    logger_write("Shutting down...");

    // Остановка пула потоков (ждёт завершения всех задач)
    thread_pool_destroy();
    logger_write("Thread pool stopped");

    // Ожидание завершения WebSocket потока
    if (ws_thread) {
        pthread_join(ws_thread, NULL);
        logger_write("WebSocket thread stopped");
    }

    // Закрытие TCP сокета
    close(server_fd);
    logger_write("TCP server socket closed");

    logger_write("=== Messenger Server Shutdown Complete ===");
    logger_close();

    return EXIT_SUCCESS;
}