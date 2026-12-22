#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "db.h"
#include "logger.h"
#include "server.h"
#include "thread_pool.h"
#include "ws_server.h"

atomic_bool server_running = true;
server_config_t config;

/* В обработчике сигнала нельзя вызывать logger_write: он захватывает мьютекс. */
static void signal_handler(int sig) {
    (void)sig;
    server_running = false;
}

int main(int argc, char *argv[]) {
    const char *config_file = argc > 1 ? argv[1] : "config.conf";
    if (!config_load(config_file, &config)) {
        fprintf(stderr, "Failed to load configuration from %s\n", config_file);
        return EXIT_FAILURE;
    }
    if (sodium_init() < 0) {
        fprintf(stderr, "Failed to initialize libsodium\n");
        return EXIT_FAILURE;
    }

    struct sigaction sa = {.sa_handler = signal_handler};
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    logger_init(config.log_file);
    logger_write("=== Messenger Server Starting (TCP %d, WSS %d, %d threads) ===",
                 config.port, config.ws_port, config.thread_pool_size);

    PGconn *db = db_connect(config.db_conninfo);
    if (!db) {
        fprintf(stderr, "Failed to connect to the database, see %s\n", config.log_file);
        return EXIT_FAILURE;
    }
    db_reset_presence(db);
    db_disconnect(db);

    int server_fd = server_init(config.tcp_address, config.port, config.max_clients);
    if (server_fd < 0 || !thread_pool_init(config.thread_pool_size, config.max_clients, handle_client)) {
        fprintf(stderr, "Failed to start TCP server, see %s\n", config.log_file);
        return EXIT_FAILURE;
    }

    pthread_t ws_thread;
    int error = pthread_create(&ws_thread, NULL, ws_server_thread, NULL);
    if (error) {
        fprintf(stderr, "Failed to start WebSocket server: %s\n", strerror(error));
        return EXIT_FAILURE;
    }

    server_run(server_fd);

    logger_write("Shutting down...");
    thread_pool_destroy();
    ws_server_stop();
    pthread_join(ws_thread, NULL);
    close(server_fd);
    logger_write("=== Messenger Server Shutdown Complete ===");
    logger_close();
    return EXIT_SUCCESS;
}
