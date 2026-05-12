// db.c - PostgreSQL Database Operations
// Файл реализует все функции для работы с базой данных PostgreSQL:
// подключение, регистрация, аутентификация, личные и групповые чаты,
// сообщения, редактирование, удаление, реакции, E2E-ключи и т.д.

// Подключение стандартных заголовочных файлов
#include <stdio.h>      
#include <stdlib.h>     
#include <string.h>    
#include <crypt.h>    
#include <errno.h>     
#include <time.h>       
#include <arpa/inet.h>  
#include <sodium.h>     
#include <ctype.h>      


#include "db.h"         // объявления всех функций модуля и структур
#include "logger.h"     // для записи логов через logger_write()

// Константы для bcrypt-хеширования паролей
#define BCRYPT_PREFIX "$2b$"   // префикс алгоритма bcrypt (версия 2b)
#define BCRYPT_COST 12         // стоимость (фактор работы) — 2^12 итераций

/*
 * Вспомогательная функция для логирования ошибок базы данных.
 * Принимает соединение PGconn и строку контекста (например, имя функции).
 * Извлекает сообщение об ошибке через PQerrorMessage(conn) и пишет в лог.
 */
static void log_db_error(PGconn *conn, const char *context) {
    logger_write("DB error in %s: %s", context, PQerrorMessage(conn));
}

/*
 * Устанавливает соединение с базой данных PostgreSQL.
 * conninfo — строка параметров (например, "dbname=messenger user=postgres host=localhost").
 * Возвращает указатель на PGconn или NULL при ошибке.
 */
PGconn* db_connect(const char *conninfo) {
    // Создаём новое соединение
    PGconn *conn = PQconnectdb(conninfo);
    // Проверяем статус соединения
    if (PQstatus(conn) != CONNECTION_OK) {
        // Ошибка: пишем в лог и освобождаем ресурсы
        logger_write("DB connection failed: %s", PQerrorMessage(conn));
        PQfinish(conn);   // закрываем соединение (освобождает память)
        return NULL;
    }
    return conn;   // успех
}

/*
 * Закрывает соединение с базой данных.
 */
void db_disconnect(PGconn *conn) {
    if (conn) PQfinish(conn);
}

/*
 * Регистрация нового пользователя.
 * 1. Проверяет, не занят ли логин.
 * 2. Хеширует пароль с помощью bcrypt.
 * 3. Вставляет запись в таблицу users.
 * 4. Если передан публичный E2E-ключ, сохраняет его в таблицу user_keys.
 * Операция обёрнута в транзакцию (BEGIN/COMMIT) для атомарности.
 */
bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key) {
    // Шаг 1: проверяем существование пользователя
    const char *check_params[1] = {login};
    // Параметризованный запрос: $1 заменяется на login 
    PGresult *check_res = PQexecParams(conn,
        "SELECT id FROM users WHERE username = $1",
        1, NULL, check_params, NULL, NULL, 0); // количество параметров в запросе, массив типов параметров, массив значений параметров,длины параметров,формат параметров, формат результата (0 - строка, 1 - бинарный)
    
    // Если запрос вернул хотя бы одну строку — пользователь уже существует
    if (PQresultStatus(check_res) == PGRES_TUPLES_OK && PQntuples(check_res) > 0) {
        PQclear(check_res);   // освобождаем результат
        return false;         // регистрация невозможна
    }
    PQclear(check_res);       // очищаем результат (пользователь не найден)

    // Шаг 2: хеширование пароля
    // Генерируем случайную соль для bcrypt
    char *hash = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0); // доп. случайные данные для соли, размер доп. данных
    if (!hash) return false;  // ошибка генерации соли
    // Вычисляем хеш пароля с полученной солью
    char *hashed_password = crypt(password, hash);
    if (!hashed_password) return false;  // ошибка хеширования

    // Шаг 3: начинаем транзакцию
    PQexec(conn, "BEGIN");
    const char *params[2] = {login, hashed_password};
    // Вставляем пользователя и возвращаем его ID
    PGresult *res = PQexecParams(conn,
        "INSERT INTO users (username, password_hash) VALUES ($1, $2) RETURNING id",
        2, NULL, params, NULL, NULL, 0);

    // Проверяем, что вставка прошла успешно и вернула строку
    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        log_db_error(conn, "db_register_user");   // логируем ошибку
        PQclear(res);
        PQexec(conn, "ROLLBACK");                 // откатываем транзакцию
        return false;
    }

    // Извлекаем полученный user_id (первое поле первой строки)
    int user_id = atoi(PQgetvalue(res, 0, 0)); //номер строки, номер столбца
    PQclear(res);

    // Шаг 4: если передан публичный ключ — сохраняем его в той же транзакции
    if (public_key && strlen(public_key) > 0) {
        if (!db_save_public_key(conn, user_id, public_key)) {
            PQexec(conn, "ROLLBACK");   // откат при ошибке сохранения ключа
            return false;
        }
    }

    // Фиксируем транзакцию
    PQexec(conn, "COMMIT");
    return true;
}

