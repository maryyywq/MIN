#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include "server.h"
#include "thread_pool.h"
#include "logger.h"

int server_init(int port, int backlog) {
    // Create a raw TCP/IPv4 socket
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        logger_write("socket() failed: %s", strerror(errno));
        return -1;
    }

    // Allow immediate reuse of the port after server restart
    int opt = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        logger_write("setsockopt() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    // Configure the server address structure
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY; // Listen on all available network interfaces
    addr.sin_port = htons(port);

    // Bind the socket to the specified port
    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        logger_write("bind() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    // Mark the socket as a passive listening socket
    if (listen(fd, backlog) < 0) {
        logger_write("listen() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

void server_run(int server_fd) {
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);

    // Keep accepting connections as long as the server is running
    while (server_running) {
        int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addr_len);
        
        if (client_fd < 0) {
            // Ignore interruption by system signals
            if (errno == EINTR) continue;
            logger_write("accept() failed: %s", strerror(errno));
            continue;
        }

        // Log the IP address and port of the newly connected client
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        logger_write("New TCP connection from %s:%d", client_ip, ntohs(client_addr.sin_port));

        // Offload the client handling to the background thread pool
        thread_pool_add_task(client_fd);
    }
}

void server_shutdown(void) {
    server_running = false;
}