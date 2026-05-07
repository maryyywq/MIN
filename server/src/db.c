// =====================================================
// db.c - работа с базой данных PostgreSQL
// =====================================================

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <crypt.h>        
#include <errno.h>
#include <time.h>
#include <arpa/inet.h> 
#include <sodium.h>     

#include "db.h"
#include "logger.h"

// Настройки bcrypt
#define BCRYPT_PREFIX "$2b$"
#define BCRYPT_COST 12

// Вспомогательная функция для логирования ошибок БД
static void log_db_error(PGconn *conn, const char *context) {
    logger_write("DB error in %s: %s", context, PQerrorMessage(conn));
}

PGconn* db_connect(const char *conninfo) {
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

bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key) {
    // Проверяем, существует ли уже такой пользователь
    const char *check_params[1] = {login};
    PGresult *check_res = PQexecParams(conn,
        "SELECT id FROM users WHERE username = $1",
        1, NULL, check_params, NULL, NULL, 0);
    
    if (PQresultStatus(check_res) == PGRES_TUPLES_OK && PQntuples(check_res) > 0) {
        PQclear(check_res);
        return false; // пользователь уже существует
    }
    PQclear(check_res);

    char *hash = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0);
    if (!hash) {
        logger_write("crypt_gensalt failed: %s", strerror(errno));
        return false;
    }
    char *hashed_password = crypt(password, hash);
    if (!hashed_password) {
        logger_write("crypt failed: %s", strerror(errno));
        return false;
    }

    PQexec(conn, "BEGIN");

    const char *params[2] = {login, hashed_password};
    PGresult *res = PQexecParams(conn,
        "INSERT INTO users (username, password_hash) VALUES ($1, $2) RETURNING id",
        2, NULL, params, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        logger_write("DB register user failed: %s", PQerrorMessage(conn));
        PQclear(res);
        PQexec(conn, "ROLLBACK");
        return false;
    }

    int user_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    if (public_key && strlen(public_key) > 0) {
        if (!db_save_public_key(conn, user_id, public_key)) {
            PQexec(conn, "ROLLBACK");
            return false;
        }
    }

    PQexec(conn, "COMMIT");
    return true;
}

int db_check_credentials(PGconn *conn, const char *login, const char *password) {
    const char *params[1] = {login};
    PGresult *res = PQexecParams(conn,
        "SELECT id, password_hash FROM users WHERE username = $1",
        1, NULL, params, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        log_db_error(conn, "db_check_credentials (SELECT)");
        PQclear(res);
        return 0;
    }

    if (PQntuples(res) == 0) {
        PQclear(res);
        return 0;
    }

    int user_id = atoi(PQgetvalue(res, 0, 0));
    char *stored_hash = PQgetvalue(res, 0, 1);

    // Сравнение с bcrypt
    char *computed_hash = crypt(password, stored_hash);
    PQclear(res);

    if (!computed_hash) {
        logger_write("crypt failed during verification");
        return 0;
    }

    if (strcmp(computed_hash, stored_hash) == 0) {
        return user_id;
    }
    return 0;
}

int db_get_user_id(PGconn *conn, const char *login) {
    const char *params[1] = {login};
    PGresult *res = PQexecParams(conn,
        "SELECT id FROM users WHERE username = $1",
        1, NULL, params, NULL, NULL, 0);

    int user_id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        user_id = atoi(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return user_id;
}

int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content) {
    // Шаг 1: получить или создать личный чат
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "SELECT get_or_create_private_chat(%d, %d)", sender_id, recipient_id);
    PGresult *res = PQexec(conn, stmt);

    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        logger_write("Failed to get/create private chat: %s", PQerrorMessage(conn));
        PQclear(res);
        return 0;
    }
    int chat_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    // Шаг 2: вставить сообщение
    char chat_id_str[16], sender_id_str[16];
    snprintf(chat_id_str, sizeof(chat_id_str), "%d", chat_id);
    snprintf(sender_id_str, sizeof(sender_id_str), "%d", sender_id);
    const char *params[3] = {chat_id_str, sender_id_str, content};

    res = PQexecParams(conn,
        "INSERT INTO messages (chat_type, chat_id, sender_id, content) "
        "VALUES ('private', $1, $2, $3) RETURNING id",
        3, NULL, params, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        logger_write("Failed to save message: %s", PQerrorMessage(conn));
        PQclear(res);
        return 0;
    }

    int message_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    // Шаг 3: добавить статус для получателя
    char mid_str[16], rid_str[16];
    snprintf(mid_str, sizeof(mid_str), "%d", message_id);
    snprintf(rid_str, sizeof(rid_str), "%d", recipient_id);
    const char *stat_params[3] = {mid_str, rid_str, "sent"};

    res = PQexecParams(conn,
        "INSERT INTO message_status (message_id, user_id, status) VALUES ($1, $2, $3)",
        3, NULL, stat_params, NULL, NULL, 0);
    PQclear(res);

    return message_id;
}

