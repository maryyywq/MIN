#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "avatar.h"
#include "config.h"
#include "db.h"
#include "logger.h"
#include "protocol.h"
#include "ws_server.h"

#define HISTORY_LIMIT 50

/* ---------- Отправка ---------- */

/*
 * TCP-клиенту данные уходят сразу. Для WebSocket писать можно только из потока libwebsockets,
 * поэтому сообщение встаёт в кольцевую очередь и уходит по событию writable.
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
            lws_callback_on_writable(state->wsi);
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

static void send_id(client_state_t *state, const char *status, int id) {
    char text[16];
    snprintf(text, sizeof(text), "%d", id);
    send_response(state, status, text);
}

/* Отправляет JSON из db.c и освобождает его. */
static void send_json(client_state_t *state, const char *status, char *json) {
    send_response(state, status, json);
    free(json);
}

static void notify_user_if_online(int user_id, const char *status, const char *message) {
    struct lws *wsi = get_wsi_by_user_id(user_id);
    client_state_t *target = wsi ? lws_wsi_user(wsi) : NULL;
    if (target) send_response(target, status, message);
}

static void notify_users(id_list_t users, const char *status, const char *message) {
    for (size_t i = 0; i < users.count; i++) notify_user_if_online(users.ids[i], status, message);
    free(users.ids);
}

/* Сообщает остальным участникам чата, что сообщение изменилось. */
static void broadcast_message_update(client_state_t *state, int message_id) {
    char id[16];
    snprintf(id, sizeof(id), "%d", message_id);
    notify_users(db_get_message_audience(state->db_conn, message_id, state->user_id), "MESSAGE_UPDATED", id);
}

/* ---------- Разбор аргументов ---------- */

/* Отрезает от args следующее слово; NULL, если слов больше нет. */
static char *next_word(char **args) {
    char *word = *args + strspn(*args, " \t");
    if (!*word) return NULL;
    char *end = word + strcspn(word, " \t");
    *args = *end ? end + 1 : end;
    *end = '\0';
    return word;
}

/* Положительный числовой идентификатор или 0, если его нет либо он некорректен. */
static int next_id(char **args) {
    char *word = next_word(args);
    if (!word) return 0;
    char *end;
    errno = 0;
    long value = strtol(word, &end, 10);
    return !errno && !*end && value > 0 && value <= INT_MAX ? (int)value : 0;
}

/* Значение в кавычках: "..." */
static char *next_quoted(char **args) {
    char *start = strchr(*args, '"');
    char *end = start ? strchr(start + 1, '"') : NULL;
    if (!end) return NULL;
    *end = '\0';
    *args = end + 1;
    return start + 1;
}

/* Необязательный префикс "REPLY_TO <id> " перед текстом сообщения. */
static int take_reply_id(char **args) {
    static const char prefix[] = "REPLY_TO ";
    if (strncmp(*args, prefix, sizeof(prefix) - 1) != 0) return 0;
    *args += sizeof(prefix) - 1;
    return next_id(args);
}

static void bad_arguments(client_state_t *state) {
    send_response(state, "ERROR", "Bad arguments");
}

/* ---------- Учётная запись ---------- */

static void cmd_register(client_state_t *state, char *args) {
    char *login = next_word(&args);
    char *password = next_word(&args);
    if (login && password && db_register_user(state->db_conn, login, password, args)) {
        logger_write("[AUTH] New user registered: '%s'", login);
        send_response(state, "OK", "Registration successful");
    } else {
        send_response(state, "ERROR", "Registration failed");
    }
}

static void cmd_login(client_state_t *state, char *args) {
    char *login = next_word(&args);
    char *password = next_word(&args);
    int user_id = db_check_credentials(state->db_conn, login, password);
    if (user_id == 0) {
        send_response(state, "ERROR", "Invalid credentials");
        return;
    }
    state->user_id = user_id;
    snprintf(state->login, sizeof(state->login), "%s", login);
    if (state->wsi) add_active_user(user_id, state->wsi);
    db_set_online(state->db_conn, user_id, true);
    logger_write("[AUTH] User %d ('%s') logged in", user_id, login);
    send_id(state, "OK", user_id);
}

static void cmd_exit(client_state_t *state, char *args) {
    (void)args;
    send_response(state, "BYE", "Goodbye");
}

static void cmd_get_profile(client_state_t *state, char *args) {
    (void)args;
    send_json(state, "PROFILE", db_get_profile(state->db_conn, state->user_id));
}