/*
 * Проверяет учётные данные пользователя.
 * Возвращает user_id при успехе, иначе 0.
 */
int db_check_credentials(PGconn *conn, const char *login, const char *password) {
    const char *params[1] = {login};
    PGresult *res = PQexecParams(conn,
        "SELECT id, password_hash FROM users WHERE username = $1",
        1, NULL, params, NULL, NULL, 0);

    // Если нет строк или ошибка — возвращаем 0
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res);
        return 0;
    }

    int user_id = atoi(PQgetvalue(res, 0, 0));
    char *stored_hash = PQgetvalue(res, 0, 1);   // сохранённый хеш из БД

    // Сравниваем введённый пароль с сохранённым хешем
    // Функция crypt() использует соль из stored_hash
    char *computed_hash = crypt(password, stored_hash);
    
    int result = 0;
    if (computed_hash && strcmp(computed_hash, stored_hash) == 0) {
        result = user_id;   // пароль верен
    }
    PQclear(res);
    return result;
}

/*
 * Возвращает ID пользователя по его логину (или 0, если не найден).
 */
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

/*
 * Сохраняет личное сообщение в базе данных.
 * sender_id — отправитель, recipient_id — получатель, content — текст,
 * reply_to_id — ID сообщения, на которое отвечаем (0, если нет).
 * Возвращает ID созданного сообщения или 0 при ошибке.
 */
int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id) {
    // Массив параметров для запроса (максимум 5)
    const char *params[5];
    char s_id[12], cid_s[12], rt_id[12]; // id отправителя, чата, id сообщения на которое отвечают
    
    // Получаем или создаём ID приватного чата между двумя пользователями
    int chat_id = db_create_private_chat_if_not_exists(conn, sender_id, recipient_id);

    // Преобразуем числовые ID в строки для передачи как параметры
    sprintf(s_id, "%d", sender_id);
    sprintf(cid_s, "%d", chat_id);
    params[0] = s_id;
    params[1] = content;
    params[2] = "private";          // тип чата
    params[3] = cid_s;
    
    // reply_to_id может быть 0 (нет ответа) — тогда передаём NULL
    if (reply_to_id > 0) {
        sprintf(rt_id, "%d", reply_to_id);
        params[4] = rt_id;
    } else {
        params[4] = NULL;
    }

    // Вставляем сообщение, поле sent_at заполняется NOW() на стороне БД
    PGresult *res = PQexecParams(conn,
        "INSERT INTO messages (sender_id, content, chat_type, chat_id, reply_to_id, sent_at) "
        "VALUES ($1, $2, $3, $4, $5, NOW()) RETURNING id",
        5, NULL, params, NULL, NULL, 0);

    int id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        id = atoi(PQgetvalue(res, 0, 0));   // извлекаем сгенерированный ID
    } else {
        log_db_error(conn, "db_save_private_message");
    }
    PQclear(res);
    return id;
}

