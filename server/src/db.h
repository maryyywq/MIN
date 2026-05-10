#ifndef DB_H
// Защита от двойного включения: если символ DB_H ещё не определён, определяем его и продолжаем.
#define DB_H

#include <libpq-fe.h>
// Подключаем заголовочный файл libpq — библиотеки для работы с PostgreSQL.
// Содержит определения типов PGconn, PGresult и функции для работы с БД.

#include <stdbool.h>
// Подключаем stdbool.h для использования типа bool (true/false) в возвращаемых значениях.

/* 
 * Устанавливает соединение с базой данных PostgreSQL.
 * Принимает строку подключения conninfo (пример: "dbname=messenger user=postgres host=localhost").
 * Возвращает указатель на объект PGconn при успехе, NULL при ошибке.
 */
PGconn* db_connect(const char *conninfo);

/* 
 * Безопасно закрывает соединение с БД и освобождает память.
 * Если передан NULL, ничего не делает.
 */
void db_disconnect(PGconn *conn);

/* ========== УПРАВЛЕНИЕ ПОЛЬЗОВАТЕЛЯМИ ========== */

/* 
 * Регистрирует нового пользователя.
 * Хеширует пароль с помощью bcrypt, сохраняет логин и хеш в таблицу users.
 * Если передан public_key, сохраняет его в таблицу user_keys (E2E-ключ).
 * Возвращает true при успешной регистрации, false если имя пользователя уже занято.
 */
bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key);

/* 
 * Проверяет учётные данные пользователя при входе.
 * Возвращает user_id (числовой идентификатор) при успешной аутентификации,
 * или 0, если логин не найден или пароль неверен.
 */
int db_check_credentials(PGconn *conn, const char *login, const char *password);

/* 
 * Возвращает числовой идентификатор пользователя по его логину.
 * Если пользователь не найден, возвращает 0.
 */
int db_get_user_id(PGconn *conn, const char *login);

/* 
 * Поиск пользователей по подстроке в username или display_name (регистронезависимо, ILIKE).
 * Исключает из результатов пользователя с ID exclude_user_id (обычно текущего).
 * Возвращает JSON-массив объектов (не более 20 записей) в виде динамически выделенной строки.
 */
char* db_search_users(PGconn *conn, const char *query, int exclude_user_id);

/* 
 * Получает профиль пользователя: display_name и avatar_url.
 * Возвращает JSON-объект в виде строки, например '{"display_name":"Alice","avatar_url":"/uploads/..."}'.
 */
char* db_get_profile(PGconn *conn, int user_id);

/* 
 * Обновляет профиль пользователя.
 * Параметры display_name и avatar_url могут быть NULL — в этом случае соответствующие поля не изменяются.
 * Возвращает true при успехе, false при ошибке.
 */
bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url);

/* 
 * Изменяет пароль пользователя.
 * Сначала проверяет old_password, затем хеширует new_password и обновляет запись.
 * Возвращает true при успехе, false если старый пароль неверен или ошибка БД.
 */
bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password);

/* ========== СКВОЗНОЕ ШИФРОВАНИЕ (E2E) ========== */

/* 
 * Сохраняет или обновляет публичный ключ пользователя (например, для crypto_box).
 * Использует конструкцию ON CONFLICT (user_id) DO UPDATE.
 * Возвращает true при успехе, false при ошибке.
 */
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key);

/* 
 * Получает публичный ключ пользователя по его ID.
 * Возвращает строку с ключом (обычно в Base64) или NULL, если ключ не найден.
 */
char* db_get_public_key(PGconn *conn, int user_id);

/* 
 * Псевдоним для db_save_public_key (функция обновления ключа).
 */
bool db_update_public_key(PGconn *conn, int user_id, const char *public_key);

/* ========== ЛИЧНЫЕ ЧАТЫ ========== */

/* 
 * Сохраняет личное сообщение в БД.
 * sender_id — отправитель, recipient_id — получатель, content — текст.
 * reply_to_id — ID сообщения, на которое идёт ответ (0 если нет).
 * Возвращает ID созданного сообщения или 0 при ошибке.
 */
int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id);

/* 
 * Возвращает историю сообщений личного чата между двумя пользователями.
 * user1_id и user2_id — участники, limit — максимальное количество последних сообщений.
 * Возвращает JSON-массив сообщений с реакциями, строка выделяется через strdup().
 */
char* db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit);