/* Разбирает пары вида KEY "значение": имя (ключ name_key) и AVATAR. */
static void parse_name_and_avatar(char *args, const char *name_key, char **name, char **avatar) {
    char *key;
    while ((key = next_word(&args))) {
        char *value = next_quoted(&args);
        if (strcmp(key, name_key) == 0) *name = value;
        else if (strcmp(key, "AVATAR") == 0) *avatar = value;
    }
}

static void cmd_update_profile(client_state_t *state, char *args) {
    char *name = NULL, *avatar = NULL;
    parse_name_and_avatar(args, "DISPLAY_NAME", &name, &avatar);

    char *url = avatar ? save_avatar(state->user_id, "user", avatar) : NULL;
    if (avatar && !url) {
        send_response(state, "ERROR", "Update failed: unsupported image");
    } else if (db_update_profile(state->db_conn, state->user_id, name, url)) {
        send_response(state, "OK", "Profile updated");
    } else {
        send_response(state, "ERROR", "Update failed");
    }
    free(url);
}

static void cmd_search_users(client_state_t *state, char *args) {
    send_json(state, "SEARCH_RESULT", db_search_users(state->db_conn, args, state->user_id));
}

static void cmd_update_public_key(client_state_t *state, char *args) {
    char *key = next_word(&args);
    if (key && db_save_public_key(state->db_conn, state->user_id, key)) {
        send_response(state, "OK", "Key updated");
    } else {
        bad_arguments(state);
    }
}

static void cmd_get_public_key(client_state_t *state, char *args) {
    char *login = next_word(&args);
    if (!login) return bad_arguments(state);

    char *key = db_get_public_key(state->db_conn, db_get_user_id(state->db_conn, login));
    char *reply;
    if (asprintf(&reply, "%s %s", login, key ? key : "NONE") >= 0) {
        send_response(state, "PUBLIC_KEY", reply);
        free(reply);
    }
    free(key);
}

/* ---------- Личные сообщения ---------- */

static void cmd_get_chats(client_state_t *state, char *args) {
    (void)args;
    send_json(state, "CHATS", db_get_chats(state->db_conn, state->user_id));
}

static void cmd_send(client_state_t *state, char *args) {
    int recipient_id = db_get_user_id(state->db_conn, next_word(&args));
    if (recipient_id == 0 || recipient_id == state->user_id) {
        send_response(state, "ERROR", "Unknown recipient");
        return;
    }
    int reply_id = take_reply_id(&args);
    if (!*args) return bad_arguments(state);
    int message_id = db_save_private_message(state->db_conn, state->user_id, recipient_id, args, reply_id);
    if (message_id == 0) {
        send_response(state, "ERROR", "Message not sent");
        return;
    }
    send_id(state, "SENT", message_id);
    notify_user_if_online(recipient_id, "NEW_MESSAGE", state->login);
}

static void cmd_history(client_state_t *state, char *args) {
    int other_id = db_get_user_id(state->db_conn, next_word(&args));
    if (other_id > 0 && other_id != state->user_id) notify_user_if_online(other_id, "NEW_CHAT", "");
    send_json(state, "HISTORY", db_get_private_history(state->db_conn, state->user_id, other_id, HISTORY_LIMIT));
}

/* ---------- Действия с сообщениями ---------- */

static void cmd_edit_message(client_state_t *state, char *args) {
    int message_id = next_id(&args);
    if (!message_id || !*args) return bad_arguments(state);
    if (db_edit_message(state->db_conn, message_id, state->user_id, args)) {
        send_response(state, "OK", "Edited");
        broadcast_message_update(state, message_id);
    } else {
        send_response(state, "ERROR", "Edit failed");
    }
}

static void cmd_delete_message(client_state_t *state, char *args) {
    int message_id = next_id(&args);
    if (!message_id) return bad_arguments(state);
    if (db_delete_message(state->db_conn, message_id, state->user_id)) {
        send_response(state, "OK", "Deleted");
        broadcast_message_update(state, message_id);
    } else {
        send_response(state, "ERROR", "Delete failed");
    }
}

static void cmd_react(client_state_t *state, char *args) {
    int message_id = next_id(&args);
    char *emoji = next_word(&args);
    if (!message_id || !emoji) return bad_arguments(state);
    if (db_can_access_message(state->db_conn, message_id, state->user_id)
        && db_toggle_reaction(state->db_conn, message_id, state->user_id, emoji)) {
        send_response(state, "OK", "Reaction updated");
        broadcast_message_update(state, message_id);
    } else {
        send_response(state, "ERROR", "Reaction failed");
    }
}