/*
 * Возвращает ID приватного чата между двумя пользователями.
 * Если чата ещё нет, он создаётся.
 * IDs сортируются (min, max), чтобы избежать дублирования (user1_id всегда меньше user2_id).
 */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id) {
    int min = user1_id < user2_id ? user1_id : user2_id;
    int max = user1_id > user2_id ? user1_id : user2_id;
    char q[256];
    
    // Пытаемся найти существующий чат
    snprintf(q, sizeof(q), 
        "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", 
        min, max);
    PGresult *res = PQexec(conn, q);
    
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        int id = atoi(PQgetvalue(res, 0, 0));
        PQclear(res);
        return id;
    }
    PQclear(res);
    
    // Не найден — создаём новый
    snprintf(q, sizeof(q), 
        "INSERT INTO private_chats (user1_id, user2_id) VALUES (%d, %d) RETURNING id", 
        min, max);
    res = PQexec(conn, q);
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    PQclear(res);
    return id;
}

/*
 * Возвращает историю сообщений приватного чата в формате JSON.
 * user1_id и user2_id — участники чата, limit — максимум сообщений.
 * Используется json_agg для построения массива, удаляются символы перевода строки,
 * чтобы JSON был безопасен для текстового протокола (команды разделяются \n).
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
        "  (SELECT COALESCE(json_agg(json_build_object('emoji', r.emoji, 'user_id', r.user_id)), '[]') "
        "     FROM reactions r WHERE r.message_id = messages.id) as reactions "
        "  FROM messages WHERE chat_type = 'private' AND chat_id = $1 "
        "  ORDER BY sent_at DESC LIMIT $2"
        ") t", 2, NULL, params, NULL, NULL, 0);

    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));   // копируем JSON-строку
    } else {
        result = strdup("[]");   // пустой массив при отсутствии сообщений
    }
    PQclear(res);
    return result;   // вызывающий должен освободить через free()
}

/*
 * Логирует событие в таблицу audit_log.
 * event_type — тип события (например, "LOGIN", "DELETE_MESSAGE"),
 * user_id — ID пользователя (может быть 0 для анонимных), ip — IP-адрес, details — детали.
 */
void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details) {
    const char *params[4];
    char uid_s[12];
    sprintf(uid_s, "%d", user_id);
    params[0] = event_type;
    params[1] = (user_id > 0) ? uid_s : NULL;   // NULL для неаутентифицированных
    params[2] = ip;
    params[3] = details;
    PGresult *res = PQexecParams(conn,
        "INSERT INTO audit_log (event_type, user_id, ip_address, details) VALUES ($1, $2, $3, $4)",
        4, NULL, params, NULL, NULL, 0);
    PQclear(res);   // результат не нужен, просто игнорируем
}

/*
 * Поиск пользователей по подстроке (без учёта регистра, ILIKE).
 * Возвращает JSON-массив до 20 записей, исключая exclude_user_id (текущего пользователя).
 */
char* db_search_users(PGconn *conn, const char *query, int exclude_user_id) {
    const char *params[2];
    // Буфер для хранения exclude_user_id как строки
    char uid_s[12];
    sprintf(uid_s, "%d", exclude_user_id);
    // Формируем шаблон поиска для ILIKE:
    // если query = "alex", получится "%alex%"
    // это позволяет искать совпадения по подстроке
    char pattern[256];
    snprintf(pattern, sizeof(pattern), "%%%s%%", query);
    params[0] = pattern;
    params[1] = uid_s;
    
    PGresult *res = PQexecParams(conn,
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(t)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "SELECT id, username, COALESCE(display_name, username) as display_name, status, avatar_url "
        "FROM users WHERE (username ILIKE $1 OR display_name ILIKE $1) AND id != $2 LIMIT 20"
        ") t", 2, NULL, params, NULL, NULL, 0);
        
    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("[]");
    }
    PQclear(res);
    return result;
}

/*
 * Возвращает профиль пользователя (display_name и avatar_url) в формате JSON.
 * Пример: {"display_name": "Alice", "avatar_url": "/uploads/user_1.png"}
 */
char* db_get_profile(PGconn *conn, int user_id) {
    char stmt[256];
    // используется snprintf с подстановкой числа, т.к. user_id — целое.
    snprintf(stmt, sizeof(stmt), 
        "SELECT json_build_object('display_name', display_name, 'avatar_url', avatar_url)::text "
        "FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("{}");   // пустой объект
    }
    PQclear(res);
    return result;
}

/*
 * Обновляет профиль пользователя (display_name и/или avatar_url).
 * NULL-значения игнорируются благодаря COALESCE (оставляют существующие).
 */
bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url) {
    const char *params[3];
    char uid_s[12];
    sprintf(uid_s, "%d", user_id);
    params[0] = display_name;
    params[1] = avatar_url;
    params[2] = uid_s;
    
    PGresult *res = PQexecParams(conn,
        "UPDATE users SET display_name = COALESCE($1, display_name), "
        "avatar_url = COALESCE($2, avatar_url) WHERE id = $3",
        3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_update_profile");
    PQclear(res);
    return ok;
}

/*
 * Смена пароля пользователя.
 * Сначала проверяет старый пароль, затем генерирует новый хеш и обновляет запись.
 */
bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password) {
    char stmt[256];
    snprintf(stmt, sizeof(stmt), "SELECT password_hash FROM users WHERE id = %d", user_id);
    PGresult *res = PQexec(conn, stmt);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res);
        return false;
    }
    
    char *stored = PQgetvalue(res, 0, 0);
    char *comp = crypt(old_password, stored);
    
    if (!comp || strcmp(comp, stored) != 0) {
        PQclear(res);
        return false;   // старый пароль неверен
    }
    PQclear(res);
    
    // Хешируем новый пароль
    char *salt = crypt_gensalt(BCRYPT_PREFIX, BCRYPT_COST, NULL, 0);
    char *new_h = crypt(new_password, salt);
    snprintf(stmt, sizeof(stmt), "UPDATE users SET password_hash = '%s' WHERE id = %d", new_h, user_id);
    
    res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    PQclear(res);
    return ok;
}

/*
 * Сохраняет (или обновляет) публичный E2E-ключ пользователя.
 * Использует ON CONFLICT (user_id) DO UPDATE для upsert.
 */
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key) {
    const char *params[2];
    char uid_s[12];
    sprintf(uid_s, "%d", user_id);
    params[0] = uid_s;
    params[1] = public_key;
    
    PGresult *res = PQexecParams(conn,
        "INSERT INTO user_keys (user_id, public_key) VALUES ($1, $2) "
        "ON CONFLICT (user_id) DO UPDATE SET public_key = $2, updated_at = NOW()",
        2, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_save_public_key");
    PQclear(res);
    return ok;
}

/*
 * Возвращает публичный ключ пользователя (или NULL, если не найден).
 * Использует snprintf с числом — безопасно, но лучше параметризовать.
 */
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

/*
 * Алиас для db_save_public_key — обновление публичного ключа.
 */
bool db_update_public_key(PGconn *conn, int user_id, const char *public_key) {
    return db_save_public_key(conn, user_id, public_key);
}

/*
 * получение списка всех чатов (личных и групповых) для пользователя.
 * Объединяет private_chats и group_chats через UNION.
 * Для каждого чата подзапросом LATERAL выбирается последнее сообщение.
 * Если последнее сообщение — E2E-файл или метаданные, тело обрезается до первой ']' для экономии трафика.
 */
char* db_get_chats(PGconn *conn, int user_id) {
    char stmt[4096];
    // Формируем запрос с многократной подстановкой user_id (число, безопасно)
    snprintf(stmt, sizeof(stmt),
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(row_to_json(t))::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "SELECT pc.id,"
        "  CASE WHEN pc.user1_id = %d THEN u2.username ELSE u1.username END AS other_username, "
        "  CASE WHEN pc.user1_id = %d THEN u2.display_name ELSE u1.display_name END AS other_display_name, "
        "  CASE WHEN pc.user1_id = %d THEN u2.avatar_url ELSE u1.avatar_url END AS other_avatar_url, "
        "  CASE WHEN pc.user1_id = %d THEN u2.status ELSE u1.status END AS other_status, "
        "  CASE WHEN pc.user1_id = %d THEN u2.last_seen ELSE u1.last_seen END AS other_last_seen, "
        "  msg.id AS last_msg_id, msg.sender_id AS last_sender_id, "
        "  CASE WHEN msg.content LIKE '[E2E_META:%%' THEN SPLIT_PART(msg.content, ']', 1) || ']' "
        "       WHEN msg.content LIKE '[E2E_FILE:%%' THEN SPLIT_PART(msg.content, ']', 1) || ']' "
        "       ELSE msg.content END AS last_content, "
        "  msg.sent_at AS last_sent_at, msg.edited_at AS last_edited_at, msg.deleted AS last_deleted, "
        "  'private' AS chat_type "
        "FROM private_chats pc "
        "JOIN users u1 ON pc.user1_id = u1.id "
        "JOIN users u2 ON pc.user2_id = u2.id "
        "LEFT JOIN LATERAL ("
        "  SELECT id, sender_id, content, sent_at, edited_at, deleted "
        "  FROM messages WHERE chat_type = 'private' AND chat_id = pc.id "
        "  ORDER BY sent_at DESC LIMIT 1"
        ") msg ON true "
        "WHERE pc.user1_id = %d OR pc.user2_id = %d "
        "UNION ALL "
        "SELECT gc.id, NULL AS other_username, gc.name AS other_display_name, "
        "  gc.avatar_url AS other_avatar_url, 'online' AS other_status, NULL AS other_last_seen, "
        "  gmsg.id AS last_msg_id, gmsg.sender_id AS last_sender_id, "
        "  CASE WHEN gmsg.content LIKE '[E2E_META:%%' THEN SPLIT_PART(gmsg.content, ']', 1) || ']' "
        "       WHEN gmsg.content LIKE '[E2E_FILE:%%' THEN SPLIT_PART(gmsg.content, ']', 1) || ']' "
        "       ELSE gmsg.content END AS last_content, "
        "  gmsg.sent_at AS last_sent_at, gmsg.edited_at AS last_edited_at, gmsg.deleted AS last_deleted, "
        "  'group' AS chat_type "
        "FROM group_chats gc "
        "JOIN group_members gm ON gc.id = gm.group_id AND gm.user_id = %d "
        "LEFT JOIN LATERAL ("
        "  SELECT id, sender_id, content, sent_at, edited_at, deleted "
        "  FROM messages WHERE chat_type = 'group' AND chat_id = gc.id "
        "  ORDER BY sent_at DESC LIMIT 1"
        ") gmsg ON true "
        ") t", 
        user_id, user_id, user_id, user_id, user_id,   // для private-части
        user_id, user_id, user_id);                    // для условий WHERE и group-части
        
    PGresult *res = PQexec(conn, stmt);
    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("[]");
    }
    PQclear(res);
    return result;
}

