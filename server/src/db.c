#include <crypt.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"
#include "logger.h"

#define BCRYPT_PREFIX "$2b$"
#define BCRYPT_COST 12
#define SESSION_LIFETIME "INTERVAL '30 days'"

/* Ответы протокола разделяются '\n', а json_agg вставляет переводы строк между элементами. */
#define ONE_LINE_JSON(expr) "REGEXP_REPLACE((" expr ")::text, '[\\n\\r]+', ' ', 'g')"

/* ---------- Вспомогательные функции ---------- */

typedef struct { char s[12]; } int_text_t;

static const char *int_text(int_text_t *buf, int value) {
    snprintf(buf->s, sizeof(buf->s), "%d", value);
    return buf->s;
}

/* Выполняет параметризованный запрос; ошибку пишет в лог. Результат освобождает вызывающий. */
static PGresult *run_query(PGconn *conn, const char *context, const char *sql,
                           int count, const char *const *params) {
    PGresult *res = PQexecParams(conn, sql, count, NULL, params, NULL, NULL, 0);
    ExecStatusType status = PQresultStatus(res);
    if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
        logger_write("DB error in %s: %s", context, PQerrorMessage(conn));
    }
    return res;
}

/* Для запросов без результата. Возвращает число затронутых строк или -1 при ошибке. */
static int run_command(PGconn *conn, const char *context, const char *sql,
                       int count, const char *const *params) {
    PGresult *res = run_query(conn, context, sql, count, params);
    int affected = PQresultStatus(res) == PGRES_COMMAND_OK ? atoi(PQcmdTuples(res)) : -1;
    PQclear(res);
    return affected;
}

/* Возвращает копию первого поля первой строки либо копию fallback (NULL, если fallback == NULL). */
static char *fetch_text(PGconn *conn, const char *context, const char *sql,
                        int count, const char *const *params, const char *fallback) {
    PGresult *res = run_query(conn, context, sql, count, params);
    const char *value = fallback;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0 && !PQgetisnull(res, 0, 0)) {
        value = PQgetvalue(res, 0, 0);
    }
    char *copy = value ? strdup(value) : NULL;
    PQclear(res);
    return copy;
}

/* Как fetch_text, но для целых чисел; 0, если строк нет. */
static int fetch_int(PGconn *conn, const char *context, const char *sql,
                     int count, const char *const *params) {
    char *text = fetch_text(conn, context, sql, count, params, "0");
    int value = text ? atoi(text) : 0;
    free(text);
    return value;
}

static id_list_t fetch_ids(PGconn *conn, const char *context, const char *sql,
                           int count, const char *const *params) {
    PGresult *res = run_query(conn, context, sql, count, params);
    id_list_t list = {0};
    int rows = PQntuples(res);
    if (rows > 0 && (list.ids = malloc(rows * sizeof(int)))) {
        list.count = rows;
        for (int i = 0; i < rows; i++) list.ids[i] = atoi(PQgetvalue(res, i, 0));
    }
    PQclear(res);
    return list;
}

static bool run_simple(PGconn *conn, const char *sql) {
    return run_command(conn, sql, sql, 0, NULL) >= 0;
}

/* ---------- Соединение ---------- */

PGconn *db_connect(const char *conninfo) {
    PGconn *conn = PQconnectdb(conninfo);
    if (PQstatus(conn) != CONNECTION_OK) {
        logger_write("DB connection failed: %s", PQerrorMessage(conn));
        PQfinish(conn);
        return NULL;
    }
    return conn;
}

void db_disconnect(PGconn *conn) {
    if (conn) PQfinish(conn);
}

/* ---------- Пользователи и пароли ---------- */

/*
 * crypt() хранит результат в общем статическом буфере, а команды выполняются в нескольких потоках,
 * поэтому нужна crypt_r(). Структура crypt_data занимает 32 КБ, держим её в куче.
 */
static char *bcrypt(const char *password, const char *setting) {
    struct crypt_data *data = calloc(1, sizeof(*data));
    if (!data) return NULL;
    char *hash = crypt_r(password, setting, data);
    char *copy = hash && hash[0] != '*' ? strdup(hash) : NULL;
    free(data);
    return copy;
}

