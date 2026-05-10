// db.c - PostgreSQL Database Operations

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <crypt.h>        
#include <errno.h>
#include <time.h>
#include <arpa/inet.h> 
#include <sodium.h>     
#include <ctype.h>

#include "db.h"
#include "logger.h"

// Configuration constants for bcrypt password hashing
#define BCRYPT_PREFIX "$2b$"
#define BCRYPT_COST 12

/*
 * Logs internal database errors for debugging purposes.
 */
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

/* 
 * Registers a new user.
 * 1. Checks if the username already exists.
 * 2. Hashes the password securely.
 * 3. Inserts the user record.
 * 4. Saves their E2E public key if provided.
 * Wrapped in a transaction (BEGIN/COMMIT) to ensure data integrity.
 */
bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key) {
    const char *check_params[1] = {login};
    PGresult *check_res = PQexecParams(conn,
        "SELECT id FROM users WHERE username = $1",
        1, NULL, check_params, NULL, NULL, 0);
    
    // Check if user exists
    if (PQresultStatus(check_res) == PGRES_TUPLES_OK && PQntuples(check_res) > 0) {
        PQclear(check_res);
        return false;
    }
    PQclear(check_res);

    // Hash the password
    char *hash = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0);
    if (!hash) return false;
    char *hashed_password = crypt(password, hash);
    if (!hashed_password) return false;

    // Start transaction
    PQexec(conn, "BEGIN");
    const char *params[2] = {login, hashed_password};
    PGresult *res = PQexecParams(conn,
        "INSERT INTO users (username, password_hash) VALUES ($1, $2) RETURNING id",
        2, NULL, params, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        log_db_error(conn, "db_register_user");
        PQclear(res);
        PQexec(conn, "ROLLBACK");
        return false;
    }

    int user_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);

    // Save E2E public key if provided
    if (public_key && strlen(public_key) > 0) {
        if (!db_save_public_key(conn, user_id, public_key)) {
            PQexec(conn, "ROLLBACK");
            return false;
        }
    }

    PQexec(conn, "COMMIT");
    return true;
}

/* 
 * Validates the password using the stored bcrypt hash.
 */
int db_check_credentials(PGconn *conn, const char *login, const char *password) {
    const char *params[1] = {login};
    PGresult *res = PQexecParams(conn,
        "SELECT id, password_hash FROM users WHERE username = $1",
        1, NULL, params, NULL, NULL, 0);

    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res);
        return 0;
    }

    int user_id = atoi(PQgetvalue(res, 0, 0));
    char *stored_hash = PQgetvalue(res, 0, 1);
    
    // Compare provided password with stored hash
    char *computed_hash = crypt(password, stored_hash);
    
    int result = 0;
    if (computed_hash && strcmp(computed_hash, stored_hash) == 0) {
        result = user_id;
    }
    PQclear(res);
    return result;
}

int db_get_user_id(PGconn *conn, const char *login) {
    const char *params[1] = {login};
    PGresult *res = PQexecParams(conn, "SELECT id FROM users WHERE username = $1", 1, NULL, params, NULL, NULL, 0);
    int user_id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) user_id = atoi(PQgetvalue(res, 0, 0));
    PQclear(res);
    return user_id;
}

/*
 * Inserts a private message into the database.
 * Supports threaded replies via 'reply_to_id'.
 */
int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id) {
    const char *params[5];
    char s_id[12], cid_s[12], rt_id[12];
    int chat_id = db_create_private_chat_if_not_exists(conn, sender_id, recipient_id);

    sprintf(s_id, "%d", sender_id);
    sprintf(cid_s, "%d", chat_id);
    params[0] = s_id;
    params[1] = content;
    params[2] = "private";
    params[3] = cid_s;
    
    if (reply_to_id > 0) {
        sprintf(rt_id, "%d", reply_to_id);
        params[4] = rt_id;
    } else {
        params[4] = NULL;
    }

    PGresult *res = PQexecParams(conn,
        "INSERT INTO messages (sender_id, content, chat_type, chat_id, reply_to_id, sent_at) "
        "VALUES ($1, $2, $3, $4, $5, NOW()) RETURNING id",
        5, NULL, params, NULL, NULL, 0);

    int id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK) id = atoi(PQgetvalue(res, 0, 0));
    else log_db_error(conn, "db_save_private_message");
    PQclear(res);
    return id;
}

