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

/* 
 * Global flag used to keep the main server loops running.
 * Declared volatile to prevent compiler optimization, as it is modified 
 * asynchronously by the signal handler.
 */
volatile bool server_running = true;

/* 
 * Global configuration instance.
 * Shared across different modules via extern declaration in config.h.
 */
server_config_t config;

/* 
 * Signal handler for graceful shutdown. 
 * Catches SIGINT (Ctrl+C) and SIGTERM, switching the server_running flag 
 * to false so the main loops can exit cleanly.
 */
static void signal_handler(int sig) {
    if (sig == SIGINT || sig == SIGTERM) {
        server_running = false;
        logger_write("Received signal %d, initiating graceful shutdown...", sig);
    }
}

int main(int argc, char *argv[]) {
    // Use the default configuration file unless provided as a command-line argument
    const char *config_file = "config.conf";
    if (argc > 1) {
        config_file = argv[1];
    }

    // Load server settings from the configuration file
    if (!config_load(config_file, &config)) {
        fprintf(stderr, "Failed to load configuration from %s\n", config_file);
        return EXIT_FAILURE;
    }

    // Set up signal handlers to catch termination signals
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Initialize the logging system
    logger_init(config.log_file);
    logger_write("=== Messenger Server Starting ===");
    logger_write("Configuration loaded:");
    logger_write("  TCP port: %d", config.port);
    logger_write("  WebSocket port: %d", config.ws_port);
    logger_write("  Thread pool size: %d", config.thread_pool_size);
    logger_write("  Max clients backlog: %d", config.max_clients);
    logger_write("  Log file: %s", config.log_file);

    // Initialize the main TCP server socket
    int server_fd = server_init(config.port, config.max_clients);
    if (server_fd < 0) {
        logger_write("Failed to initialize TCP server socket");
        return EXIT_FAILURE;
    }
    logger_write("TCP server listening on port %d", config.port);

    // Initialize the thread pool to handle incoming TCP client connections asynchronously
    thread_pool_init(config.thread_pool_size, config.max_clients * 2);
    logger_write("Thread pool initialized with %d threads", config.thread_pool_size);

    // Spawn a dedicated thread to run the Secure WebSocket (WSS) server
    pthread_t ws_thread;
    if (pthread_create(&ws_thread, NULL, ws_server_thread, NULL) != 0) {
        logger_write("Failed to create WebSocket thread: %s", strerror(errno));
    } else {
        logger_write("WebSocket thread started successfully");
    }

    // Enter the main blocking loop to accept incoming TCP connections
    server_run(server_fd);

    /* 
     * SHUTDOWN SEQUENCE
     * Reached only after server_running is set to false by the signal handler.
     */
    logger_write("Shutting down the server...");

    // Wait for all worker threads to finish their current tasks and stop the thread pool
    thread_pool_destroy();
    logger_write("Thread pool stopped");

    // Wait for the WebSocket thread to safely exit
    if (ws_thread) {
        pthread_join(ws_thread, NULL);
        logger_write("WebSocket thread stopped");
    }

    // Close the main TCP listening socket
    close(server_fd);
    logger_write("TCP server socket closed");

    logger_write("=== Messenger Server Shutdown Complete ===");
    
    // Finalize logs and release file pointers
    logger_close();

    return EXIT_SUCCESS;
}