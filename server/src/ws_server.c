#include <libwebsockets.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "logger.h"
#include "server.h"
#include "ws_server.h"

/* ---------- Реестр соединений ---------- */

static client_state_t **online = NULL;
static size_t online_count = 0;
static size_t online_cap = 0;

/*
 * Пока мьютекс захвачен, соединение из реестра не может закрыться,
 * поэтому ws_notify отправляет сообщения, не отпуская его.
 */
static pthread_mutex_t online_mutex = PTHREAD_MUTEX_INITIALIZER;

void ws_register(client_state_t *state) {
    if (!state->wsi) return;
    pthread_mutex_lock(&online_mutex);
    bool known = false;
    for (size_t i = 0; i < online_count; i++) known = known || online[i] == state;
    if (!known && online_count == online_cap) {
        size_t cap = online_cap ? online_cap * 2 : 64;
        client_state_t **grown = realloc(online, cap * sizeof(*online));
        if (grown) {
            online = grown;
            online_cap = cap;
        }
    }
    if (!known && online_count < online_cap) online[online_count++] = state;
    pthread_mutex_unlock(&online_mutex);
}

void ws_unregister(client_state_t *state) {
    pthread_mutex_lock(&online_mutex);
    for (size_t i = 0; i < online_count; i++) {
        if (online[i] == state) {
            online[i] = online[--online_count];
            break;
        }
    }
    pthread_mutex_unlock(&online_mutex);
}

bool ws_is_online(int user_id) {
    bool found = false;
    pthread_mutex_lock(&online_mutex);
    for (size_t i = 0; i < online_count; i++) found = found || online[i]->user_id == user_id;
    pthread_mutex_unlock(&online_mutex);
    return found;
}

void ws_notify(int user_id, const char *status, const char *message) {
    pthread_mutex_lock(&online_mutex);
    for (size_t i = 0; i < online_count; i++) {
        if (online[i]->user_id == user_id) send_response(online[i], status, message);
    }
    pthread_mutex_unlock(&online_mutex);
}

/* ---------- Сервер ---------- */

static pthread_t service_thread;
static struct lws_context *_Atomic context = NULL;

void ws_request_write(client_state_t *state) {
    if (pthread_equal(pthread_self(), service_thread)) {
        lws_callback_on_writable(state->wsi);
    } else {
        /* Из чужого потока безопасен только lws_cancel_service: он будит цикл, см. EVENT_WAIT_CANCELLED. */
        lws_cancel_service(context);
    }
}

void ws_server_stop(void) {
    if (context) lws_cancel_service(context);
}

/* Отправляет одно сообщение из очереди. Возвращает -1, если соединение пора закрыть. */
static int write_next(client_state_t *state) {
    int result = 0;
    pthread_mutex_lock(&state->write_lock);
    if (state->out_head != state->out_tail) {
        char *buf = state->out_queue[state->out_head];
        size_t len = state->out_queue_len[state->out_head];
        state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
        if (lws_write(state->wsi, (unsigned char *)buf + LWS_PRE, len, LWS_WRITE_TEXT) < 0) result = -1;
        free(buf);
    }
    if (state->out_head != state->out_tail) lws_callback_on_writable(state->wsi);
    else if (state->closing) result = -1;
    pthread_mutex_unlock(&state->write_lock);
    return result;
}

static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len) {
    client_state_t *state = user;

    switch (reason) {
        case LWS_CALLBACK_ESTABLISHED:
            if (!connection_open(state, -1, wsi)) return -1;
            logger_write("[NETWORK] New WebSocket client connected");
            send_response(state, "WELCOME", "Messenger Server v1.0");
            return 0;

        case LWS_CALLBACK_RECEIVE:
            return connection_receive(state, in, len) ? 0 : -1;

        case LWS_CALLBACK_SERVER_WRITEABLE:
            return write_next(state);

        case LWS_CALLBACK_EVENT_WAIT_CANCELLED:
            lws_callback_on_writable_all_protocol(lws_get_context(wsi), lws_get_protocol(wsi));
            return 0;

        case LWS_CALLBACK_CLOSED:
            connection_close(state);
            logger_write("[NETWORK] WebSocket client disconnected");
            return 0;

        default:
            /* HTTP-запросы аватаров: завершает запрос после отдачи файла, чтобы соединение можно было
             * использовать повторно. Без этого браузер получает обрезанные картинки. */
            return lws_callback_http_dummy(wsi, reason, user, in, len);
    }
}

static const struct lws_protocols protocols[] = {
    {"messenger-protocol", callback_ws, sizeof(client_state_t), 64 * 1024, 0, NULL, 0},
    {"http", lws_callback_http_dummy, 0, 0, 0, NULL, 0},
    {NULL, NULL, 0, 0, 0, NULL, 0},
};

/* Аватары: /uploads/<файл> отдаётся из каталога ./uploads. */
static const struct lws_http_mount uploads_mount = {
    .mountpoint = "/uploads",
    .mountpoint_len = 8,
    .origin = "./uploads",
    .origin_protocol = LWSMPRO_FILE,
    .cache_max_age = 7 * 24 * 60 * 60,  /* новый аватар получает новый URL (?v=...) */
    .cache_reusable = 1,
};

void *ws_server_thread(void *arg) {
    (void)arg;
    service_thread = pthread_self();

    struct lws_context_creation_info info = {0};
    info.port = config.ws_port;
    info.protocols = protocols;
    info.mounts = &uploads_mount;
    info.gid = -1;
    info.uid = -1;
    info.pt_serv_buf_size = 64 * 1024;
    info.options = LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT;
    info.alpn = "http/1.1";     /* WebSocket поверх HTTP/2 не поддерживаем */
    info.ssl_cert_filepath = "cert.pem";
    info.ssl_private_key_filepath = "key.pem";

    context = lws_create_context(&info);
    if (!context) {
        logger_write("[ERROR] Failed to create LWS context. Check cert.pem and key.pem!");
        return NULL;
    }
    logger_write("[SYSTEM] WSS server started on port %d", config.ws_port);

    while (server_running) lws_service(context, 0);

    struct lws_context *finished = context;
    context = NULL;
    lws_context_destroy(finished);
    return NULL;
}
