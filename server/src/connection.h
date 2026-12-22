#ifndef CONNECTION_H
#define CONNECTION_H

#include <libpq-fe.h>
#include <libwebsockets.h>
#include <pthread.h>
#include <stdbool.h>

#include "db.h"

#define MAX_OUT_QUEUE 100

/* Предел длины одной команды: до входа хватает короткой строки, после — файла на 10 МБ в Base64. */
#define MAX_GUEST_COMMAND (64 * 1024)
#define MAX_COMMAND (20 * 1024 * 1024)

/* Состояние одного подключения: TCP (fd) или WebSocket (wsi, при этом fd == -1). */
typedef struct client_state {
    int fd;
    struct lws *wsi;

    int user_id;                /* 0 — вход не выполнен */
    char login[64];
    char session[SESSION_TOKEN_SIZE];
    bool closing;               /* клиент попросил закрыть соединение (EXIT) */

    PGconn *db_conn;            /* у каждого подключения своё соединение с БД */

    char *in_buf;               /* ещё не завершённая команда */
    size_t in_len;
    size_t in_cap;

    /* Кольцевая очередь ответов для WebSocket */
    char *out_queue[MAX_OUT_QUEUE];
    size_t out_queue_len[MAX_OUT_QUEUE];
    int out_head;
    int out_tail;
    pthread_mutex_t write_lock; /* защищает сокет и очередь ответов */
} client_state_t;

/* Готовит состояние и подключается к БД. connection_close нужно вызвать даже после неудачи. */
bool connection_open(client_state_t *state, int fd, struct lws *wsi);
void connection_close(client_state_t *state);

/* Снимает вход с соединения, не закрывая его. */
void connection_sign_out(client_state_t *state);

/*
 * Принимает очередную порцию байтов и выполняет все команды, завершённые '\n'.
 * Границы порций могут не совпадать с границами команд.
 * Возвращает false, если соединение нужно разорвать.
 */
bool connection_receive(client_state_t *state, const char *data, size_t len);

/* Отправляет строку "<status> <message>\n"; message может быть NULL. */
void send_response(client_state_t *state, const char *status, const char *message);

#endif
