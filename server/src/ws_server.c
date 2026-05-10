#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <libwebsockets.h>

#include "ws_server.h"
#include "protocol.h"
#include "logger.h"
#include "config.h"
#include "db.h"

// Внешние переменные, определённые в main.c
extern server_config_t config;          // глобальная конфигурация сервера
extern volatile bool server_running;    // флаг работы сервера (для остановки цикла)

#define MAX_ACTIVE_USERS 256            // максимальное количество одновременно подключённых WebSocket-пользователей

/*
 * Внутренняя структура, связывающая ID пользователя в БД с его активным WebSocket-соединением.
 */
typedef struct {
    int user_id;            // идентификатор пользователя в базе данных
    struct lws *wsi;        // указатель на объект libwebsockets, представляющий соединение
} active_user_t;

/* Глобальный реестр активных (авторизованных) WebSocket-пользователей */
static active_user_t active_users[MAX_ACTIVE_USERS];
static int active_count = 0;            // текущее количество активных пользователей

/* Мьютекс для потокобезопасного доступа к реестру (разные потоки могут отправлять уведомления) */
static pthread_mutex_t active_mutex = PTHREAD_MUTEX_INITIALIZER;

/*
 * Инициализирует реестр активных пользователей.
 * Вызывается перед запуском WebSocket-сервера.
 */
void init_active_users(void) {
    pthread_mutex_lock(&active_mutex);
    active_count = 0;       // просто обнуляем счётчик, массив не нужно очищать
    pthread_mutex_unlock(&active_mutex);
}

/*
 * Добавляет пользователя в список активных (после успешного LOGIN через WebSocket).
 * Если пользователь уже был в списке (допустим, переподключился), обновляется указатель wsi.
 * Параметры: user_id — идентификатор, wsi — указатель на соединение.
 */
void add_active_user(int user_id, struct lws *wsi) {
    pthread_mutex_lock(&active_mutex);
    
    // Проверяем, не зарегистрирован ли уже этот пользователь
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            active_users[i].wsi = wsi;   // обновляем соединение (старое может быть закрыто)
            pthread_mutex_unlock(&active_mutex);
            return;
        }
    }
    
    // Если есть место — добавляем новую запись
    if (active_count < MAX_ACTIVE_USERS) {
        active_users[active_count].user_id = user_id;
        active_users[active_count].wsi = wsi;
        active_count++;
        logger_write("[SYSTEM] User %d is now online via WebSocket", user_id);
    }
    
    pthread_mutex_unlock(&active_mutex);
}

/*
 * Удаляет пользователя из списка активных (при отключении).
 * Сдвигает последующие элементы массива влево, чтобы не было пустот.
 */
void remove_active_user(int user_id) {
    pthread_mutex_lock(&active_mutex);
    
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            // Сдвигаем все элементы после i на одну позицию влево
            for (int j = i; j < active_count - 1; j++) {
                active_users[j] = active_users[j + 1];
            }
            active_count--;
            logger_write("[SYSTEM] User %d is now offline from WebSocket", user_id);
            break;
        }
    }
    
    pthread_mutex_unlock(&active_mutex);
}

/*
 * Находит активный WebSocket-объект по ID пользователя.
 * Возвращает указатель на struct lws или NULL, если пользователь не в сети.
 */
struct lws* get_wsi_by_user_id(int user_id) {
    pthread_mutex_lock(&active_mutex);
    struct lws *wsi = NULL;
    
    for (int i = 0; i < active_count; i++) {
        if (active_users[i].user_id == user_id) {
            wsi = active_users[i].wsi;
            break;
        }
    }
    
    pthread_mutex_unlock(&active_mutex);
    return wsi;
}

/*
 * Конфигурация для встроенного HTTP-сервера (раздача статических файлов).
 * Используется только для публикации аватаров из директории "uploads".
 * При HTTP-запросе к /uploads/* файл ищется в ./uploads и отдаётся клиенту.
 */
static const struct lws_http_mount mount = {
    .mount_next = NULL,                 // следующий mount (нет)
    .mountpoint = "/uploads",          // URL-префикс
    .origin = "./uploads",             // локальная файловая директория
    .def = NULL,                       // файл для каталога по умолчанию (не нужен)
    .mountpoint_len = 8,               // длина строки "/uploads"
    .origin_protocol = LWSMPRO_FILE,   // протокол — файловая система
};

/*
 * Убеждается, что динамический буфер клиента имеет достаточную ёмкость.
 * Если требуется больше, увеличивает буфер с шагом +1 МБ.
 * использует realloc, поэтому предыдущий указатель может измениться.
 */