/* ---------- Группы ---------- */

/* Проверяет роль в группе; если прав не хватает, сам отвечает ошибкой. */
static bool require_role(client_state_t *state, int group_id, bool admin) {
    char *role = db_get_user_role_in_group(state->db_conn, group_id, state->user_id);
    bool allowed = role && (!admin || strcmp(role, "admin") == 0);
    if (!allowed) send_response(state, "ERROR", role ? "Only admins can do this" : "Not a group member");
    free(role);
    return allowed;
}

static void cmd_create_group(client_state_t *state, char *args) {
    if (!*args) return bad_arguments(state);
    int group_id = db_create_group(state->db_conn, args, state->user_id);
    if (group_id > 0 && db_add_group_member(state->db_conn, group_id, state->user_id)) {
        logger_write("[GROUP] User %d created group %d", state->user_id, group_id);
        send_id(state, "OK", group_id);
    } else {
        send_response(state, "ERROR", "Group not created");
    }
}

static void cmd_update_group(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    if (!require_role(state, group_id, true)) return;

    char *name = NULL, *avatar = NULL;
    parse_name_and_avatar(args, "NAME", &name, &avatar);
    char *url = avatar ? save_avatar(group_id, "group", avatar) : NULL;
    if (avatar && !url) {
        send_response(state, "ERROR", "Update failed: unsupported image");
    } else if (db_update_group_info(state->db_conn, group_id, name, url)) {
        send_response(state, "OK", "Group updated");
    } else {
        send_response(state, "ERROR", "Update failed");
    }
    free(url);
}

static void cmd_send_group(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    if (!require_role(state, group_id, false)) return;
    int reply_id = take_reply_id(&args);
    if (!*args) return bad_arguments(state);
    int message_id = db_save_group_message(state->db_conn, group_id, state->user_id, args, reply_id);
    if (message_id == 0) {
        send_response(state, "ERROR", "Message not sent");
        return;
    }
    send_id(state, "GROUP_MESSAGE_SENT", message_id);

    char note[96];
    snprintf(note, sizeof(note), "%d %s", group_id, state->login);
    notify_users(db_get_message_audience(state->db_conn, message_id, state->user_id), "GROUP_NEW_MESSAGE", note);
}

static void cmd_group_history(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    if (!require_role(state, group_id, false)) return;
    send_json(state, "GROUP_HISTORY", db_get_group_history(state->db_conn, group_id, HISTORY_LIMIT));
}

static void cmd_get_group_members(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    if (!require_role(state, group_id, false)) return;
    send_json(state, "GROUP_MEMBERS", db_get_group_members(state->db_conn, group_id));
}

static void cmd_get_group_keys(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    if (!require_role(state, group_id, false)) return;
    send_json(state, "GROUP_KEYS", db_get_group_keys(state->db_conn, group_id));
}

static void cmd_add_group_member(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    char *login = next_word(&args);
    char *sealed_key = next_word(&args);
    if (!group_id || !login || !sealed_key) return bad_arguments(state);
    if (!require_role(state, group_id, true)) return;

    int user_id = db_get_user_id(state->db_conn, login);
    if (user_id == 0 || !db_add_group_member_with_key(state->db_conn, group_id, user_id, sealed_key)) {
        send_response(state, "ERROR", "Failed to add member");
        return;
    }
    logger_write("[GROUP] Admin %d added user %d to group %d", state->user_id, user_id, group_id);
    send_response(state, "OK", "Member added");

    char id[16];
    snprintf(id, sizeof(id), "%d", group_id);
    notify_user_if_online(user_id, "GROUP_KEY_UPDATED", id);
    notify_user_if_online(user_id, "NEW_CHAT", "");
}

static void remove_member(client_state_t *state, int group_id, int user_id) {
    if (!db_remove_group_member(state->db_conn, group_id, user_id)) {
        send_response(state, "ERROR", "Failed to remove member");
        return;
    }
    logger_write("[GROUP] User %d removed user %d from group %d", state->user_id, user_id, group_id);
    send_response(state, "OK", "Member removed");
    notify_user_if_online(user_id, "NEW_CHAT", "");
}

static void cmd_remove_group_member(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    int user_id = db_get_user_id(state->db_conn, next_word(&args));
    if (!group_id || !user_id) return bad_arguments(state);
    if (user_id != state->user_id && !require_role(state, group_id, true)) return;
    remove_member(state, group_id, user_id);
}