/*
 * Возвращает ID приватного чата между двумя пользователями (без создания).
 * Если чата нет — возвращает 0.
 */
int db_get_private_chat_id(PGconn *conn, int user1, int user2) {
    int min = user1 < user2 ? user1 : user2;
    int max = user1 > user2 ? user1 : user2;
    char stmt[256];
    snprintf(stmt, sizeof(stmt),
        "SELECT id FROM private_chats WHERE user1_id = %d AND user2_id = %d", min, max);
    PGresult *res = PQexec(conn, stmt);
    int chat_id = 0;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
        chat_id = atoi(PQgetvalue(res, 0, 0));
    }
    PQclear(res);
    return chat_id;
}

/*
 * Редактирует сообщение, если оно не удалено и отправитель совпадает.
 * Обновляет content и edited_at = NOW().
 */
bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content) {
    const char *params[3];
    char mid_s[12], sid_s[12];
    sprintf(mid_s, "%d", message_id);
    sprintf(sid_s, "%d", sender_id);
    params[0] = mid_s;
    params[1] = sid_s;
    params[2] = new_content;
    
    PGresult *res = PQexecParams(conn,
        "UPDATE messages SET content = $3, edited_at = NOW() "
        "WHERE id = $1 AND sender_id = $2 AND deleted = FALSE",
        3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_edit_message");
    PQclear(res);
    return ok;
}

/*
 * Удаляет сообщение (soft delete) — ставит флаг deleted = TRUE.
 * Любой аутентифицированный пользователь может удалить любое сообщение.
 * Это потенциальная уязвимость. Следует добавить проверку владельца или прав администратора.
 */
bool db_delete_message_any(PGconn *conn, int message_id) {
    char stmt[128];
    snprintf(stmt, sizeof(stmt), "UPDATE messages SET deleted = TRUE WHERE id = %d", message_id);
    PGresult *res = PQexec(conn, stmt);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_delete_message_any");
    PQclear(res);
    return ok;
}

/*
 * Создаёт новую группу.
 * group_name — название, owner_id — ID создателя (владельца).
 * Возвращает ID созданной группы или 0 при ошибке.
 */
int db_create_group(PGconn *conn, const char *group_name, int owner_id) {
    const char *params[2];
    char oid_s[12];
    sprintf(oid_s, "%d", owner_id);
    params[0] = group_name;
    params[1] = oid_s;
    
    PGresult *res = PQexecParams(conn,
        "INSERT INTO group_chats (name, owner_id) VALUES ($1, $2) RETURNING id",
        2, NULL, params, NULL, NULL, 0);
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    if (id == 0) log_db_error(conn, "db_create_group");
    PQclear(res);
    return id;
}

/*
 * Добавляет пользователя в группу.
 * При вставке определяется роль: если добавляемый пользователь совпадает с владельцем группы,
 * то role = 'admin', иначе 'member'.
 * Используется сложный INSERT ... SELECT с условием.
 * ON CONFLICT DO NOTHING — игнорировать, если уже есть.
 */
bool db_add_group_member(PGconn *conn, int group_id, int user_id) {
    char q[256];
    snprintf(q, sizeof(q),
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

/*
 * Добавляет пользователя в группу и сохраняет зашифрованный групповой ключ (для E2EE).
 * Сначала вызывает db_add_group_member, затем вставляет запись в group_keys.
 */
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, const char *encrypted_key) {
    if (!db_add_group_member(conn, group_id, user_id)) return false;
    
    const char *params[3];
    char gid_s[12], uid_s[12];
    sprintf(gid_s, "%d", group_id);
    sprintf(uid_s, "%d", user_id);
    params[0] = gid_s;
    params[1] = uid_s;
    params[2] = encrypted_key;
    
    PGresult *res = PQexecParams(conn,
        "INSERT INTO group_keys (group_id, user_id, encrypted_key) VALUES ($1, $2, $3) "
        "ON CONFLICT (group_id, user_id) DO UPDATE SET encrypted_key = $3",
        3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_add_group_member_with_key");
    PQclear(res);
    return ok;
}

/*
 * Удаляет пользователя из группы.
 */
bool db_remove_group_member(PGconn *conn, int group_id, int user_id) {
    char q[512];
    snprintf(q, sizeof(q),
        "DELETE FROM group_members WHERE group_id = %d AND user_id = %d",
        group_id, user_id);
    PGresult *res = PQexec(conn, q);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_remove_group_member");
    PQclear(res);
    return ok;
}

/*
 * Возвращает JSON-массив ID пользователей, состоящих в группе.
 */
char* db_get_group_members(PGconn *conn, int group_id) {
    char q[512];
    snprintf(q, sizeof(q),
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(user_id)::text, '[]'), '[\\n\\r]+', ' ', 'g') "
        "FROM group_members WHERE group_id = %d", group_id);
    PGresult *res = PQexec(conn, q);
    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("[]");
    }
    PQclear(res);
    return result;
}

