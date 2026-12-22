#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "connection.h"
#include "logger.h"
#include "server.h"
#include "thread_pool.h"

#define POLL_INTERVAL_MS 500

int server_init(const char *address, int port, int backlog) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        logger_write("socket() failed: %s", strerror(errno));
        return -1;
    }

    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
    };
    if (inet_pton(AF_INET, address, &addr.sin_addr) != 1) {
        logger_write("Invalid tcp_address: %s", address);
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, backlog) < 0) {
        logger_write("Cannot listen on port %d: %s", port, strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

void server_run(int server_fd) {
    struct pollfd listener = {.fd = server_fd, .events = POLLIN};
    while (server_running) {
        /* Сигнал может прийти в другой поток и не прервать accept(), поэтому ждём с таймаутом. */
        if (poll(&listener, 1, POLL_INTERVAL_MS) <= 0) continue;

        struct sockaddr_in addr;
        socklen_t addr_len = sizeof(addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&addr, &addr_len);
        if (client_fd < 0) {
            logger_write("accept() failed: %s", strerror(errno));
            continue;
        }

        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof(ip));
        logger_write("[NETWORK] New TCP connection from %s:%d", ip, ntohs(addr.sin_port));
        if (!thread_pool_add_task(client_fd)) logger_write("[NETWORK] Too many TCP clients, connection refused");
    }
}

void handle_client(int fd) {
    client_state_t state;
    if (connection_open(&state, fd, NULL)) {
        send_response(&state, "WELCOME", "Messenger Server v1.0");
        char chunk[4096];
        ssize_t n;
        while (!state.closing && (n = recv(fd, chunk, sizeof(chunk), 0)) > 0) {
            if (!connection_receive(&state, chunk, n)) break;
        }
    }
    connection_close(&state);
}
