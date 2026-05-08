#ifndef SERVER_H
#define SERVER_H

#include <stdbool.h>

/*
 * Initializes the TCP server socket.
 * Creates the socket, sets reusable address options, binds it to the specified port,
 * and starts listening for incoming connections.
 * Returns the server socket file descriptor on success, or -1 on failure.
 */
int server_init(int port, int backlog);

/*
 * The main execution loop for the TCP server.
 * Blocks and waits for incoming client connections. Once a connection is accepted,
 * it passes the client socket to the thread pool for asynchronous processing.
 */
void server_run(int server_fd);

/*
 * Signals the server to stop accepting new connections and begin a graceful shutdown.
 */
void server_shutdown(void);

/*
 * Global flag controlling the main server loop.
 * Declared volatile to ensure memory visibility across different threads and signal handlers.
 */
extern volatile bool server_running;

#endif