/*
 * Возвращает историю сообщений группы в JSON.
 * Включает данные об отправителе (логин, имя, аватар) и реакции.
 */
char* db_get_group_history(PGconn *conn, int group_id, int limit) {
    const char *params[2];
    char gid_s[12], lim_s[12];
    sprintf(gid_s, "%d", group_id);
    sprintf(lim_s, "%d", limit);
    params[0] = gid_s;
    params[1] = lim_s;

    PGresult *res = PQexecParams(conn,
        "SELECT REGEXP_REPLACE(COALESCE(json_agg(t)::text, '[]'), '[\\n\\r]+', ' ', 'g') FROM ("
        "  SELECT m.id, m.sender_id, m.content, m.sent_at, m.edited_at, m.deleted, "
        "         u.username as sender_login, u.display_name as sender_name, u.avatar_url as sender_avatar, m.reply_to_id, "
        "         (SELECT COALESCE(json_agg(json_build_object('emoji', r.emoji, 'user_id', r.user_id)), '[]') "
        "          FROM reactions r WHERE r.message_id = m.id) as reactions "
        "  FROM messages m JOIN users u ON m.sender_id = u.id "
        "  WHERE m.chat_type = 'group' AND m.chat_id = $1 "
        "  ORDER BY m.sent_at DESC LIMIT $2"
        ") t", 2, NULL, params, NULL, NULL, 0);

    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("[]");
    }
    PQclear(res);
    return result;
}

