#ifndef DB_H
#define DB_H

#include <libpq-fe.h>
#include <stdbool.h>

/*
 * Доступ к PostgreSQL. Соглашения модуля:
 *  - функции, возвращающие char *, отдают строку, которую вызывающий освобождает через free();
 *  - JSON всегда укладывается в одну строку: '\n' в протоколе завершает ответ;
 *  - функции, возвращающие int, дают 0, если запись не найдена или произошла ошибка.
 */

typedef struct {
    int *ids;       /* освобождает вызывающий */
    size_t count;
} id_list_t;

typedef struct {
    int user_id;
    const char *key;
} sealed_key_t;

PGconn *db_connect(const char *conninfo);
void db_disconnect(PGconn *conn);

/* Пользователи */
bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key);
int db_check_credentials(PGconn *conn, const char *login, const char *password);
bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password);
int db_get_user_id(PGconn *conn, const char *login);
char *db_get_username(PGconn *conn, int user_id);
char *db_search_users(PGconn *conn, const char *query, int exclude_user_id);
char *db_get_profile(PGconn *conn, int user_id);
/* NULL в display_name или avatar_url оставляет прежнее значение. */
bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url);

/* При выходе из сети запоминает время в last_seen. */
void db_set_online(PGconn *conn, int user_id, bool online);
/* После аварийной остановки пользователи остаются "online": сбрасываем при запуске. */
void db_reset_presence(PGconn *conn);

/* Запись в журнал безопасности; user_id == 0 — пользователь неизвестен. */
void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *details);

/* Сессии: токен хранит клиент, в базе остаётся только его хеш */
#define SESSION_TOKEN_SIZE 44
bool db_create_session(PGconn *conn, int user_id, char token[SESSION_TOKEN_SIZE]);
/* Возвращает user_id и продлевает сессию либо 0, если токен недействителен. */
int db_resume_session(PGconn *conn, const char *token);
void db_delete_session(PGconn *conn, const char *token);
void db_delete_other_sessions(PGconn *conn, int user_id, const char *token);

/* Публичные ключи E2EE */
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key);
/*
 * После смены ключевой пары старые запечатанные ключи групп пользователю бесполезны.
 * Удаляет их и помечает ключи его групп устаревшими. Возвращает id этих групп.
 */
id_list_t db_reset_group_keys(PGconn *conn, int user_id);
char *db_get_public_key(PGconn *conn, int user_id);

/* Личные чаты */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id);
int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id);
/* {"chat": "<username user2_id>", "messages": [...]}, новые сообщения первыми */
char *db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit);

/* Действия с сообщениями */
bool db_can_access_message(PGconn *conn, int message_id, int user_id);
/* Участники чата, которому принадлежит сообщение, кроме exclude_user_id */
id_list_t db_get_message_audience(PGconn *conn, int message_id, int exclude_user_id);
bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content);
bool db_delete_message(PGconn *conn, int message_id, int sender_id);
bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji);

/* Группы */
int db_create_group(PGconn *conn, const char *group_name, int owner_id);
bool db_add_group_member(PGconn *conn, int group_id, int user_id);
/*
 * Ключ группы имеет версию. version должна совпадать с текущей (для новой группы — 1),
 * иначе функция вернёт false и никого не добавит.
 */
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, int version, const char *sealed_key);
/* Вводит следующую версию ключа. keys должен содержать ровно по одному ключу на каждого участника. */
bool db_rotate_group_key(PGconn *conn, int group_id, int version, const sealed_key_t *keys, size_t count);
/* Помечает ключ группы устаревшим; роль ушедшего последнего администратора получает другой участник. */
bool db_remove_group_member(PGconn *conn, int group_id, int user_id);
id_list_t db_get_group_member_ids(PGconn *conn, int group_id);
/* {"group_id": <id>, "members": [{id, username, display_name, avatar_url, role}]} */
char *db_get_group_members(PGconn *conn, int group_id);
char *db_get_user_role_in_group(PGconn *conn, int group_id, int user_id);
bool db_update_group_info(PGconn *conn, int group_id, const char *name, const char *avatar);
int db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content, int reply_to_id);
/* {"group_id": <id>, "messages": [...]}, новые сообщения первыми */
char *db_get_group_history(PGconn *conn, int group_id, int limit);
/* {"group_id", "version", "stale", "role", "keys": {"<версия>": "<ключ>"}} — только ключи самого user_id */
char *db_get_group_keys(PGconn *conn, int group_id, int user_id);

/* Личные и групповые чаты пользователя вместе с последним сообщением */
char *db_get_chats(PGconn *conn, int user_id);

#endif