static char *hash_password(const char *password) {
    char salt[CRYPT_GENSALT_OUTPUT_SIZE];
    if (!crypt_gensalt_rn(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0, salt, sizeof(salt))) return NULL;
    return bcrypt(password, salt);
}

static bool password_matches(const char *password, const char *stored_hash) {
    char *hash = bcrypt(password, stored_hash);
    bool ok = hash && strcmp(hash, stored_hash) == 0;
    free(hash);
    return ok;
}

bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key) {
    if (db_get_user_id(conn, login) > 0) return false;

    char *hash = hash_password(password);
    if (!hash) return false;

    run_simple(conn, "BEGIN");
    const char *params[] = {login, hash};
    int user_id = fetch_int(conn, __func__,
        "INSERT INTO users (username, password_hash) VALUES ($1, $2) RETURNING id", 2, params);
    free(hash);

    bool ok = user_id > 0;
    if (ok && public_key && *public_key) ok = db_save_public_key(conn, user_id, public_key);
    run_simple(conn, ok ? "COMMIT" : "ROLLBACK");
    return ok;
}

int db_check_credentials(PGconn *conn, const char *login, const char *password) {
    if (!login || !password) return 0;

    const char *params[] = {login};
    PGresult *res = run_query(conn, __func__,
        "SELECT id, password_hash FROM users WHERE username = $1", 1, params);
    int user_id = 0;
    if (PQntuples(res) > 0 && password_matches(password, PQgetvalue(res, 0, 1))) {
        user_id = atoi(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return user_id;
}

bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password) {
    int_text_t uid;
    const char *id_param[] = {int_text(&uid, user_id)};
    char *stored = fetch_text(conn, __func__,
        "SELECT password_hash FROM users WHERE id = $1", 1, id_param, NULL);
    bool ok = stored && password_matches(old_password, stored);
    free(stored);
    if (!ok) return false;

    char *hash = hash_password(new_password);
    if (!hash) return false;
    const char *params[] = {hash, uid.s};
    ok = run_command(conn, __func__, "UPDATE users SET password_hash = $1 WHERE id = $2", 2, params) == 1;
    free(hash);
    return ok;
}

int db_get_user_id(PGconn *conn, const char *login) {
    if (!login) return 0;
    const char *params[] = {login};
    return fetch_int(conn, __func__, "SELECT id FROM users WHERE username = $1", 1, params);
}

char *db_get_username(PGconn *conn, int user_id) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id)};
    return fetch_text(conn, __func__, "SELECT username FROM users WHERE id = $1", 1, params, NULL);
}

char *db_search_users(PGconn *conn, const char *query, int exclude_user_id) {
    int_text_t uid;
    const char *params[] = {query, int_text(&uid, exclude_user_id)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_agg(t)") " FROM ("
        "  SELECT id, username, COALESCE(display_name, username) AS display_name, status, avatar_url"
        "  FROM users"
        /* POSITION, а не ILIKE: '%' и '_' в запросе — обычные символы */
        "  WHERE (POSITION(LOWER($1) IN LOWER(username)) > 0 OR POSITION(LOWER($1) IN LOWER(display_name)) > 0)"
        "    AND id != $2"
        "  ORDER BY username LIMIT 20"
        ") t", 2, params, "[]");
}

char *db_get_profile(PGconn *conn, int user_id) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id)};
    return fetch_text(conn, __func__,
        "SELECT json_build_object('display_name', display_name, 'avatar_url', avatar_url)::text "
        "FROM users WHERE id = $1", 1, params, "{}");
}

bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url) {
    int_text_t uid;
    const char *params[] = {display_name, avatar_url, int_text(&uid, user_id)};
    return run_command(conn, __func__,
        "UPDATE users SET display_name = COALESCE($1, display_name), "
        "avatar_url = COALESCE($2, avatar_url) WHERE id = $3", 3, params) == 1;
}

void db_set_online(PGconn *conn, int user_id, bool online) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id), online ? "online" : "offline"};
    run_command(conn, __func__, 
        "UPDATE users SET status = $2, last_seen = CASE WHEN $2 = 'offline' THEN NOW() ELSE last_seen END "
        "WHERE id = $1", 2, params);
}