char* db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit) {
    // Получаем chat_id
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "SELECT get_or_create_private_chat(%d, %d)", user1_id, user2_id);
    PGresult *res = PQexec(conn, stmt);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res);
        return strdup("[]");
    }
    int chat_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    // Выбираем сообщения ВКЛЮЧАЯ удалённые
    char query[512];
    snprintf(query, sizeof(query),
        "SELECT json_agg(row_to_json(t)) FROM ("
        "SELECT id, sender_id, content, sent_at, edited_at, deleted, "
        "reply_to_id, forwarded_from_id, thread_root_id "
        "FROM messages WHERE chat_type = 'private' AND chat_id = %d "
        "ORDER BY sent_at DESC LIMIT %d"
        ") t", chat_id, limit);

    res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        logger_write("Failed to get history: %s", PQerrorMessage(conn));
        PQclear(res);
        return strdup("[]");
    }

    char *result;
    if (PQntuples(res) > 0 && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("[]");
    }
    PQclear(res);
    return result;
}

void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details) {
    char user_str[16] = "NULL";
    char ip_literal[INET_ADDRSTRLEN+3] = "NULL";
    char details_literal[512] = "NULL";

    if (user_id > 0) snprintf(user_str, sizeof(user_str), "%d", user_id);
    if (ip) snprintf(ip_literal, sizeof(ip_literal), "'%s'", ip);
    if (details) snprintf(details_literal, sizeof(details_literal), "'\"%s\"'", details);

    char query[1024];
    snprintf(query, sizeof(query),
        "INSERT INTO audit_log (event_type, user_id, ip_address, details) "
        "VALUES ('%s', %s, %s, %s)",
        event_type,
        user_id > 0 ? user_str : "NULL",
        ip ? ip_literal : "NULL",
        details ? details_literal : "NULL");

    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        logger_write("Failed to log event: %s", PQerrorMessage(conn));
    }
    PQclear(res);
}

char* db_search_users(PGconn *conn, const char *query, int exclude_user_id) {
    // Экранируем спецсимволы для LIKE
    char escaped_query[256];
    const char *src = query;
    char *dst = escaped_query;
    while (*src && (dst - escaped_query) < (int)sizeof(escaped_query) - 3) {
        if (*src == '%' || *src == '_' || *src == '\\') {
            *dst++ = '\\';
        }
        *dst++ = *src++;
    }
    *dst = '\0';

    char stmt[1024];
    // Используем COALESCE для замены NULL на пустую строку
    snprintf(stmt, sizeof(stmt),
        "SELECT json_agg(row_to_json(t)) FROM ("
        "SELECT id, username, COALESCE(display_name, username) as display_name, status, avatar_url "
        "FROM users "
        "WHERE (username ILIKE '%%%s%%' OR COALESCE(display_name, '') ILIKE '%%%s%%') "
        "AND id != %d "
        "LIMIT 20"
        ") t", escaped_query, escaped_query, exclude_user_id);

    PGresult *res = PQexec(conn, stmt);
    char *result = strdup("[]");
    
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        if (PQntuples(res) > 0 && !PQgetisnull(res, 0, 0)) {
            char *json = PQgetvalue(res, 0, 0);
            if (json && strlen(json) > 0) {
                free(result);
                result = strdup(json);
            }
        }
    } else {
        logger_write("db_search_users query failed: %s", PQerrorMessage(conn));
    }
    
    PQclear(res);
    return result;
}