/*
 * Retrieves or creates a private chat room.
 * User IDs are sorted (min, max) to ensure uniqueness constraint passes.
 */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id) {
    int min = user1_id < user2_id ? user1_id : user2_id;
    int max = user1_id > user2_id ? user1_id : user2_id;
    char q[256];
    snprintf(q, 256, "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", min, max);
    PGresult *res = PQexec(conn, q);
    
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        int id = atoi(PQgetvalue(res, 0, 0));
        PQclear(res);
        return id;
    }
    PQclear(res);
    
    // Create if not exists
    snprintf(q, 256, "INSERT INTO private_chats (user1_id, user2_id) VALUES (%d, %d) RETURNING id", min, max);
    res = PQexec(conn, q);
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    PQclear(res);
    return id;
}

/*
 * Retrieves private message history.
 * Formats the response as a single JSON array using Postgres 'json_agg'.
 * Removes newline characters to ensure the JSON string is valid for the protocol.
 */
char* db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit) {
    int chat_id = db_create_private_chat_if_not_exists(conn, user1_id, user2_id);
    const char *params[2];
    char cid_s[12], lim_s[12];
    sprintf(cid_s, "%d", chat_id); 
    sprintf(lim_s, "%d", limit);
    params[0] = cid_s; 
    params[1] = lim_s;

    PGresult *res = PQexecParams(conn,
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(t)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "  SELECT id, sender_id, content, sent_at, edited_at, deleted, reply_to_id, "
        "  (SELECT COALESCE(json_agg(json_build_object('emoji', r.emoji, 'user_id', r.user_id)), '[]') FROM reactions r WHERE r.message_id = messages.id) as reactions "
        "  FROM messages WHERE chat_type = 'private' AND chat_id = $1 "
        "  ORDER BY sent_at DESC LIMIT $2"
        ") t", 2, NULL, params, NULL, NULL, 0);

    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("[]");
    PQclear(res); 
    return result;
}

void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details) {
    const char *params[4];
    char uid_s[12]; sprintf(uid_s, "%d", user_id);
    params[0] = event_type;
    params[1] = user_id > 0 ? uid_s : NULL;
    params[2] = ip;
    params[3] = details;
    PGresult *res = PQexecParams(conn, "INSERT INTO audit_log (event_type, user_id, ip_address, details) VALUES ($1, $2, $3, $4)", 4, NULL, params, NULL, NULL, 0);
    PQclear(res);
}

/*
 * ILIKE allows case-insensitive search for users.
 * Returns up to 20 matched profiles in JSON format.
 */
char* db_search_users(PGconn *conn, const char *query, int exclude_user_id) {
    const char *params[2];
    char uid_s[12]; sprintf(uid_s, "%d", exclude_user_id);
    char pattern[256]; snprintf(pattern, 256, "%%%s%%", query);
    params[0] = pattern;
    params[1] = uid_s;
    
    PGresult *res = PQexecParams(conn, 
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(t)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM (SELECT id, username, COALESCE(display_name, username) as display_name, status, avatar_url FROM users WHERE (username ILIKE $1 OR display_name ILIKE $1) AND id != $2 LIMIT 20) t",
        2, NULL, params, NULL, NULL, 0);
        
    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("[]");
    PQclear(res);
    return result;
}

char* db_get_profile(PGconn *conn, int user_id) {
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "SELECT json_build_object('display_name', display_name, 'avatar_url', avatar_url)::text FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) ? strdup(PQgetvalue(res, 0, 0)) : strdup("{}");
    PQclear(res);
    return result;
}

bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url) {
    const char *params[3];
    char uid_s[12]; sprintf(uid_s, "%d", user_id);
    params[0] = display_name; params[1] = avatar_url; params[2] = uid_s;
    
    // COALESCE ensures that if a param is NULL, the existing value in the DB is preserved.
    PGresult *res = PQexecParams(conn, "UPDATE users SET display_name = COALESCE($1, display_name), avatar_url = COALESCE($2, avatar_url) WHERE id = $3", 3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_update_profile");
    PQclear(res);
    return ok;
}

bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password) {
    char stmt[256]; snprintf(stmt, 256, "SELECT password_hash FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) { PQclear(res); return false; }
    
    char *stored = PQgetvalue(res, 0, 0);
    char *comp = crypt(old_password, stored);
    
    if (!comp || strcmp(comp, stored) != 0) { PQclear(res); return false; }
    PQclear(res);
    
    char *salt = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0);
    char *new_h = crypt(new_password, salt);
    snprintf(stmt, 256, "UPDATE users SET password_hash = '%s' WHERE id = %d", new_h, user_id);
    
    res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    PQclear(res);
    return ok;
}