void db_reset_presence(PGconn *conn) {
    run_simple(conn, "UPDATE users SET status = 'offline', last_seen = NOW() WHERE status = 'online'");
}

void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *details) {
    int_text_t uid;
    const char *params[] = {event_type, user_id > 0 ? int_text(&uid, user_id) : NULL, details};
    run_command(conn, __func__,
        "INSERT INTO audit_log (event_type, user_id, details) VALUES ($1, $2, $3)", 3, params);
}

/* ---------- Сессии ---------- */

typedef struct { char hex[crypto_generichash_BYTES * 2 + 1]; } token_hash_t;

/* В базе лежит только хеш: из дампа нельзя достать действующий токен. */
static const char *hash_token(token_hash_t *out, const char *token) {
    unsigned char hash[crypto_generichash_BYTES];
    crypto_generichash(hash, sizeof(hash), (const unsigned char *)token, strlen(token), NULL, 0);
    return sodium_bin2hex(out->hex, sizeof(out->hex), hash, sizeof(hash));
}

bool db_create_session(PGconn *conn, int user_id, char token[SESSION_TOKEN_SIZE]) {
    unsigned char random[32];
    randombytes_buf(random, sizeof(random));
    sodium_bin2base64(token, SESSION_TOKEN_SIZE, random, sizeof(random), sodium_base64_VARIANT_URLSAFE_NO_PADDING);

    run_simple(conn, "DELETE FROM sessions WHERE expires_at < NOW()");
    token_hash_t hash;
    int_text_t uid;
    const char *params[] = {hash_token(&hash, token), int_text(&uid, user_id)};
    return run_command(conn, __func__,
        "INSERT INTO sessions (token_hash, user_id, expires_at) VALUES ($1, $2, NOW() + " SESSION_LIFETIME ")",
        2, params) == 1;
}

int db_resume_session(PGconn *conn, const char *token) {
    token_hash_t hash;
    const char *params[] = {hash_token(&hash, token)};
    return fetch_int(conn, __func__,
        "UPDATE sessions SET expires_at = NOW() + " SESSION_LIFETIME " "
        "WHERE token_hash = $1 AND expires_at > NOW() RETURNING user_id", 1, params);
}

void db_delete_session(PGconn *conn, const char *token) {
    token_hash_t hash;
    const char *params[] = {hash_token(&hash, token)};
    run_command(conn, __func__, "DELETE FROM sessions WHERE token_hash = $1", 1, params);
}

void db_delete_other_sessions(PGconn *conn, int user_id, const char *token) {
    token_hash_t hash;
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id), hash_token(&hash, token)};
    run_command(conn, __func__, "DELETE FROM sessions WHERE user_id = $1 AND token_hash != $2", 2, params);
}

/* ---------- Публичные ключи ---------- */

bool db_save_public_key(PGconn *conn, int user_id, const char *public_key) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id), public_key};
    return run_command(conn, __func__,
        "INSERT INTO user_keys (user_id, public_key) VALUES ($1, $2) "
        "ON CONFLICT (user_id) DO UPDATE SET public_key = $2, updated_at = NOW()", 2, params) == 1;
}

id_list_t db_reset_group_keys(PGconn *conn, int user_id) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id)};
    run_command(conn, __func__, "DELETE FROM group_keys WHERE user_id = $1", 1, params);
    return fetch_ids(conn, __func__,
        "UPDATE group_chats SET key_stale = TRUE WHERE id IN "
        "(SELECT group_id FROM group_members WHERE user_id = $1) RETURNING id", 1, params);
}

char *db_get_public_key(PGconn *conn, int user_id) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id)};
    return fetch_text(conn, __func__, "SELECT public_key FROM user_keys WHERE user_id = $1", 1, params, NULL);
}

/* ---------- Личные чаты ---------- */