static void ensure_buffer_capacity(client_state_t *state, size_t required) {
    if (state->ws_buffer_capacity >= required) return;   // уже хватает
    
    // Начальная ёмкость 1 МБ, если буфер ещё не выделен
    size_t new_cap = state->ws_buffer_capacity ? state->ws_buffer_capacity : (1 * 1024 * 1024);
    while (new_cap < required) {
        new_cap += (1 * 1024 * 1024);    // увеличиваем порциями по 1 МБ
    }
    
    char *new_buf = realloc(state->ws_buffer, new_cap);
    if (!new_buf) {
        logger_write("[ERROR] Out of memory allocating %zu bytes for ws_buffer", new_cap);
        return;
    }
    
    state->ws_buffer = new_buf;
    state->ws_buffer_capacity = new_cap;
}

/*
 * Добавляет новый фрагмент входящих WebSocket-данных в персистентный буфер клиента.
 * Данные могут поступать фрагментами, поэтому мы накапливаем их до символа '\n'.
 */
static void append_to_buffer(client_state_t *state, const void *data, size_t len) {
    ensure_buffer_capacity(state, state->ws_buffer_len + len + 1);
    if (state->ws_buffer) {
        memcpy(state->ws_buffer + state->ws_buffer_len, data, len);
        state->ws_buffer_len += len;
        state->ws_buffer[state->ws_buffer_len] = '\0';   // завершающий ноль для удобства
    }
}

/*
 * Основной callback-функция libwebsockets.
 * Обрабатывает все события WebSocket-соединения: установка, получение данных, отправка, закрытие.
 */
static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason,
                       void *user, void *in, size_t len) {
    
    client_state_t *state = (client_state_t *)user;   // указатель на пользовательские данные (struct client_state)

    switch (reason) {
        // ===== СОБЫТИЕ: соединение установлено =====
        case LWS_CALLBACK_ESTABLISHED:
            // Инициализируем структуру состояния (память уже выделена libwebsockets)
            memset(state, 0, sizeof(client_state_t));
            state->fd = -1;                     // это WebSocket, не TCP
            state->wsi = wsi;
            
            // Инициализируем указатели циклической очереди отправки
            state->out_head = 0;
            state->out_tail = 0;
            
            // Создаём мьютекс для потокобезопасной записи (отправки)
            pthread_mutex_init(&state->write_lock, NULL);
            
            // Создаём отдельное подключение к БД для этого клиента
            state->db_conn = db_connect(config.db_conninfo);
            if (!state->db_conn) return -1;   // если не удалось — закрываем соединение
            
            // Сбрасываем таймаут ожидания рукопожатия (устанавливаем в 0 — без ограничения)
            lws_set_timeout(wsi, PENDING_TIMEOUT_AWAITING_CLIENT_HS_SEND, 0);

            logger_write("[NETWORK] New WebSocket client connected");
            send_response(state, "WELCOME", "Messenger Server v1.0");
            break;

        // ===== СОБЫТИЕ: получены данные (один или несколько фрагментов) =====
        case LWS_CALLBACK_RECEIVE:
            if (!state || !in || len == 0) break;
            
            // Добавляем фрагмент в буфер
            append_to_buffer(state, in, len);
            
            // Разбираем буфер построчно (команды отделяются '\n')
            char *start = state->ws_buffer;
            char *newline;
            while ((newline = strchr(start, '\n')) != NULL) {
                *newline = '\0';               // заменяем '\n' на '\0'
                process_command(state, start); // обрабатываем одну команду
                start = newline + 1;           // переходим к следующей строке
            }

            // Сдвигаем необработанный хвост буфера в начало (если остались неполные данные)
            size_t processed = start - state->ws_buffer;
            if (processed > 0) {
                size_t remaining = state->ws_buffer_len - processed;
                if (remaining > 0) {
                    memmove(state->ws_buffer, start, remaining);
                    state->ws_buffer_len = remaining;
                } else {
                    state->ws_buffer_len = 0;
                }
                state->ws_buffer[state->ws_buffer_len] = '\0';
            }
            break;

        // ===== СОБЫТИЕ: сокет готов к записи (libwebsockets вызывает, когда можно отправить данные) =====
        case LWS_CALLBACK_SERVER_WRITEABLE:
            if (!state) break;
            
            pthread_mutex_lock(&state->write_lock);
            
            // Если в очереди отправки есть сообщения — берём первое и отправляем
            if (state->out_head != state->out_tail) {
                char *buf = state->out_queue[state->out_head];
                size_t msg_len = state->out_queue_len[state->out_head];
                
                // Отправляем текстовый WebSocket-фрейм (буфер уже включает LWS_PRE)
                lws_write(wsi, (unsigned char *)buf + LWS_PRE, msg_len, LWS_WRITE_TEXT);
                free(buf);   // освобождаем отправленный буфер
                
                // Сдвигаем голову очереди
                state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
                
                // Если очередь не опустела, запрашиваем следующий вызов writable
                if (state->out_head != state->out_tail) {
                    lws_callback_on_writable(wsi);
                }
            }
            
            pthread_mutex_unlock(&state->write_lock);
            break;

        // ===== СОБЫТИЕ: соединение закрыто =====
        case LWS_CALLBACK_CLOSED:
            if (state) {
                logger_write("[NETWORK] WebSocket client disconnected");
                
                // Если пользователь был авторизован — удаляем из активного списка и обновляем статус в БД
                if (state->user_id != 0) {
                    remove_active_user(state->user_id);
                    char q[128]; 
                    snprintf(q, 128, "UPDATE users SET status = 'offline' WHERE id = %d", state->user_id);
                    if (state->db_conn) PQexec(state->db_conn, q);
                }
                
                // Закрываем соединение с базой данных
                if (state->db_conn) {
                    db_disconnect(state->db_conn);
                    state->db_conn = NULL;
                }
                
                // Освобождаем буфер накопления входящих команд
                if (state->ws_buffer) {
                    free(state->ws_buffer);
                    state->ws_buffer = NULL;
                }

                // Очищаем очередь исходящих сообщений, чтобы избежать утечек памяти
                pthread_mutex_lock(&state->write_lock);
                while (state->out_head != state->out_tail) {
                    free(state->out_queue[state->out_head]);
                    state->out_head = (state->out_head + 1) % MAX_OUT_QUEUE;
                }
                pthread_mutex_unlock(&state->write_lock);
                
                // Уничтожаем мьютекс
                pthread_mutex_destroy(&state->write_lock);
            }
            break;

        default: 
            break;
    }
    return 0;
}