char* db_get_profile(PGconn *conn, int user_id) {
    char stmt[256];
    snprintf(stmt, sizeof(stmt),
        "SELECT json_build_object('display_name', display_name, 'avatar_url', avatar_url) "
        "FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    char *result = strdup("{}");
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0 && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return result;
}

bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url) {
    char stmt[4096];
    const char *params[3];
    
    // Используем параметризованный запрос, чтобы избежать проблем с кавычками в Base64
    snprintf(stmt, sizeof(stmt),
        "UPDATE users SET "
        "display_name = COALESCE($1::text, display_name), "
        "avatar_url = COALESCE($2::text, avatar_url) "
        "WHERE id = $3");
    
    params[0] = display_name ? display_name : "";
    params[1] = avatar_url ? avatar_url : "";
    char user_id_str[16];
    snprintf(user_id_str, sizeof(user_id_str), "%d", user_id);
    params[2] = user_id_str;
    
    PGresult *res = PQexecParams(conn, stmt, 3, NULL, params, NULL, NULL, 0);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) {
        logger_write("db_update_profile failed: %s", PQerrorMessage(conn));
    }
    PQclear(res);
    return ok;
}

bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password) {
    // 1. Проверить старый пароль
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "SELECT password_hash FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res);
        return false;
    }
    char *stored_hash = PQgetvalue(res, 0, 0);
    char *computed_hash = crypt(old_password, stored_hash);
    PQclear(res);
    if (!computed_hash || strcmp(computed_hash, stored_hash) != 0) {
        return false;
    }
    // 2. Сгенерировать новый хеш
    char *new_hash = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0);
    char *new_hashed = crypt(new_password, new_hash);
    snprintf(stmt, sizeof(stmt), "UPDATE users SET password_hash = '%s' WHERE id = %d", new_hashed, user_id);
    res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    PQclear(res);
    return ok;
}

bool db_save_public_key(PGconn *conn, int user_id, const char *public_key) {
    char user_id_str[16];
    snprintf(user_id_str, sizeof(user_id_str), "%d", user_id);
    const char *params[2] = {user_id_str, public_key};

    PGresult *res = PQexecParams(conn,
        "INSERT INTO user_keys (user_id, public_key) VALUES ($1, $2) "
        "ON CONFLICT (user_id) DO UPDATE SET public_key = $2, updated_at = NOW()",
        2, NULL, params, NULL, NULL, 0);

    bool success = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!success) log_db_error(conn, "db_save_public_key");
    PQclear(res);
    return success;
}