/* Пара хранится упорядоченной (user1_id < user2_id), чтобы (1,2) и (2,1) были одним чатом. */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id) {
    int_text_t a, b;
    const char *params[] = {
        int_text(&a, user1_id < user2_id ? user1_id : user2_id),
        int_text(&b, user1_id < user2_id ? user2_id : user1_id),
    };
    int id = fetch_int(conn, __func__,
        "SELECT id FROM private_chats WHERE user1_id = $1 AND user2_id = $2", 2, params);
    if (id > 0) return id;
    return fetch_int(conn, __func__,
        "INSERT INTO private_chats (user1_id, user2_id) VALUES ($1, $2) "
        "ON CONFLICT (user1_id, user2_id) DO UPDATE SET user1_id = EXCLUDED.user1_id RETURNING id", 2, params);
}

static int save_message(PGconn *conn, const char *chat_type, int chat_id, int sender_id,
                        const char *content, int reply_to_id) {
    int_text_t chat, sender, reply;
    const char *params[] = {
        chat_type, int_text(&chat, chat_id), int_text(&sender, sender_id), content,
        reply_to_id > 0 ? int_text(&reply, reply_to_id) : NULL,
    };
    return fetch_int(conn, __func__,
        "INSERT INTO messages (chat_type, chat_id, sender_id, content, reply_to_id) "
        "VALUES ($1, $2, $3, $4, "
        /* Ответить можно только на сообщение из этого же чата */
        "(SELECT id FROM messages WHERE id = $5 AND chat_type = $1 AND chat_id = $2)) RETURNING id", 5, params);
}

int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id) {
    int chat_id = db_create_private_chat_if_not_exists(conn, sender_id, recipient_id);
    return save_message(conn, "private", chat_id, sender_id, content, reply_to_id);
}

#define REACTIONS_JSON \
    "(SELECT COALESCE(json_agg(json_build_object('emoji', r.emoji, 'user_id', r.user_id)), '[]')" \
    " FROM reactions r WHERE r.message_id = m.id) AS reactions "

char *db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit) {
    int_text_t a, b, lim;
    const char *params[] = {int_text(&a, user1_id), int_text(&b, user2_id), int_text(&lim, limit)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_build_object('chat', (SELECT username FROM users WHERE id = $2::int),"
        "  'messages', COALESCE(json_agg(t), '[]'))") " FROM ("
        "  SELECT m.id, m.sender_id, m.content, m.sent_at, m.edited_at, m.deleted, m.reply_to_id, "
        REACTIONS_JSON
        "  FROM messages m WHERE m.chat_type = 'private' AND m.chat_id = ("
        "    SELECT id FROM private_chats WHERE user1_id = LEAST($1::int, $2::int) AND user2_id = GREATEST($1::int, $2::int))"
        "  ORDER BY m.sent_at DESC LIMIT $3"
        ") t", 3, params, "{}");
}

/* ---------- Действия с сообщениями ---------- */

/* Участвует ли пользователь в чате, которому принадлежит сообщение. */
bool db_can_access_message(PGconn *conn, int message_id, int user_id) {
    int_text_t mid, uid;
    const char *params[] = {int_text(&mid, message_id), int_text(&uid, user_id)};
    return fetch_int(conn, __func__,
        "SELECT 1 FROM messages m WHERE m.id = $1 AND NOT m.deleted AND ("
        "  (m.chat_type = 'private' AND EXISTS (SELECT 1 FROM private_chats pc"
        "     WHERE pc.id = m.chat_id AND $2 IN (pc.user1_id, pc.user2_id)))"
        "  OR (m.chat_type = 'group' AND EXISTS (SELECT 1 FROM group_members gm"
        "     WHERE gm.group_id = m.chat_id AND gm.user_id = $2)))", 2, params) == 1;
}

id_list_t db_get_message_audience(PGconn *conn, int message_id, int exclude_user_id) {
    int_text_t mid, uid;
    const char *params[] = {int_text(&mid, message_id), int_text(&uid, exclude_user_id)};
    return fetch_ids(conn, __func__,
        "SELECT u.id FROM messages m JOIN users u ON u.id != $2 WHERE m.id = $1 AND ("
        "  (m.chat_type = 'private' AND EXISTS (SELECT 1 FROM private_chats pc"
        "     WHERE pc.id = m.chat_id AND u.id IN (pc.user1_id, pc.user2_id)))"
        "  OR (m.chat_type = 'group' AND EXISTS (SELECT 1 FROM group_members gm"
        "     WHERE gm.group_id = m.chat_id AND gm.user_id = u.id)))", 2, params);
}

bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content) {
    int_text_t mid, sid;
    const char *params[] = {int_text(&mid, message_id), int_text(&sid, sender_id), new_content};
    return run_command(conn, __func__,
        "UPDATE messages SET content = $3, edited_at = NOW() "
        "WHERE id = $1 AND sender_id = $2 AND deleted = FALSE", 3, params) == 1;
}

/* Строка остаётся ради ответов на сообщение, но содержимое стирается. */
bool db_delete_message(PGconn *conn, int message_id, int sender_id) {
    int_text_t mid, sid;
    const char *params[] = {int_text(&mid, message_id), int_text(&sid, sender_id)};
    return run_command(conn, __func__,
        "UPDATE messages SET deleted = TRUE, content = '' "
        "WHERE id = $1 AND sender_id = $2 AND deleted = FALSE", 2, params) == 1;
}

bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji) {
    int_text_t mid, uid;
    const char *params[] = {int_text(&mid, message_id), int_text(&uid, user_id), emoji};
    int removed = run_command(conn, __func__,
        "DELETE FROM reactions WHERE message_id = $1 AND user_id = $2 AND emoji = $3", 3, params);
    if (removed != 0) return removed > 0;
    return run_command(conn, __func__,
        "INSERT INTO reactions (message_id, user_id, emoji) VALUES ($1, $2, $3)", 3, params) == 1;
}

/* ---------- Группы ---------- */

int db_create_group(PGconn *conn, const char *group_name, int owner_id) {
    int_text_t uid;
    const char *params[] = {group_name, int_text(&uid, owner_id)};
    return fetch_int(conn, __func__,
        "INSERT INTO group_chats (name, owner_id) VALUES ($1, $2) RETURNING id", 2, params);
}

/* Владелец группы получает роль admin, остальные — member. */
bool db_add_group_member(PGconn *conn, int group_id, int user_id) {
    int_text_t gid, uid;
    const char *params[] = {int_text(&gid, group_id), int_text(&uid, user_id)};
    return run_command(conn, __func__,
        "INSERT INTO group_members (group_id, user_id, role) "
        "SELECT id, $2::int, CASE WHEN owner_id = $2::int THEN 'admin' ELSE 'member' END "
        "FROM group_chats WHERE id = $1 ON CONFLICT DO NOTHING", 2, params) >= 0;
}

static bool save_group_key(PGconn *conn, int group_id, int user_id, int version, const char *sealed_key) {
    int_text_t gid, uid, ver;
    const char *params[] = {int_text(&gid, group_id), int_text(&uid, user_id), int_text(&ver, version), sealed_key};
    return run_command(conn, __func__,
        "INSERT INTO group_keys (group_id, user_id, key_version, encrypted_key) "
        "SELECT group_id, user_id, $3::int, $4 FROM group_members WHERE group_id = $1 AND user_id = $2 "
        "ON CONFLICT (group_id, user_id, key_version) DO UPDATE SET encrypted_key = $4", 4, params) == 1;
}

bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, int version, const char *sealed_key) {
    int_text_t gid, ver;
    const char *params[] = {int_text(&gid, group_id), int_text(&ver, version)};
    run_simple(conn, "BEGIN");
    /* Условие не даёт раздать ключ, который другой администратор уже успел сменить. */
    bool ok = run_command(conn, __func__,
            "UPDATE group_chats SET key_version = $2::int "
            "WHERE id = $1 AND (key_version = $2::int OR (key_version = 0 AND $2::int = 1))", 2, params) == 1
        && db_add_group_member(conn, group_id, user_id)
        && save_group_key(conn, group_id, user_id, version, sealed_key);
    run_simple(conn, ok ? "COMMIT" : "ROLLBACK");
    return ok;
}