/*
 * Список протоколов, поддерживаемых этим сервером.
 * Первый — наш кастомный WebSocket-протокол "messenger-protocol".
 * Второй — фиктивный HTTP-протокол для обработки статических файлов (через mount).
 * Последний — терминатор (NULL).
 */
static struct lws_protocols protocols[] = {
    {
        "messenger-protocol",        // имя протокола, должно совпадать с клиентским
        callback_ws,                 // callback-функция для этого протокола
        sizeof(client_state_t),      // размер пользовательских данных на одно соединение
        10 * 1024 * 1024,            // максимальный размер входящего фрейма (10 МБ)
        0, NULL, 0
    },
    { 
        "http",                      // встроенный протокол HTTP
        lws_callback_http_dummy,     // заглушка (файлы раздаются через mount)
        0, 0, 0, NULL, 0 
    },
    { NULL, NULL, 0, 0, 0, NULL, 0 } // признак конца массива
};

/*
 * Функция, запускаемая в отдельном потоке.
 * Инициализирует контекст libwebsockets, настраивает SSL, монтирует статику,
 * и запускает главный цикл обработки событий.
 * Работает, пока server_running == true.
 */
void* ws_server_thread(void *arg) {
    (void)arg;   // аргумент не используется
    init_active_users();   // подготовка реестра активных пользователей
    
    struct lws_context_creation_info info;
    memset(&info, 0, sizeof(info));
    info.port = config.ws_port;                // порт из конфигурации
    info.protocols = protocols;                // наши протоколы
    info.mounts = &mount;                      // монтируем статику /uploads
    info.gid = -1;                             // не менять группу
    info.uid = -1;                             // не менять пользователя
    info.max_http_header_data = 32768;         // максимальный размер HTTP-заголовков (32 КБ)
    
    info.pt_serv_buf_size = 10 * 1024 * 1024;   // буфер обслуживания на поток (10 МБ)
   
    // Включаем глобальную инициализацию SSL (для WSS)
    info.options |= LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT;
    info.alpn = "http/1.1";                    // используем HTTP/1.1 (ALPN)

    // Пути к SSL-сертификату и приватному ключу (должны существовать)
    info.ssl_cert_filepath = "cert.pem"; 
    info.ssl_private_key_filepath = "key.pem";

    // Создаём контекст libwebsockets
    struct lws_context *context = lws_create_context(&info);
    if (!context) {
        logger_write("[ERROR] Failed to create LWS context. Check cert.pem and key.pem!");
        return NULL;
    }

    logger_write("[SYSTEM] Secure WebSocket (WSS - HTTP/1.1) server started on port %d", config.ws_port);
    
    // Главный цикл обработки событий
    while (server_running) {
        lws_service(context, 50);   // обработать все ожидающие события, таймаут 50 мс
    }
    
    lws_context_destroy(context);   // освободить ресурсы
    return NULL;
}