char* db_get_public_key(PGconn *conn, int user_id) {
    char query[128];
    snprintf(query, sizeof(query), "SELECT public_key FROM user_keys WHERE user_id = %d", user_id);
    PGresult *res = PQexec(conn, query);

    char *key = NULL;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        key = strdup(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return key;
}

bool db_update_public_key(PGconn *conn, int user_id, const char *public_key) {
    return db_save_public_key(conn, user_id, public_key); // та же логика
}

char* db_get_chats(PGconn *conn, int user_id) {
    char stmt[1536];
    snprintf(stmt, sizeof(stmt),
        "SELECT json_agg(row_to_json(t)) FROM ("
        "SELECT pc.id, "
        "CASE WHEN pc.user1_id = %d THEN u2.username ELSE u1.username END AS other_username, "
        "CASE WHEN pc.user1_id = %d THEN u2.display_name ELSE u1.display_name END AS other_display_name, "
        "CASE WHEN pc.user1_id = %d THEN u2.avatar_url ELSE u1.avatar_url END AS other_avatar_url, "
        "CASE WHEN pc.user1_id = %d THEN u2.status ELSE u1.status END AS other_status, "
        "CASE WHEN pc.user1_id = %d THEN u2.last_seen ELSE u1.last_seen END AS other_last_seen, "
        "msg.id AS last_msg_id, "
        "msg.sender_id AS last_sender_id, "
        "CASE WHEN msg.deleted THEN '[Сообщение удалено]' ELSE msg.content END AS last_content, "
        "msg.sent_at AS last_sent_at, "
        "msg.edited_at AS last_edited_at, "
        "msg.deleted AS last_deleted "
        "FROM private_chats pc "
        "JOIN users u1 ON pc.user1_id = u1.id "
        "JOIN users u2 ON pc.user2_id = u2.id "
        "LEFT JOIN LATERAL ("
        "  SELECT id, sender_id, content, sent_at, edited_at, deleted "
        "  FROM messages "
        "  WHERE chat_type = 'private' AND chat_id = pc.id "
        "  ORDER BY sent_at DESC LIMIT 1"
        ") msg ON true "
        "WHERE pc.user1_id = %d OR pc.user2_id = %d"
        ") t",
        user_id, user_id, user_id, user_id, user_id, user_id, user_id);
    
    PGresult *res = PQexec(conn, stmt);
    char *result = strdup("[]");
    
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        if (PQntuples(res) > 0 && !PQgetisnull(res, 0, 0)) {
            char *json = PQgetvalue(res, 0, 0);
            if (json && strlen(json) > 0) {
                free(result);
                result = strdup(json);
            }
        }
    } else {
        logger_write("db_get_chats query failed: %s", PQerrorMessage(conn));
    }
    
    PQclear(res);
    return result;
}

int db_get_private_chat_id(PGconn *conn, int user1, int user2) {
    char stmt[256];
    int min = user1 < user2 ? user1 : user2;
    int max = user1 > user2 ? user1 : user2;
    snprintf(stmt, sizeof(stmt), "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", min, max);
    PGresult *res = PQexec(conn, stmt);
    int chat_id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        chat_id = atoi(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return chat_id;
}

// Мягкое удаление сообщения (только отправитель)
bool db_delete_message(PGconn *conn, int message_id, int sender_id) {
    char stmt[256];
    snprintf(stmt, sizeof(stmt),
        "UPDATE messages SET deleted = TRUE WHERE id = %d AND sender_id = %d", message_id, sender_id);
    PGresult *res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_delete_message");
    PQclear(res);
    return ok;
}

// Редактирование сообщения (только отправитель)
bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content) {
    const char *params[3];
    char id_str[16];
    snprintf(id_str, sizeof(id_str), "%d", message_id);
    char sid_str[16];
    snprintf(sid_str, sizeof(sid_str), "%d", sender_id);
    params[0] = id_str;
    params[1] = sid_str;
    params[2] = new_content;

    PGresult *res = PQexecParams(conn,
        "UPDATE messages SET content = $3, edited_at = NOW() WHERE id = $1 AND sender_id = $2 AND deleted = FALSE",
        3, NULL, params, NULL, NULL, 0);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_edit_message");
    PQclear(res);
    return ok;
}

int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id) {
    int min_id = user1_id < user2_id ? user1_id : user2_id;
    int max_id = user1_id > user2_id ? user1_id : user2_id;

    // Проверяем существование
    char query[256];
    snprintf(query, sizeof(query), "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", min_id, max_id);
    PGresult *res = PQexec(conn, query);
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        int chat_id = atoi(PQgetvalue(res, 0, 0));
        PQclear(res);
        return chat_id;
    }
    PQclear(res);

    // Создаём
    snprintf(query, sizeof(query), "INSERT INTO private_chats (user1_id, user2_id) VALUES (%d, %d) RETURNING id", min_id, max_id);
    res = PQexec(conn, query);
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        int chat_id = atoi(PQgetvalue(res, 0, 0));
        PQclear(res);
        return chat_id;
    }
    PQclear(res);
    return 0;
}

// Удалить сообщение (любой участник чата)
bool db_delete_message_any(PGconn *conn, int message_id) {
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "UPDATE messages SET deleted = TRUE WHERE id = %d", message_id);
    PGresult *res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_delete_message_any");
    PQclear(res);
    return ok;
}