bool db_rotate_group_key(PGconn *conn, int group_id, int version, const sealed_key_t *keys, size_t count) {
    int_text_t gid, ver, total;
    const char *params[] = {int_text(&gid, group_id), int_text(&ver, version), int_text(&total, (int)count)};
    run_simple(conn, "BEGIN");
    bool ok = run_command(conn, __func__,
        "UPDATE group_chats SET key_version = $2::int, key_stale = FALSE "
        "WHERE id = $1 AND key_version = $2::int - 1 "
        "AND (SELECT COUNT(*) FROM group_members WHERE group_id = $1) = $3::int", 3, params) == 1;
    for (size_t i = 0; ok && i < count; i++) {
        ok = save_group_key(conn, group_id, keys[i].user_id, version, keys[i].key);
    }
    /* Повторы в списке перезаписали бы друг друга: проверяем, что ключ получил каждый участник. */
    ok = ok && fetch_int(conn, __func__,
        "SELECT 1 WHERE (SELECT COUNT(*) FROM group_keys WHERE group_id = $1 AND key_version = $2) = $3::int",
        3, params) == 1;
    run_simple(conn, ok ? "COMMIT" : "ROLLBACK");
    return ok;
}

bool db_remove_group_member(PGconn *conn, int group_id, int user_id) {
    int_text_t gid, uid;
    const char *params[] = {int_text(&gid, group_id), int_text(&uid, user_id)};
    run_simple(conn, "BEGIN");
    bool ok = run_command(conn, __func__,
            "DELETE FROM group_members WHERE group_id = $1 AND user_id = $2", 2, params) == 1
        && run_command(conn, __func__,
            "DELETE FROM group_keys WHERE group_id = $1 AND user_id = $2", 2, params) >= 0
        && run_command(conn, __func__,
            "UPDATE group_chats SET key_stale = TRUE WHERE id = $1", 1, params) == 1
        /* Без администратора некому сменить ключ: передаём роль самому давнему участнику. */
        && run_command(conn, __func__,
            "UPDATE group_members SET role = 'admin' WHERE group_id = $1 AND user_id = ("
            "  SELECT user_id FROM group_members WHERE group_id = $1 ORDER BY joined_at, user_id LIMIT 1)"
            " AND NOT EXISTS (SELECT 1 FROM group_members WHERE group_id = $1 AND role = 'admin')", 1, params) >= 0
        /* Группа без участников никому не доступна. */
        && run_command(conn, __func__,
            "DELETE FROM messages WHERE chat_type = 'group' AND chat_id = $1"
            " AND NOT EXISTS (SELECT 1 FROM group_members WHERE group_id = $1)", 1, params) >= 0
        && run_command(conn, __func__,
            "DELETE FROM group_chats WHERE id = $1"
            " AND NOT EXISTS (SELECT 1 FROM group_members WHERE group_id = $1)", 1, params) >= 0;
    run_simple(conn, ok ? "COMMIT" : "ROLLBACK");
    return ok;
}

id_list_t db_get_group_member_ids(PGconn *conn, int group_id) {
    int_text_t gid;
    const char *params[] = {int_text(&gid, group_id)};
    return fetch_ids(conn, __func__, "SELECT user_id FROM group_members WHERE group_id = $1", 1, params);
}

char *db_get_group_members(PGconn *conn, int group_id) {
    int_text_t gid;
    const char *params[] = {int_text(&gid, group_id)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_build_object('group_id', $1::int, 'members', COALESCE(json_agg(t), '[]'))") " FROM ("
        "  SELECT u.id, u.username, u.display_name, u.avatar_url, gm.role"
        "  FROM group_members gm JOIN users u ON gm.user_id = u.id"
        "  WHERE gm.group_id = $1 ORDER BY gm.joined_at"
        ") t", 1, params, "{}");
}

char *db_get_user_role_in_group(PGconn *conn, int group_id, int user_id) {
    int_text_t gid, uid;
    const char *params[] = {int_text(&gid, group_id), int_text(&uid, user_id)};
    return fetch_text(conn, __func__,
        "SELECT role FROM group_members WHERE group_id = $1 AND user_id = $2", 2, params, NULL);
}

bool db_update_group_info(PGconn *conn, int group_id, const char *name, const char *avatar) {
    int_text_t gid;
    const char *params[] = {int_text(&gid, group_id), name, avatar};
    return run_command(conn, __func__,
        "UPDATE group_chats SET name = COALESCE($2, name), avatar_url = COALESCE($3, avatar_url) "
        "WHERE id = $1", 3, params) == 1;
}

int db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content, int reply_to_id) {
    return save_message(conn, "group", group_id, sender_id, content, reply_to_id);
}