/* 
 * Возвращает ID приватного чата между пользователями, создавая его при необходимости.
 * Сортирует user1_id и user2_id так, чтобы user1_id < user2_id, для уникальности.
 * Возвращает ID чата или 0 при ошибке.
 */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id);

/* 
 * Возвращает ID приватного чата между двумя пользователями, если он существует.
 * Если чат не найден, возвращает 0 (не создаёт новый).
 */
int db_get_private_chat_id(PGconn *conn, int user1, int user2);

/* ========== ГРУППОВЫЕ ЧАТЫ ========== */

/* 
 * Создаёт новую группу с именем group_name и владельцем owner_id.
 * Возвращает ID созданной группы или 0 при ошибке.
 */
int db_create_group(PGconn *conn, const char *group_name, int owner_id);

/* 
 * Добавляет пользователя user_id в группу group_id.
 * Роль определяется автоматически: если user_id совпадает с владельцем группы, то 'admin', иначе 'member'.
 * Возвращает true при успехе.
 */
bool db_add_group_member(PGconn *conn, int group_id, int user_id);

/* 
 * Добавляет пользователя в группу и сохраняет зашифрованный групповой ключ (для E2EE).
 * encrypted_key — симметричный ключ группы, зашифрованный публичным ключом пользователя.
 * Возвращает true при успехе.
 */
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, const char *encrypted_key);

/* 
 * Удаляет пользователя из группы.
 * Возвращает true при успехе, false при ошибке.
 */
bool db_remove_group_member(PGconn *conn, int group_id, int user_id);

/* 
 * Возвращает список участников группы в формате JSON-массива их ID.
 * Пример: [1, 5, 12].
 */
char* db_get_group_members(PGconn *conn, int group_id);

/* 
 * Возвращает историю сообщений группы в формате JSON.
 * Включает данные об отправителе (username, display_name, avatar) и реакции.
 */
char* db_get_group_history(PGconn *conn, int group_id, int limit);

/* 
 * Сохраняет сообщение в групповом чате.
 * group_id — ID группы, sender_id — отправитель, content — текст,
 * reply_to_id — ID сообщения, на которое отвечаем (0 если нет).
 * Возвращает ID созданного сообщения или 0 при ошибке.
 */
int db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content, int reply_to_id);

/* 
 * Получает все зашифрованные групповые ключи для участников группы.
 * Возвращает JSON-объект, где ключ — user_id, значение — encrypted_key.
 * Пример: {"5":"encrypted_key_for_user5","12":"encrypted_key_for_user12"}.
 */
char* db_get_group_keys(PGconn *conn, int group_id);

/* 
 * Обновляет информацию о группе: название и/или аватар.
 * Параметры name и avatar могут быть NULL — тогда поле не изменяется.
 * Возвращает true при успехе.
 */
bool db_update_group_info(PGconn *conn, int gid, const char *name, const char *avatar);

/*
 * Возвращает роль пользователя в группе ('admin' или 'member').
 * Если пользователь не состоит в группе, возвращает NULL.
 */
char* db_get_user_role_in_group(PGconn *conn, int group_id, int user_id);

/* ========== ОПЕРАЦИИ С СООБЩЕНИЯМИ ========== */

/* 
 * Редактирует текст сообщения.
 * Проверяет, что отправитель сообщения совпадает с sender_id, и сообщение не удалено.
 * Устанавливает edited_at = NOW().
 * Возвращает true при успехе.
 */
bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content);

/* 
 * Мягкое удаление сообщения: устанавливает флаг deleted = TRUE.
 * Применяется как для личных, так и для групповых сообщений.
 * Возвращает true при успехе.
 */
bool db_delete_message_any(PGconn *conn, int message_id);

/* 
 * Переключает реакцию (emoji) на сообщение:
 * - если реакция уже существует — удаляет её,
 * - иначе — добавляет.
 * Возвращает true при успехе.
 */
bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji);

/* ========== ОБЩИЕ ФУНКЦИИ ========== */

/* 
 * Получает объединённый список чатов (личных и групповых) для пользователя.
 * Для каждого чата извлекает последнее сообщение.
 * Возвращает JSON-массив объектов с метаданными чата и последним сообщением.
 */
char* db_get_chats(PGconn *conn, int user_id);

/* 
 * Записывает событие в таблицу аудита (audit_log).
 * event_type — тип события, user_id — ID пользователя (может быть 0), ip — IP-адрес, details — детали.
 */
void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details);

#endif
// Конец защиты от двойного включения.