/* Saves E2E Public Key (ON CONFLICT DO UPDATE handles users uploading new keys) */
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key) {
    const char *params[2];
    char uid_s[12]; sprintf(uid_s, "%d", user_id);
    params[0] = uid_s; params[1] = public_key;
    
    PGresult *res = PQexecParams(conn, "INSERT INTO user_keys (user_id, public_key) VALUES ($1, $2) ON CONFLICT (user_id) DO UPDATE SET public_key = $2, updated_at = NOW()", 2, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_save_public_key");
    PQclear(res);
    return ok;
}

char* db_get_public_key(PGconn *conn, int user_id) {
    char query[128]; snprintf(query, 128, "SELECT public_key FROM user_keys WHERE user_id = %d", user_id);
    PGresult *res = PQexec(conn, query);
    char *key = (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) ? strdup(PQgetvalue(res, 0, 0)) : NULL;
    PQclear(res);
    return key;
}

bool db_update_public_key(PGconn *conn, int user_id, const char *public_key) { 
    return db_save_public_key(conn, user_id, public_key); 
}

/*
 * The most complex query: Combines private and group chats into one unified list.
 * Uses LATERAL JOIN to fetch only the very latest message for each chat room.
 */
/*
 * The most complex query: Combines private and group chats into one unified list.
 * Uses LATERAL JOIN to fetch only the very latest message for each chat room.
 * OPTIMIZED: If the last message is a file, we strip the heavy Base64 payload 
 * and only send the [E2E_META...] prefix to save network bandwidth.
 */
char* db_get_chats(PGconn *conn, int user_id) {
    char stmt[4096];
    snprintf(stmt, sizeof(stmt),
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(row_to_json(t))::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "SELECT pc.id, CASE WHEN pc.user1_id = %d THEN u2.username ELSE u1.username END AS other_username, "
        "CASE WHEN pc.user1_id = %d THEN u2.display_name ELSE u1.display_name END AS other_display_name, "
        "CASE WHEN pc.user1_id = %d THEN u2.avatar_url ELSE u1.avatar_url END AS other_avatar_url, "
        "CASE WHEN pc.user1_id = %d THEN u2.status ELSE u1.status END AS other_status, "
        "CASE WHEN pc.user1_id = %d THEN u2.last_seen ELSE u1.last_seen END AS other_last_seen, "
        "msg.id AS last_msg_id, msg.sender_id AS last_sender_id, "
        
        "CASE WHEN msg.content LIKE '[E2E_META:%%' THEN SPLIT_PART(msg.content, ']', 1) || ']' "
        "     WHEN msg.content LIKE '[E2E_FILE:%%' THEN SPLIT_PART(msg.content, ']', 1) || ']' "
        "     ELSE msg.content END AS last_content, "
        
        "msg.sent_at AS last_sent_at, msg.edited_at AS last_edited_at, msg.deleted AS last_deleted, 'private' AS chat_type "
        "FROM private_chats pc JOIN users u1 ON pc.user1_id = u1.id JOIN users u2 ON pc.user2_id = u2.id "
        "LEFT JOIN LATERAL (SELECT id, sender_id, content, sent_at, edited_at, deleted FROM messages WHERE chat_type = 'private' AND chat_id = pc.id ORDER BY sent_at DESC LIMIT 1) msg ON true "
        "WHERE pc.user1_id = %d OR pc.user2_id = %d "
        "UNION ALL "
        "SELECT gc.id, NULL AS other_username, gc.name AS other_display_name, gc.avatar_url AS other_avatar_url, 'online' AS other_status, NULL AS other_last_seen, "
        "gmsg.id AS last_msg_id, gmsg.sender_id AS last_sender_id, "
        
        "CASE WHEN gmsg.content LIKE '[E2E_META:%%' THEN SPLIT_PART(gmsg.content, ']', 1) || ']' "
        "     WHEN gmsg.content LIKE '[E2E_FILE:%%' THEN SPLIT_PART(gmsg.content, ']', 1) || ']' "
        "     ELSE gmsg.content END AS last_content, "
        
        "gmsg.sent_at AS last_sent_at, gmsg.edited_at AS last_edited_at, gmsg.deleted AS last_deleted, 'group' AS chat_type "
        "FROM group_chats gc JOIN group_members gm ON gc.id = gm.group_id AND gm.user_id = %d "
        "LEFT JOIN LATERAL (SELECT id, sender_id, content, sent_at, edited_at, deleted FROM messages WHERE chat_type = 'group' AND chat_id = gc.id ORDER BY sent_at DESC LIMIT 1) gmsg ON true "
        ") t", user_id, user_id, user_id, user_id, user_id, user_id, user_id, user_id);
        
    PGresult *res = PQexec(conn, stmt);
    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("[]");
    PQclear(res);
    return result;
}

int db_get_private_chat_id(PGconn *conn, int user1, int user2) {
    char stmt[256]; 
    int min = user1 < user2 ? user1 : user2; 
    int max = user1 > user2 ? user1 : user2;
    
    snprintf(stmt, sizeof(stmt), "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", min, max);
    PGresult *res = PQexec(conn, stmt);
    
    int chat_id = (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    PQclear(res);
    return chat_id;
}

bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content) {
    const char *params[3];
    char mid_s[12], sid_s[12]; 
    sprintf(mid_s, "%d", message_id); 
    sprintf(sid_s, "%d", sender_id);
    
    params[0] = mid_s; 
    params[1] = sid_s; 
    params[2] = new_content;
    
    PGresult *res = PQexecParams(conn, "UPDATE messages SET content = $3, edited_at = NOW() WHERE id = $1 AND sender_id = $2 AND deleted = FALSE", 3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_edit_message");
    PQclear(res);
    return ok;
}

bool db_delete_message_any(PGconn *conn, int message_id) {
    char stmt[128]; 
    snprintf(stmt, 128, "UPDATE messages SET deleted = TRUE WHERE id = %d", message_id);
    PGresult *res = PQexec(conn, stmt);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_delete_message_any");
    PQclear(res);
    return ok;
}

int db_create_group(PGconn *conn, const char *group_name, int owner_id) {
    const char *params[2];
    char oid_s[12]; sprintf(oid_s, "%d", owner_id);
    params[0] = group_name; params[1] = oid_s;
    
    PGresult *res = PQexecParams(conn, "INSERT INTO group_chats (name, owner_id) VALUES ($1, $2) RETURNING id", 2, NULL, params, NULL, NULL, 0);
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    
    if (id == 0) log_db_error(conn, "db_create_group");
    PQclear(res);
    return id;
}

bool db_add_group_member(PGconn *conn, int group_id, int user_id) {
    char q[256]; 
    snprintf(q, 256, 
        "INSERT INTO group_members (group_id, user_id, role) "
        "SELECT %d, %d, CASE WHEN owner_id = %d THEN 'admin' ELSE 'member' END "
        "FROM group_chats WHERE id = %d "
        "ON CONFLICT DO NOTHING", 
        group_id, user_id, user_id, group_id);
    
    PGresult *res = PQexec(conn, q);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_add_group_member");
    PQclear(res);
    return ok;
}

/* Used for E2EE groups: Associates a user with the group's symmetric key */
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, const char *encrypted_key) {
    if (!db_add_group_member(conn, group_id, user_id)) return false;
    
    const char *params[3];
    char gid_s[12], uid_s[12]; 
    sprintf(gid_s, "%d", group_id); 
    sprintf(uid_s, "%d", user_id);
    
    params[0] = gid_s; 
    params[1] = uid_s; 
    params[2] = encrypted_key;
    
    PGresult *res = PQexecParams(conn, "INSERT INTO group_keys (group_id, user_id, encrypted_key) VALUES ($1, $2, $3) ON CONFLICT (group_id, user_id) DO UPDATE SET encrypted_key = $3", 3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_add_group_member_with_key");
    PQclear(res);
    return ok;
}

bool db_remove_group_member(PGconn *conn, int group_id, int user_id) {
    char q[512]; 
    snprintf(q, 512, "DELETE FROM group_members WHERE group_id = %d AND user_id = %d", group_id, user_id);
    
    PGresult *res = PQexec(conn, q);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_remove_group_member");
    PQclear(res);
    return ok;
}

char* db_get_group_members(PGconn *conn, int group_id) {
    char q[512]; 
    snprintf(q, 512, "SELECT REGEXP_REPLACE(COALESCE(json_agg(user_id)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM group_members WHERE group_id = %d", group_id);
    
    PGresult *res = PQexec(conn, q);
    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("[]");
    PQclear(res);
    return result;
}

char* db_get_group_history(PGconn *conn, int group_id, int limit) {
    const char *params[2];
    char gid_s[12], lim_s[12];
    sprintf(gid_s, "%d", group_id); 
    sprintf(lim_s, "%d", limit);
    
    params[0] = gid_s; 
    params[1] = lim_s;

    PGresult *res = PQexecParams(conn,
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(t)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "  SELECT m.id, m.sender_id, m.content, "
        "         m.sent_at, m.edited_at, m.deleted, "
        "         u.username as sender_login, u.display_name as sender_name, u.avatar_url as sender_avatar, m.reply_to_id, "
        "         (SELECT COALESCE(json_agg(json_build_object('emoji', r.emoji, 'user_id', r.user_id)), '[]') FROM reactions r WHERE r.message_id = m.id) as reactions "
        "  FROM messages m JOIN users u ON m.sender_id = u.id "
        "  WHERE m.chat_type = 'group' AND m.chat_id = $1 ORDER BY m.sent_at DESC LIMIT $2"
        ") t", 2, NULL, params, NULL, NULL, 0);

    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("[]");
    PQclear(res); 
    return result;
}

int db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content, int reply_to_id) {
    const char *params[5];
    char gid_s[12], sid_s[12], rt_id[12];
    
    sprintf(gid_s, "%d", group_id); 
    sprintf(sid_s, "%d", sender_id);
    
    params[0] = gid_s; 
    params[1] = sid_s; 
    params[2] = content; 
    params[3] = "group";
    
    if (reply_to_id > 0) { 
        sprintf(rt_id, "%d", reply_to_id); 
        params[4] = rt_id; 
    } else params[4] = NULL;
    
    PGresult *res = PQexecParams(conn, "INSERT INTO messages (chat_id, sender_id, content, chat_type, reply_to_id, sent_at) VALUES ($1, $2, $3, $4, $5, NOW()) RETURNING id", 5, NULL, params, NULL, NULL, 0);
    
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    if (id == 0) log_db_error(conn, "db_save_group_message");
    PQclear(res);
    return id;
}

/* Extracts symmetric keys needed to decrypt E2E group chats */
char* db_get_group_keys(PGconn *conn, int group_id) {
    char q[512]; 
    snprintf(q, 512, "SELECT REGEXP_REPLACE(COALESCE(json_object_agg(user_id, encrypted_key)::text, '{}'), '[\\n\\r]+', ' ', 'g') FROM group_keys WHERE group_id = %d", group_id);
    
    PGresult *res = PQexec(conn, q);
    char *result = (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) ? strdup(PQgetvalue(res, 0, 0)) : strdup("{}");
    PQclear(res);
    return result;
}

bool db_update_group_info(PGconn *conn, int gid, const char *name, const char *avatar) {
    const char *params[3];
    char gid_s[12]; sprintf(gid_s, "%d", gid);
    
    params[0] = gid_s; 
    params[1] = name; 
    params[2] = avatar;
    
    PGresult *res = PQexecParams(conn, "UPDATE group_chats SET name = COALESCE($2, name), avatar_url = COALESCE($3, avatar_url) WHERE id = $1", 3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_update_group_info");
    PQclear(res);
    return ok;
}

/* 
 * Toggle a reaction logic:
 * If the reaction doesn't exist, it inserts it.
 * If the exact same user previously added the exact same emoji to this message, it removes it.
 */
bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji) {
    const char *params[3];
    char mid_s[12], uid_s[12];
    sprintf(mid_s, "%d", message_id);
    sprintf(uid_s, "%d", user_id);
    
    params[0] = mid_s; 
    params[1] = uid_s; 
    params[2] = emoji;

    // Check if the reaction already exists
    PGresult *res = PQexecParams(conn, "SELECT id FROM reactions WHERE message_id = $1 AND user_id = $2 AND emoji = $3", 3, NULL, params, NULL, NULL, 0);
    bool exists = (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0);
    PQclear(res);

    if (exists) {
        // Un-react
        res = PQexecParams(conn, "DELETE FROM reactions WHERE message_id = $1 AND user_id = $2 AND emoji = $3", 3, NULL, params, NULL, NULL, 0);
    } else {
        // React
        res = PQexecParams(conn, "INSERT INTO reactions (message_id, user_id, emoji) VALUES ($1, $2, $3)", 3, NULL, params, NULL, NULL, 0);
    }
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_toggle_reaction");
    PQclear(res);
    return ok;
}

/* Retrieves the role ('admin' or 'member') of a specific user in a group */
char* db_get_user_role_in_group(PGconn *conn, int group_id, int user_id) {
    const char *params[2];
    char gid_s[12], uid_s[12];
    sprintf(gid_s, "%d", group_id);
    sprintf(uid_s, "%d", user_id);
    params[0] = gid_s;
    params[1] = uid_s;

    PGresult *res = PQexecParams(conn, 
        "SELECT role FROM group_members WHERE group_id = $1 AND user_id = $2", 
        2, NULL, params, NULL, NULL, 0);

    char *role = NULL;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        role = strdup(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return role;
}