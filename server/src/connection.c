#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include "config.h"
#include "connection.h"
#include "db.h"
#include "logger.h"
#include "protocol.h"
#include "ws_server.h"

/* Пустой буфер больше этого размера освобождаем, чтобы один файл не занимал память до конца сеанса. */
#define KEEP_BUFFER (64 * 1024)

bool connection_open(client_state_t *state, int fd, struct lws *wsi) {
    memset(state, 0, sizeof(*state));
    state->fd = fd;
    state->wsi = wsi;
    pthread_mutex_init(&state->write_lock, NULL);
    state->db_conn = db_connect(config.db_conninfo);
    return state->db_conn != NULL;
}

void connection_sign_out(client_state_t *state) {
    /* Сначала убираем из реестра: после этого другие потоки уже не обратятся к state. */
    ws_unregister(state);
    if (state->user_id && !ws_is_online(state->user_id)) {
        db_set_online(state->db_conn, state->user_id, false);
    }
    state->user_id = 0;
    state->login[0] = '\0';
    state->session[0] = '\0';
}

void connection_close(client_state_t *state) {
    connection_sign_out(state);
    db_disconnect(state->db_conn);
    free(state->in_buf);
    while (state->out_head != state->out_tail) {
        free(state->out_queue[state->out_head]);
        state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
    }
    pthread_mutex_destroy(&state->write_lock);
}

static bool reserve_input(client_state_t *state, size_t needed) {
    if (needed <= state->in_cap) return true;
    size_t cap = state->in_cap ? state->in_cap : 4096;
    while (cap < needed) cap *= 2;
    char *buf = realloc(state->in_buf, cap);
    if (!buf) return false;
    state->in_buf = buf;
    state->in_cap = cap;
    return true;
}

bool connection_receive(client_state_t *state, const char *data, size_t len) {
    if (len == 0) return true;
    size_t limit = state->user_id ? MAX_COMMAND : MAX_GUEST_COMMAND;
    if (state->in_len + len > limit || !reserve_input(state, state->in_len + len)) {
        logger_write("[NETWORK] Command from user %d is too long, closing", state->user_id);
        return false;
    }
    memcpy(state->in_buf + state->in_len, data, len);

    /* Перевод строки ищем только в новых байтах: в старых его точно нет. */
    char *start = state->in_buf;
    char *scan = state->in_buf + state->in_len;
    char *end = scan + len;
    char *newline;
    while (!state->closing && (newline = memchr(scan, '\n', end - scan))) {
        *newline = '\0';
        process_command(state, start);
        start = scan = newline + 1;
    }

    state->in_len = end - start;
    memmove(state->in_buf, start, state->in_len);
    if (state->in_len == 0 && state->in_cap > KEEP_BUFFER) {
        free(state->in_buf);
        state->in_buf = NULL;
        state->in_cap = 0;
    }
    return true;
}

/*
 * TCP-клиенту данные уходят сразу. Для WebSocket писать можно только из потока libwebsockets,
 * поэтому сообщение встаёт в очередь и уходит по событию writable.
 */
static void send_raw(client_state_t *state, const char *data, size_t len) {
    pthread_mutex_lock(&state->write_lock);
    if (state->fd != -1) {
        size_t total = 0;
        while (total < len) {
            ssize_t sent = send(state->fd, data + total, len - total, MSG_NOSIGNAL);
            if (sent < 0 && errno == EINTR) continue;
            if (sent <= 0) break;
            total += sent;
        }
    } else if (state->wsi) {
        int next = (state->out_tail + 1) % MAX_OUT_QUEUE;
        unsigned char *buf = next != state->out_head ? malloc(LWS_PRE + len) : NULL;
        if (buf) {
            memcpy(buf + LWS_PRE, data, len);
            state->out_queue[state->out_tail] = (char *)buf;
            state->out_queue_len[state->out_tail] = len;
            state->out_tail = next;
            ws_request_write(state);
        } else {
            logger_write("[ERROR] Output queue is full for user %d", state->user_id);
        }
    }
    pthread_mutex_unlock(&state->write_lock);
}

void send_response(client_state_t *state, const char *status, const char *message) {
    char *line;
    int len = asprintf(&line, "%s %s\n", status, message ? message : "");
    if (len < 0) return;
    send_raw(state, line, len);
    free(line);
}