/*
 * Сохраняет сообщение в групповом чате.
 * chat_id — ID группы, sender_id — отправитель, content — текст,
 * reply_to_id — ID сообщения, на которое отвечаем (0 если нет).
 * Возвращает ID созданного сообщения.
 */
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
    } else {
        params[4] = NULL;
    }
    
    PGresult *res = PQexecParams(conn,
        "INSERT INTO messages (chat_id, sender_id, content, chat_type, reply_to_id, sent_at) "
        "VALUES ($1, $2, $3, $4, $5, NOW()) RETURNING id",
        5, NULL, params, NULL, NULL, 0);
    
    int id = (PQresultStatus(res) == PGRES_TUPLES_OK) ? atoi(PQgetvalue(res, 0, 0)) : 0;
    if (id == 0) log_db_error(conn, "db_save_group_message");
    PQclear(res);
    return id;
}

/*
 * Возвращает JSON-объект, отображающий user_id -> encrypted_key для всех участников группы.
 * Используется для распространения или ротации групповых E2E-ключей.
 */
char* db_get_group_keys(PGconn *conn, int group_id) {
    char q[512];
    snprintf(q, sizeof(q),
        "SELECT REGEXP_REPLACE(COALESCE(json_object_agg(user_id, encrypted_key)::text, '{}'), '[\\n\\r]+', ' ', 'g') "
        "FROM group_keys WHERE group_id = %d", group_id);
    PGresult *res = PQexec(conn, q);
    char *result;
    if (PQresultStatus(res) == PGRES_TUPLES_OK && !PQgetisnull(res, 0, 0)) {
        result = strdup(PQgetvalue(res, 0, 0));
    } else {
        result = strdup("{}");
    }
    PQclear(res);
    return result;
}

/*
 * Обновляет информацию о группе (название и/или аватар).
 * NULL-значения игнорируются (COALESCE сохраняет старое значение).
 */
bool db_update_group_info(PGconn *conn, int gid, const char *name, const char *avatar) {
    const char *params[3];
    char gid_s[12];
    sprintf(gid_s, "%d", gid);
    params[0] = gid_s;
    params[1] = name;
    params[2] = avatar;
    
    PGresult *res = PQexecParams(conn,
        "UPDATE group_chats SET name = COALESCE($2, name), avatar_url = COALESCE($3, avatar_url) WHERE id = $1",
        3, NULL, params, NULL, NULL, 0);
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_update_group_info");
    PQclear(res);
    return ok;
}

/*
 * Переключает реакцию на сообщение (toggle):
 * - Если реакция от этого пользователя с таким эмодзи уже существует — удаляет её.
 * - Иначе — добавляет.
 */
bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji) {
    const char *params[3];
    char mid_s[12], uid_s[12];
    sprintf(mid_s, "%d", message_id);
    sprintf(uid_s, "%d", user_id);
    params[0] = mid_s;
    params[1] = uid_s;
    params[2] = emoji;

    // Проверяем существование реакции
    PGresult *res = PQexecParams(conn,
        "SELECT id FROM reactions WHERE message_id = $1 AND user_id = $2 AND emoji = $3",
        3, NULL, params, NULL, NULL, 0);
    bool exists = (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0);
    PQclear(res);

    if (exists) {
        // Удаляем
        res = PQexecParams(conn,
            "DELETE FROM reactions WHERE message_id = $1 AND user_id = $2 AND emoji = $3",
            3, NULL, params, NULL, NULL, 0);
    } else {
        // Добавляем
        res = PQexecParams(conn,
            "INSERT INTO reactions (message_id, user_id, emoji) VALUES ($1, $2, $3)",
            3, NULL, params, NULL, NULL, 0);
    }
    
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) log_db_error(conn, "db_toggle_reaction");
    PQclear(res);
    return ok;
}

/*
 * Возвращает роль пользователя в группе ('admin' или 'member').
 * Если пользователь не состоит в группе — возвращает NULL.
 */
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