#ifndef DB_H
#define DB_H

#include <libpq-fe.h>
#include <stdbool.h>

PGconn* db_connect(const char *conninfo);
void db_disconnect(PGconn *conn);

bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key);
int db_check_credentials(PGconn *conn, const char *login, const char *password);
int db_get_user_id(PGconn *conn, const char *login);

int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content);
char* db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit);

void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details);

// Новые функции для профиля
char* db_search_users(PGconn *conn, const char *query, int exclude_user_id);
char* db_get_profile(PGconn *conn, int user_id);
bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url);
bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password);

// Функции для E2EE
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key);
char* db_get_public_key(PGconn *conn, int user_id);
bool db_update_public_key(PGconn *conn, int user_id, const char *public_key);

char* db_get_chats(PGconn *conn, int user_id);
int db_get_private_chat_id(PGconn *conn, int user1, int user2);

bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content);
bool db_delete_message(PGconn *conn, int message_id, int sender_id);

// Создаёт личный чат, если его нет, и возвращает chat_id
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id);

bool db_delete_message_any(PGconn *conn, int message_id);

// Групповые чаты
int  db_create_group(PGconn *conn, const char *group_name, int owner_id);
bool db_add_group_member(PGconn *conn, int group_id, int user_id);
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, const char *encrypted_key);
bool db_remove_group_member(PGconn *conn, int group_id, int user_id);
char* db_get_group_members(PGconn *conn, int group_id);       // JSON-массив ID
char* db_get_group_chats(PGconn *conn, int user_id);          // группы пользователя (отдельно)
char* db_get_group_history(PGconn *conn, int group_id, int limit);
int   db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content);
char* db_get_group_keys(PGconn *conn, int group_id);          // JSON {user_id: encrypted_key}

#endif