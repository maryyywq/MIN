#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "avatar.h"
#include "db.h"
#include "logger.h"
#include "protocol.h"
#include "ws_server.h"

#define HISTORY_LIMIT 50

/* ---------- Отправка ---------- */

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

static void notify_users(id_list_t users, const char *status, const char *message) {
    for (size_t i = 0; i < users.count; i++) ws_notify(users.ids[i], status, message);
    free(users.ids);
}

/* Сообщает остальным участникам чата, что сообщение изменилось. */
static void broadcast_message_update(client_state_t *state, int message_id) {
    char id[16];
    snprintf(id, sizeof(id), "%d", message_id);
    notify_users(db_get_message_audience(state->db_conn, message_id, state->user_id), "MESSAGE_UPDATED", id);
}

/* Участники перечитают ключи группы; администратор, увидев stale, сменит ключ. */
static void notify_group_keys(client_state_t *state, int group_id) {
    char id[16];
    snprintf(id, sizeof(id), "%d", group_id);
    notify_users(db_get_group_member_ids(state->db_conn, group_id), "GROUP_KEY_UPDATED", id);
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

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/*
 * Раскодирует %XX на месте: так в аргументах передаются пробелы и кавычки.
 * NULL, если последовательность некорректна или внутри есть управляющие символы.
 */
static char *decode_text(char *text) {
    if (!text) return NULL;
    char *out = text;
    for (const char *in = text; *in; in++) {
        char c = *in;
        if (c == '%') {
            int high = hex_digit(in[1]);
            int low = high < 0 ? -1 : hex_digit(in[2]);
            if (low < 0) return NULL;
            c = (char)(high << 4 | low);
            in += 2;
        }
        if (iscntrl((unsigned char)c)) return NULL;
        *out++ = c;
    }
    *out = '\0';
    return text;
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

/* Необязательная пара "<key> <число> " перед текстом сообщения; 0, если её нет. */
static int take_option(char **args, const char *key) {
    size_t len = strlen(key);
    if (strncmp(*args, key, len) != 0 || (*args)[len] != ' ') return 0;
    *args += len + 1;
    return next_id(args);
}

static void bad_arguments(client_state_t *state) {
    send_response(state, "ERROR", "Bad arguments");
}

/* ---------- Учётная запись ---------- */

#define MIN_PASSWORD 6
#define MAX_PASSWORD 72     /* bcrypt отбрасывает всё, что длиннее */

static bool is_valid_password(const char *password) {
    size_t len = password ? strlen(password) : 0;
    return len >= MIN_PASSWORD && len <= MAX_PASSWORD;
}

/* Двоеточие запрещено: клиент обозначает группы как "g:<id>:<name>". */
static bool is_valid_login(const char *login) {
    if (!login || strlen(login) >= sizeof(((client_state_t *)0)->login)) return false;
    for (const char *c = login; *c; c++) {
        if (iscntrl((unsigned char)*c) || strchr(":\"%", *c)) return false;
    }
    return true;
}

static void cmd_register(client_state_t *state, char *args) {
    char *login = next_word(&args);
    char *password = decode_text(next_word(&args));
    char *public_key = next_word(&args);
    if (!is_valid_login(login)) {
        send_response(state, "AUTH_ERROR", "Invalid username");
    } else if (!is_valid_password(password)) {
        send_response(state, "AUTH_ERROR", "Password must be 6 to 72 bytes long");
    } else if (!public_key) {
        send_response(state, "AUTH_ERROR", "Public key is missing");
    } else if (db_get_user_id(state->db_conn, login) > 0) {
        send_response(state, "AUTH_ERROR", "Username already exists");
    } else if (db_register_user(state->db_conn, login, password, public_key)) {
        logger_write("[AUTH] New user registered: '%s'", login);
        send_response(state, "REGISTERED", login);
    } else {
        send_response(state, "AUTH_ERROR", "Registration failed");
    }
}

/* Привязывает пользователя к соединению и отвечает "AUTH_OK <id> <token> <username>". */
static void sign_in(client_state_t *state, int user_id, const char *token) {
    connection_sign_out(state);
    char *login = db_get_username(state->db_conn, user_id);
    if (!login) return;
    state->user_id = user_id;
    snprintf(state->login, sizeof(state->login), "%s", login);
    snprintf(state->session, sizeof(state->session), "%s", token);
    free(login);
    ws_register(state);
    db_set_online(state->db_conn, user_id, true);
    logger_write("[AUTH] User %d ('%s') signed in", user_id, state->login);

    char reply[160];
    snprintf(reply, sizeof(reply), "%d %s %s", user_id, state->session, state->login);
    send_response(state, "AUTH_OK", reply);
}

static void cmd_login(client_state_t *state, char *args) {
    char *login = next_word(&args);
    char *password = decode_text(next_word(&args));
    int user_id = db_check_credentials(state->db_conn, login, password);
    char token[SESSION_TOKEN_SIZE];
    if (user_id == 0 || !db_create_session(state->db_conn, user_id, token)) {
        db_log_event(state->db_conn, "login_failed", 0, login);
        send_response(state, "AUTH_ERROR", "Invalid credentials");
        return;
    }
    db_log_event(state->db_conn, "user_login", user_id, NULL);
    sign_in(state, user_id, token);
}

static void cmd_resume(client_state_t *state, char *args) {
    char *token = next_word(&args);
    int user_id = token ? db_resume_session(state->db_conn, token) : 0;
    if (user_id == 0) {
        send_response(state, "AUTH_ERROR", "Session expired");
        return;
    }
    sign_in(state, user_id, token);
}

static void cmd_logout(client_state_t *state, char *args) {
    (void)args;
    db_delete_session(state->db_conn, state->session);
    connection_sign_out(state);
    send_response(state, "LOGGED_OUT", NULL);
}

static void cmd_change_password(client_state_t *state, char *args) {
    char *old_password = decode_text(next_word(&args));
    char *new_password = decode_text(next_word(&args));
    if (!old_password || !is_valid_password(new_password)) {
        send_response(state, "PASSWORD_ERROR", "Password must be 6 to 72 bytes long");
    } else if (!db_change_password(state->db_conn, state->user_id, old_password, new_password)) {
        send_response(state, "PASSWORD_ERROR", "Invalid credentials");
    } else {
        /* Если пароль утёк, чужие сессии не должны пережить его смену. */
        db_delete_other_sessions(state->db_conn, state->user_id, state->session);
        db_log_event(state->db_conn, "password_changed", state->user_id, NULL);
        send_response(state, "PASSWORD_CHANGED", NULL);
    }
}

static void cmd_exit(client_state_t *state, char *args) {
    (void)args;
    send_response(state, "BYE", "Goodbye");
    state->closing = true;
}

static void cmd_get_profile(client_state_t *state, char *args) {
    (void)args;
    send_json(state, "PROFILE", db_get_profile(state->db_conn, state->user_id));
}

/* Разбирает пары вида KEY "значение": имя (ключ name_key) и AVATAR. */
static void parse_name_and_avatar(char *args, const char *name_key, char **name, char **avatar) {
    char *key;
    while ((key = next_word(&args))) {
        char *value = decode_text(next_quoted(&args));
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
    char *query = decode_text(args);
    if (!query || !*query) return bad_arguments(state);
    send_json(state, "SEARCH_RESULT", db_search_users(state->db_conn, query, state->user_id));
}

static void cmd_update_public_key(client_state_t *state, char *args) {
    char *key = next_word(&args);
    if (!key) return bad_arguments(state);

    char *current = db_get_public_key(state->db_conn, state->user_id);
    bool changed = !current || strcmp(current, key) != 0;
    free(current);
    if (changed) {
        if (!db_save_public_key(state->db_conn, state->user_id, key)) {
            send_response(state, "ERROR", "Key not updated");
            return;
        }
        db_log_event(state->db_conn, "public_key_changed", state->user_id, NULL);
        id_list_t groups = db_reset_group_keys(state->db_conn, state->user_id);
        for (size_t i = 0; i < groups.count; i++) notify_group_keys(state, groups.ids[i]);
        free(groups.ids);
    }
    send_response(state, "OK", "Key updated");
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

/*
 * Клиент может пометить сообщение номером (REF): он возвращается в ответе,
 * иначе при быстрой отправке не понять, к какому сообщению относится SENT.
 */
static void send_message_result(client_state_t *state, const char *status, int message_id, int ref) {
    char reply[64];
    if (message_id > 0) snprintf(reply, sizeof(reply), "%d %d", message_id, ref);
    else snprintf(reply, sizeof(reply), "%d", ref);
    send_response(state, message_id > 0 ? status : "SEND_FAILED", reply);
}

static void cmd_send(client_state_t *state, char *args) {
    int recipient_id = db_get_user_id(state->db_conn, next_word(&args));
    int ref = take_option(&args, "REF");
    int reply_id = take_option(&args, "REPLY_TO");
    int message_id = 0;
    if (recipient_id > 0 && recipient_id != state->user_id && *args) {
        message_id = db_save_private_message(state->db_conn, state->user_id, recipient_id, args, reply_id);
    }
    send_message_result(state, "SENT", message_id, ref);
    if (message_id == 0) return;
    ws_notify(recipient_id, "NEW_MESSAGE", state->login);
}

static void cmd_history(client_state_t *state, char *args) {
    int other_id = db_get_user_id(state->db_conn, next_word(&args));
    if (other_id == 0) return bad_arguments(state);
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

static bool has_role(client_state_t *state, int group_id, bool admin) {
    char *role = db_get_user_role_in_group(state->db_conn, group_id, state->user_id);
    bool allowed = role && (!admin || strcmp(role, "admin") == 0);
    free(role);
    return allowed;
}

/* Как has_role, но при нехватке прав сам отвечает ошибкой. */
static bool require_role(client_state_t *state, int group_id, bool admin) {
    bool allowed = has_role(state, group_id, admin);
    if (!allowed) send_response(state, "ERROR", admin ? "Only group admins can do this" : "Not a group member");
    return allowed;
}

static void cmd_create_group(client_state_t *state, char *args) {
    char *name = decode_text(args);
    if (!name || !*name) return bad_arguments(state);
    int group_id = db_create_group(state->db_conn, name, state->user_id);
    if (group_id > 0 && db_add_group_member(state->db_conn, group_id, state->user_id)) {
        logger_write("[GROUP] User %d created group %d", state->user_id, group_id);
        send_id(state, "GROUP_CREATED", group_id);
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
    int ref = take_option(&args, "REF");
    int reply_id = take_option(&args, "REPLY_TO");
    int message_id = 0;
    if (*args && has_role(state, group_id, false)) {
        message_id = db_save_group_message(state->db_conn, group_id, state->user_id, args, reply_id);
    }
    send_message_result(state, "GROUP_MESSAGE_SENT", message_id, ref);
    if (message_id == 0) return;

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
    send_json(state, "GROUP_KEYS", db_get_group_keys(state->db_conn, group_id, state->user_id));
}

static void cmd_add_group_member(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    char *login = next_word(&args);
    int version = next_id(&args);
    char *sealed_key = next_word(&args);
    if (!group_id || !login || !version || !sealed_key) return bad_arguments(state);
    if (!require_role(state, group_id, true)) return;

    int user_id = db_get_user_id(state->db_conn, login);
    if (user_id == 0 || !db_add_group_member_with_key(state->db_conn, group_id, user_id, version, sealed_key)) {
        send_response(state, "ERROR", "Failed to add member");
        return;
    }
    logger_write("[GROUP] Admin %d added user %d to group %d", state->user_id, user_id, group_id);
    send_response(state, "OK", "Member added");

    char id[16];
    snprintf(id, sizeof(id), "%d", group_id);
    ws_notify(user_id, "GROUP_KEY_UPDATED", id);
    ws_notify(user_id, "NEW_CHAT", "");
}

/* ROTATE_GROUP_KEY <группа> <версия> <логин> <ключ> [<логин> <ключ> ...] */
static void cmd_rotate_group_key(client_state_t *state, char *args) {
    int group_id = next_id(&args);
    int version = next_id(&args);
    if (!group_id || !version) return bad_arguments(state);
    if (!require_role(state, group_id, true)) return;

    sealed_key_t *keys = NULL;
    size_t count = 0, cap = 0;
    bool ok = true;
    char *login;
    while (ok && (login = next_word(&args))) {
        if (count == cap) {
            cap = cap ? cap * 2 : 16;
            sealed_key_t *grown = realloc(keys, cap * sizeof(*keys));
            if (!grown) break;
            keys = grown;
        }
        keys[count].user_id = db_get_user_id(state->db_conn, login);
        keys[count].key = next_word(&args);
        ok = keys[count].user_id > 0 && keys[count].key;
        count++;
    }
    ok = ok && count > 0 && db_rotate_group_key(state->db_conn, group_id, version, keys, count);
    free(keys);
    if (!ok) {
        send_response(state, "ERROR", "Group key not rotated");
        return;
    }
    logger_write("[GROUP] Admin %d rotated the key of group %d to version %d", state->user_id, group_id, version);
    send_response(state, "OK", "Group key rotated");
    notify_group_keys(state, group_id);
}

static void remove_member(client_state_t *state, int group_id, int user_id) {
    if (!db_remove_group_member(state->db_conn, group_id, user_id)) {
        send_response(state, "ERROR", "Failed to remove member");
        return;
    }
    logger_write("[GROUP] User %d removed user %d from group %d", state->user_id, user_id, group_id);
    send_response(state, "OK", "Member removed");
    ws_notify(user_id, "NEW_CHAT", "");
    notify_group_keys(state, group_id);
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
    {"RESUME",              cmd_resume,              false},
    {"LOGOUT",              cmd_logout,              true},
    {"CHANGE_PASSWORD",     cmd_change_password,     true},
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
    {"ROTATE_GROUP_KEY",    cmd_rotate_group_key,    true},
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