char *db_get_group_history(PGconn *conn, int group_id, int limit) {
    int_text_t gid, lim;
    const char *params[] = {int_text(&gid, group_id), int_text(&lim, limit)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_build_object('group_id', $1::int, 'messages', COALESCE(json_agg(t), '[]'))") " FROM ("
        "  SELECT m.id, m.sender_id, m.content, m.sent_at, m.edited_at, m.deleted, m.reply_to_id,"
        "    u.username AS sender_login, u.display_name AS sender_name, u.avatar_url AS sender_avatar, "
        REACTIONS_JSON
        "  FROM messages m JOIN users u ON m.sender_id = u.id"
        "  WHERE m.chat_type = 'group' AND m.chat_id = $1"
        "  ORDER BY m.sent_at DESC LIMIT $2"
        ") t", 2, params, "{}");
}

char *db_get_group_keys(PGconn *conn, int group_id, int user_id) {
    int_text_t gid, uid;
    const char *params[] = {int_text(&gid, group_id), int_text(&uid, user_id)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_build_object("
        "  'group_id', gc.id, 'version', gc.key_version, 'stale', gc.key_stale, 'role', gm.role,"
        "  'keys', (SELECT COALESCE(json_object_agg(key_version, encrypted_key), '{}') FROM group_keys gk"
        "           WHERE gk.group_id = gc.id AND gk.user_id = gm.user_id))") " "
        "FROM group_chats gc JOIN group_members gm ON gm.group_id = gc.id AND gm.user_id = $2 "
        "WHERE gc.id = $1", 2, params, "{}");
}

/* ---------- Список чатов ---------- */

/* Тело файла в списке чатов не нужно: оставляем только заголовок [E2E_META:...]. */
#define LAST_CONTENT \
    "CASE WHEN msg.content LIKE '[E2E_META:%' THEN SPLIT_PART(msg.content, ']', 1) || ']'" \
    " ELSE msg.content END AS last_content, "

#define LAST_MESSAGE_JOIN(type, chat) \
    "LEFT JOIN LATERAL (" \
    "  SELECT id, sender_id, content, sent_at, edited_at, deleted FROM messages" \
    "  WHERE chat_type = '" type "' AND chat_id = " chat " ORDER BY sent_at DESC LIMIT 1" \
    ") msg ON true "

#define LAST_MESSAGE_COLUMNS \
    "msg.id AS last_msg_id, msg.sender_id AS last_sender_id, " LAST_CONTENT \
    "msg.sent_at AS last_sent_at, msg.edited_at AS last_edited_at, msg.deleted AS last_deleted, "

char *db_get_chats(PGconn *conn, int user_id) {
    int_text_t uid;
    const char *params[] = {int_text(&uid, user_id)};
    return fetch_text(conn, __func__,
        "SELECT " ONE_LINE_JSON("json_agg(t)") " FROM ("
        "SELECT pc.id, u.username AS other_username, u.display_name AS other_display_name,"
        "  u.avatar_url AS other_avatar_url, u.status AS other_status, u.last_seen AS other_last_seen, "
        LAST_MESSAGE_COLUMNS "'private' AS chat_type "
        "FROM private_chats pc "
        "JOIN users u ON u.id = CASE WHEN pc.user1_id = $1 THEN pc.user2_id ELSE pc.user1_id END "
        LAST_MESSAGE_JOIN("private", "pc.id")
        "WHERE pc.user1_id = $1 OR pc.user2_id = $1 "
        "UNION ALL "
        "SELECT gc.id, NULL, gc.name, gc.avatar_url, NULL, NULL, "
        LAST_MESSAGE_COLUMNS "'group' "
        "FROM group_chats gc "
        "JOIN group_members gm ON gc.id = gm.group_id AND gm.user_id = $1 "
        LAST_MESSAGE_JOIN("group", "gc.id")
        ") t", 1, params, "[]");
}