static void cmd_leave_group(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    if (!group_id) return bad_arguments(state);
    remove_member(state, group_id, state->user_id);
}

/* ---------- Таблица команд ---------- */

typedef struct {
    const char *name;
    void (*handler)(client_state_t *state, char *args);
    bool needs_login;
} command_t;

static const command_t commands[] = {
    {"REGISTER",            cmd_register,            false},
    {"LOGIN",               cmd_login,               false},
    {"EXIT",                cmd_exit,                false},
    {"GET_PROFILE",         cmd_get_profile,         true},
    {"UPDATE_PROFILE",      cmd_update_profile,      true},
    {"SEARCH_USERS",        cmd_search_users,        true},
    {"UPDATE_PUBLIC_KEY",   cmd_update_public_key,   true},
    {"GET_PUBLIC_KEY",      cmd_get_public_key,      true},
    {"GET_CHATS",           cmd_get_chats,           true},
    {"SEND",                cmd_send,                true},
    {"HISTORY",             cmd_history,             true},
    {"EDIT_MESSAGE",        cmd_edit_message,        true},
    {"DELETE_MESSAGE",      cmd_delete_message,      true},
    {"REACT",               cmd_react,               true},
    {"CREATE_GROUP",        cmd_create_group,        true},
    {"UPDATE_GROUP",        cmd_update_group,        true},
    {"SEND_GROUP",          cmd_send_group,          true},
    {"GROUP_HISTORY",       cmd_group_history,       true},
    {"GET_GROUP_MEMBERS",   cmd_get_group_members,   true},
    {"GET_GROUP_KEYS",      cmd_get_group_keys,      true},
    {"ADD_GROUP_MEMBER",    cmd_add_group_member,    true},
    {"REMOVE_GROUP_MEMBER", cmd_remove_group_member, true},
    {"LEAVE_GROUP",         cmd_leave_group,         true},
};

void process_command(client_state_t *state, char *cmd) {
    size_t len = strlen(cmd);
    while (len > 0 && isspace((unsigned char)cmd[len - 1])) cmd[--len] = '\0';

    char *name = next_word(&cmd);
    if (!name) return;

    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        if (strcasecmp(name, commands[i].name) != 0) continue;
        if (commands[i].needs_login && state->user_id == 0) {
            send_response(state, "ERROR", "Not authenticated");
        } else {
            commands[i].handler(state, cmd);
        }
        return;
    }
    send_response(state, "ERROR", "Unknown command");
}

/*
 * Обработчик для обычных TCP-подключений (не WebSocket).
 * Вызывается из пула потоков, работает синхронно с блокирующим чтением.
 */
void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg; // Извлекаем дескриптор клиентского сокета из аргумента потока
    client_state_t state; 
    
    memset(&state, 0, sizeof(state)); // Обнуляем всю структуру state (инициализация нулями)
    state.fd = client_fd; // Сохраняем дескриптор сокета в структуру клиента
    pthread_mutex_init(&state.write_lock, NULL);
    
    // Создаём отдельное подключение к БД для этого клиента
    state.db_conn = db_connect(config.db_conninfo);
    if (!state.db_conn) { 
        close(client_fd); 
        return NULL; 
    }
    
    send_response(&state, "WELCOME", "Messenger Server v1.0"); //Отправляем клиенту приветственное сообщение
    char buffer[4096];  // Буфер для приёма данных от клиента (максимум 4095 байт + '\0')
    ssize_t n;  // Количество реально принятых байт
    
    // Основной цикл: читаем строки из сокета
    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) { // Читаем данные из сокета до 4095 байт
        buffer[n] = '\0'; // Добавляем терминальный ноль в конец принятых данных
        // В протоколе команды заканчиваются \r\n, обрезаем
        char *nl = strpbrk(buffer, "\r\n");  // Ищем первый символ перевода строки (\r или \n)
        if (nl) *nl = '\0'; // Если нашли, заменяем его на '\0' (обрезаем строку)
        process_command(&state, buffer); // Передаём команду (без \r\n) в основной обработчик команд
    }
    
    // Клиент отключился: очистка
    if (state.user_id != 0) {
        remove_active_user(state.user_id); // Удаляем его из глобального списка активных пользователей (для уведомлений)
        db_set_online(state.db_conn, state.user_id, false);
    }
    
    db_disconnect(state.db_conn); 
    close(client_fd); 
    pthread_mutex_destroy(&state.write_lock);
    return NULL;
}