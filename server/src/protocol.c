#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <errno.h>
#include <ctype.h>
#include <sys/stat.h>

#include "protocol.h"
#include "db.h"
#include "logger.h"
#include "config.h"
#include "ws_server.h"

// Внешняя переменная конфигурации (определена в main.c)
extern server_config_t config;

// Таблица символов для Base64 (стандартный алфавит)
static const char base64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/*
 * Декодирует строку Base64 в бинарные данные.
 * src - входная строка в кодировке Base64.
 * target - буфер для вывода (должен быть достаточно большим).
 */
void base64_decode(const char *src, unsigned char *target) {
    int i, j = 0;
    int d[4];   // четыре 6-битных значения из входных символов
    
    // Обрабатываем группы по 4 символа, пока не встретим '=' или конец строки
    for (i = 0; src[i] && src[i] != '='; i += 4) {
        // Преобразуем каждый символ в 6-битное число (индекс в таблице base64_table)
        for (int k = 0; k < 4; k++) {
            if (src[i+k] == '\0' || src[i+k] == '=') {
                d[k] = 0;        // Если достигли конца или padding, зануляем
            } else {
                const char *p = strchr(base64_table, src[i+k]); // поиск символа в таблице
                d[k] = p ? (int)(p - base64_table) : 0;        // индекс = значение (0-63)
            }
        }
        // Собираем 3 байта из четырёх 6-битных полей
        target[j++] = (d[0] << 2) | (d[1] >> 4);
        target[j++] = (d[1] << 4) | (d[2] >> 2);
        target[j++] = (d[2] << 6) | d[3];
    }
    // Примечание: фактическое количество записанных байтов может быть меньше j,
    // вызывающий код должен знать, сколько реально байт (исходя из длины строки и padding).
}

/*
 * Сохраняет аватар пользователя или группы из Base64-строки в файл.
 * id - идентификатор пользователя или группы, prefix - "user" или "group",
 * base64_data - строка вида "data:image/png;base64,XXXXX..." или просто Base64.
 * Возвращает URL относительного пути к файлу (например, "/uploads/user_123.png").
 */
char* save_avatar_to_file(int id, const char* prefix, const char* base64_data) {
    // Проверяем, что данные не NULL и достаточно длинные
    if (!base64_data || strlen(base64_data) < 10) return NULL;
    
    // Создаём директорию uploads (с правами 0777) — если уже существует, ничего не делает
    mkdir("uploads", 0777);
    
    // Пропускаем опциональный заголовок data:image/png;base64, (ищем запятую)
    const char *comma = strchr(base64_data, ',');
    const char *data_start = comma ? comma + 1 : base64_data;
    
    // Формируем имя файла: uploads/user_<id>.png или uploads/group_<id>.png
    char filename[256]; 
    snprintf(filename, 256, "uploads/%s_%d.png", prefix, id);
    
    size_t len = strlen(data_start);
    // Выделяем буфер для декодированных данных (максимальный размер len байт)
    unsigned char *binary_data = malloc(len);
    if (!binary_data) return NULL;
    
    // Декодируем Base64
    base64_decode(data_start, binary_data);
    
    // Вычисляем реальное количество байт после Base64 с учётом padding '='
    size_t actual_len = (len * 3) / 4;
    if (len > 0 && data_start[len-1] == '=') actual_len--;
    if (len > 1 && data_start[len-2] == '=') actual_len--;
    
    // Открываем файл для записи в бинарном режиме
    FILE *f = fopen(filename, "wb");
    if (!f) { 
        free(binary_data); 
        return NULL; 
    }
    
    // Записываем ровно actual_len байт
    fwrite(binary_data, 1, actual_len, f); 
    fclose(f);
    free(binary_data);
    
    // Формируем URL для доступа к файлу через HTTP
    char *url = malloc(256);
    snprintf(url, 256, "/uploads/%s_%d.png", prefix, id);
    return url;
}

/*
 * Вспомогательная функция: отправляет уведомление пользователю, если он в сети (WebSocket).
 * user_id - кому отправить, status - команда (например, "NEW_MESSAGE"), message - данные.
 */
static void notify_user_if_online(int user_id, const char *status, const char *message) {
    struct lws *owsi = get_wsi_by_user_id(user_id);
    if (owsi) {
        client_state_t *target_state = (client_state_t *)lws_wsi_user(owsi);
        if (target_state) {
            send_response(target_state, status, message);
        }
    }
}

/*
 * Оповещает всех заинтересованных клиентов, что сообщение обновлено (edit, delete, reaction).
 * Выясняет тип чата (private/group) и рассылает уведомление участникам (кроме отправителя действия).
 */
void broadcast_message_update(PGconn *db, int msg_id, int sender_id) {
    char query[256];
    // Узнаём тип чата и ID чата по ID сообщения
    snprintf(query, sizeof(query), "SELECT chat_type, chat_id FROM messages WHERE id = %d", msg_id);
    PGresult *res = PQexec(db, query);
    
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res); 
        return;
    }
    
    char *ctype = strdup(PQgetvalue(res, 0, 0));   // "private" или "group"
    int cid = atoi(PQgetvalue(res, 0, 1));
    PQclear(res);
    
    char notif[64]; 
    snprintf(notif, 64, "%d", msg_id);   // уведомление содержит ID сообщения
    
    if (strcmp(ctype, "private") == 0) {
        // Личный чат: находим ID собеседника (не sender_id)
        snprintf(query, 256, "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END FROM private_chats WHERE id = %d", sender_id, cid);
        PGresult *res2 = PQexec(db, query);
        if (PQresultStatus(res2) == PGRES_TUPLES_OK && PQntuples(res2) > 0) {
            int other_id = atoi(PQgetvalue(res2, 0, 0));
            notify_user_if_online(other_id, "MESSAGE_UPDATED", notif);
        }
        PQclear(res2);
    } else {
        // Групповой чат: получаем список всех участников (массив JSON)
        char *m_json = db_get_group_members(db, cid);
        if (m_json) {
            char *p = m_json;
            // Примитивный парсинг JSON-массива чисел: ищем цифры
            while (*p) {
                if (isdigit(*p)) {
                    int uid = atoi(p);
                    if (uid != sender_id) {
                        notify_user_if_online(uid, "MESSAGE_UPDATED", notif);
                    }
                    // Пропускаем все цифры
                    while (isdigit(*p)) p++;
                } else p++;
            }
            free(m_json);
        }
    }
    free(ctype);
}

/*
 * Низкоуровневая отправка данных клиенту (TCP или WebSocket).
 * В случае WebSocket использует очередь отложенной отправки через lws_callback_on_writable,
 * чтобы избежать блокировок и корректно управлять фрагментацией.
 */
static void send_raw(client_state_t *state, const char *data, size_t len) {
    pthread_mutex_lock(&state->write_lock);

    if (state->fd != -1) {
        // Обычный TCP: просто send (с циклом для полной отправки)
        size_t total = 0;
        while (total < len) {
            ssize_t s = send(state->fd, data + total, len - total, 0);
            if (s <= 0) break;
            total += s;
        }
    } else if (state->wsi) {
        // WebSocket: добавляем сообщение в кольцевую очередь и просим libwebsockets вызвать callback при готовности
        // Проверяем, есть ли свободное место в очереди
        if ((state->out_tail + 1) % MAX_OUT_QUEUE != state->out_head) {
            unsigned char *buf = malloc(LWS_PRE + len + 1); // +1 для безопасности
            if (buf) {
                memcpy(buf + LWS_PRE, data, len);
                buf[LWS_PRE + len] = '\0';
                
                // Сохраняем указатель на буфер и его длину
                state->out_queue[state->out_tail] = (char *)buf;
                state->out_queue_len[state->out_tail] = len;
                state->out_tail = (state->out_tail + 1) % MAX_OUT_QUEUE;
                
                // Запрашиваем у libwebsockets уведомление о возможности записи
                lws_callback_on_writable(state->wsi);
            }
        } else {
            logger_write("[ERROR] Output queue is full for user %d", state->user_id);
        }
    }
    
    pthread_mutex_unlock(&state->write_lock);
}

/*
 * Высокоуровневая отправка ответа клиенту.
 * Формирует строку "status message\n" и вызывает send_raw.
 * Упрощает код команд: не нужно думать о форматировании и \n.
 */
void send_response(client_state_t *state, const char *status, const char *message) {
    if (!message) message = "";
    size_t len = strlen(status) + strlen(message) + 16; // запас под пробел и \n
    char *tmp = malloc(len);
    if (!tmp) return;
    int actual = snprintf(tmp, len, "%s %s\n", status, message);
    send_raw(state, tmp, actual);
    free(tmp);
}

/*
 * ГЛАВНЫЙ ОБРАБОТЧИК КОМАНД.
 * Принимает строку cmd (заканчивается \0), разбивает на лексемы, выполняет действие.
 */
void process_command(client_state_t *state, char *cmd) {
    // Удаляем пробельные символы в конце строки
    char *end = cmd + strlen(cmd) - 1;
    while (end >= cmd && isspace(*end)) *end-- = '\0';
    
    char *saveptr;
    char *token = strtok_r(cmd, " \t", &saveptr); // первый токен – команда
    if (!token) return;
    
    // Приводим команду к верхнему регистру (регистронезависимость)
    for (char *p = token; *p; p++) *p = toupper(*p);

    // ------------------------------------------------------------------
    // 1. РЕГИСТРАЦИЯ
    if (strcmp(token, "REGISTER") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        char *pubkey = strtok_r(NULL, "", &saveptr); // всё остальное – публичный ключ
        
        if (login && pass && db_register_user(state->db_conn, login, pass, pubkey)) {
            logger_write("[AUTH] New user registered successfully: '%s'", login);
            send_response(state, "OK", "Registration successful");
        } else {
            send_response(state, "ERROR", "Registration failed");
        }
    }
    // ------------------------------------------------------------------
    // 2. ВХОД (ЛОГИН)
    else if (strcmp(token, "LOGIN") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        int uid = db_check_credentials(state->db_conn, login, pass);
        
        if (uid > 0) {
            state->user_id = uid;
            strncpy(state->login, login, sizeof(state->login)-1);
            // Если подключение через WebSocket – регистрируем в списке активных пользователей
            if (state->wsi) add_active_user(uid, state->wsi);
            logger_write("[AUTH] User %d ('%s') logged in", uid, login);
            
            char resp[16]; snprintf(resp, 16, "%d", uid);
            send_response(state, "OK", resp);
            
            // Обновляем статус в БД
            char q[128]; snprintf(q, 128, "UPDATE users SET status = 'online' WHERE id = %d", uid);
            PQexec(state->db_conn, q);
        } else {
            send_response(state, "ERROR", "Invalid credentials");
        }
    }
    // ------------------------------------------------------------------
    // 3. ОБНОВЛЕНИЕ ПРОФИЛЯ (имя и/или аватар)
    else if (strcmp(token, "UPDATE_PROFILE") == 0) {
        if (state->user_id == 0) return;
        char *display_name = NULL, *avatar_b64 = NULL, *part;
        // Разбираем именованные параметры: DISPLAY_NAME "..." AVATAR "..."
        while ((part = strtok_r(NULL, " ", &saveptr)) != NULL) {
            if (strcmp(part, "DISPLAY_NAME") == 0) display_name = strtok_r(NULL, "\"", &saveptr);
            else if (strcmp(part, "AVATAR") == 0) avatar_b64 = strtok_r(NULL, "\"", &saveptr);
        }
        
        char *avatar_path = avatar_b64 ? save_avatar_to_file(state->user_id, "user", avatar_b64) : NULL;
        if (db_update_profile(state->db_conn, state->user_id, display_name, avatar_path)) {
            logger_write("[PROFILE] User %d ('%s') updated their profile", state->user_id, state->login);
            send_response(state, "OK", "Profile updated");
        } else {
            send_response(state, "ERROR", "Update failed");
        }
        if (avatar_path) free(avatar_path);
    }
    // ------------------------------------------------------------------
    // 4. ОТПРАВКА ЛИЧНОГО СООБЩЕНИЯ
    else if (strcmp(token, "SEND") == 0) {
        if (state->user_id == 0) return;
        char *recipient = strtok_r(NULL, " \t", &saveptr);
        char *rest = strtok_r(NULL, "", &saveptr);
        if (!rest) rest = "";
        
        int reply_id = 0;
        char *content = rest;
        // Поддержка ответов: REPLY_TO <id> <текст>
        if (strncmp(rest, "REPLY_TO ", 9) == 0) {
            rest += 9; 
            reply_id = atoi(rest);
            while (*rest && *rest != ' ') rest++;
            if (*rest == ' ') rest++;
            content = rest;
        }
        
        int rid = db_get_user_id(state->db_conn, recipient);
        int mid = db_save_private_message(state->db_conn, state->user_id, rid, content, reply_id);
        
        if (mid > 0) {
            logger_write("[CHAT] User %d ('%s') sent msg ID %d to User %d", state->user_id, state->login, mid, rid);
            char r[16]; snprintf(r, 16, "%d", mid); 
            send_response(state, "SENT", r);
            // Уведомить получателя, если онлайн
            notify_user_if_online(rid, "NEW_MESSAGE", state->login);
        }
    }
    // ------------------------------------------------------------------
    // 5. УДАЛЕНИЕ СООБЩЕНИЯ 
    else if (strcmp(token, "DELETE_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        char *msg_id_s = strtok_r(NULL, " ", &saveptr);
        if (!msg_id_s) return;
        int msg_id = atoi(msg_id_s);

        // Проверяем, существует ли сообщение и не удалено ли уже
        char cq[256]; snprintf(cq, 256, "SELECT sender_id, deleted FROM messages WHERE id = %d", msg_id);
        PGresult *cr = PQexec(state->db_conn, cq);
        
        if (PQresultStatus(cr) == PGRES_TUPLES_OK && PQntuples(cr) > 0) {
            int is_del = strcmp(PQgetvalue(cr, 0, 1), "t") == 0;
            PQclear(cr);
            if (is_del) { send_response(state, "ERROR", "Already deleted"); return; }
            
            if (db_delete_message_any(state->db_conn, msg_id)) {
                logger_write("[MSG_EDIT] User %d deleted message %d", state->user_id, msg_id);
                send_response(state, "OK", "Deleted");
                broadcast_message_update(state->db_conn, msg_id, state->user_id);
            } else {
                send_response(state, "ERROR", "Failed to delete");
            }
        } else { 
            PQclear(cr); 
            send_response(state, "ERROR", "Not found"); 
        }
    }
    // ------------------------------------------------------------------
    // 6. РЕДАКТИРОВАНИЕ СООБЩЕНИЯ
    else if (strcmp(token, "EDIT_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        int msg_id = atoi(strtok_r(NULL, " ", &saveptr));
        char *new_content = strtok_r(NULL, "", &saveptr);
        if (!new_content) new_content = "";

        if (db_edit_message(state->db_conn, msg_id, state->user_id, new_content)) {
            send_response(state, "OK", "Edited");
            broadcast_message_update(state->db_conn, msg_id, state->user_id);
        } else {
            send_response(state, "ERROR", "Failed");
        }
    }
    // ------------------------------------------------------------------
    // 7. СОЗДАНИЕ ГРУППЫ
    else if (strcmp(token, "CREATE_GROUP") == 0) {
        if (state->user_id == 0) return;
        char *name = strtok_r(NULL, "", &saveptr);
        while (name && *name == ' ') name++;
        if (!name) name = "Group";
        
        int gid = db_create_group(state->db_conn, name, state->user_id);
        if (gid > 0) { 
            db_add_group_member(state->db_conn, gid, state->user_id); // владелец добавляется автоматически
            logger_write("[GROUP] User %d ('%s') created new group ID %d ('%s')", state->user_id, state->login, gid, name);
            char resp[32]; snprintf(resp, 32, "%d", gid); 
            send_response(state, "OK", resp); 
        } else {
            send_response(state, "ERROR", "Failed");
        }
    }
    // ------------------------------------------------------------------
    // 8. ОБНОВЛЕНИЕ ГРУППЫ (название/аватар)
    else if (strcmp(token, "UPDATE_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *new_name = NULL, *avatar_b64 = NULL, *part;
        while ((part = strtok_r(NULL, " ", &saveptr)) != NULL) {
            if (strcmp(part, "NAME") == 0) new_name = strtok_r(NULL, "\"", &saveptr);
            else if (strcmp(part, "AVATAR") == 0) avatar_b64 = strtok_r(NULL, "\"", &saveptr);
        }
        
        char *avatar_path = avatar_b64 ? save_avatar_to_file(gid, "group", avatar_b64) : NULL;
        if (db_update_group_info(state->db_conn, gid, new_name, avatar_path)) {
            logger_write("[GROUP] User %d ('%s') updated group ID %d", state->user_id, state->login, gid);
            send_response(state, "OK", "Group updated");
        } else {
            send_response(state, "ERROR", "Update failed");
        }
        if (avatar_path) free(avatar_path);
    }
    // ------------------------------------------------------------------
    // 9. ОТПРАВКА СООБЩЕНИЯ В ГРУППУ
    else if (strcmp(token, "SEND_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *rest = strtok_r(NULL, "", &saveptr);
        if (!rest) rest = "";
        
        int reply_id = 0;
        char *content = rest;
        if (strncmp(rest, "REPLY_TO ", 9) == 0) {
            rest += 9; 
            reply_id = atoi(rest);
            while (*rest && *rest != ' ') rest++;
            if (*rest == ' ') rest++;
            content = rest;
        }
        
        int mid = db_save_group_message(state->db_conn, gid, state->user_id, content, reply_id);
        if (mid > 0) {
            logger_write("[CHAT] User %d ('%s') sent group msg ID %d to Group %d", state->user_id, state->login, mid, gid);
            char r[16]; snprintf(r, 16, "%d", mid); send_response(state, "GROUP_MESSAGE_SENT", r);
            
            // Рассылаем уведомления всем участникам группы (кроме отправителя)
            char *m_json = db_get_group_members(state->db_conn, gid);
            if (m_json) {
                char *p = m_json;
                while (*p) {
                    if (isdigit(*p)) {
                        int uid = atoi(p);
                        if (uid != state->user_id) {
                            char n[128]; snprintf(n, sizeof(n), "%d %s", gid, state->login);
                            notify_user_if_online(uid, "GROUP_NEW_MESSAGE", n);
                        }
                        while (isdigit(*p)) p++;
                    } else p++;
                }
                free(m_json);
            }
        }
    }
    // ------------------------------------------------------------------
    // 10. РЕАКЦИЯ (TOGGLE)
    else if (strcmp(token, "REACT") == 0) {
        if (state->user_id == 0) return;
        int msg_id = atoi(strtok_r(NULL, " ", &saveptr));
        char *emoji = strtok_r(NULL, "", &saveptr);
        
        if (msg_id > 0 && emoji && strlen(emoji) > 0) {
            if (db_toggle_reaction(state->db_conn, msg_id, state->user_id, emoji)) {
                logger_write("[REACTION] User %d ('%s') toggled reaction '%s' on msg ID %d", state->user_id, state->login, emoji, msg_id);
                send_response(state, "OK", "Reaction updated");
                broadcast_message_update(state->db_conn, msg_id, state->user_id);
            } else {
                send_response(state, "ERROR", "Failed to toggle reaction");
            }
        }
    }
    // ------------------------------------------------------------------
    // 11. ПОЛУЧЕНИЕ СПИСКА УЧАСТНИКОВ ГРУППЫ (с расширенной информацией)
    else if (strcmp(token, "GET_GROUP_MEMBERS") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char q[512];
        snprintf(q, 512, "SELECT COALESCE(json_agg(json_build_object('id', u.id, 'username', u.username, 'display_name', u.display_name, 'avatar_url', u.avatar_url, 'role', gm.role))::text, '[]') FROM group_members gm JOIN users u ON gm.user_id = u.id WHERE gm.group_id = %d", gid);
        PGresult *res = PQexec(state->db_conn, q);
        if (PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) > 0) {
            send_response(state, "GROUP_MEMBERS", PQgetvalue(res, 0, 0));
        }
        PQclear(res);
    }
    // ------------------------------------------------------------------
    // 12. ДОБАВЛЕНИЕ УЧАСТНИКА В ГРУППУ (только админ)
    else if (strcmp(token, "ADD_GROUP_MEMBER") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *username = strtok_r(NULL, " ", &saveptr);
        char *enc_key = strtok_r(NULL, "", &saveptr);

        // Проверяем, что текущий пользователь — администратор группы
        char *role = db_get_user_role_in_group(state->db_conn, gid, state->user_id);
        if (!role || strcmp(role, "admin") != 0) {
            send_response(state, "ERROR", "Only admins can add members");
            if (role) free(role);
            return;
        }
        free(role);
        
        int uid = db_get_user_id(state->db_conn, username);
        if (uid > 0 && enc_key) {
            if (db_add_group_member_with_key(state->db_conn, gid, uid, enc_key)) {
                logger_write("[GROUP] Admin %d ('%s') added/updated User %d ('%s') in Group %d", state->user_id, state->login, uid, username, gid);
                send_response(state, "OK", "Member added");
                
                char notif[64];
                snprintf(notif, sizeof(notif), "%d", gid);
                notify_user_if_online(uid, "GROUP_KEY_UPDATED", notif);
                notify_user_if_online(uid, "NEW_CHAT", "");
            } else {
                send_response(state, "ERROR", "Failed to add member");
            }
        } else {
            send_response(state, "ERROR", "User not found or key missing");
        }
    }
    // ------------------------------------------------------------------
    // 13. УДАЛЕНИЕ УЧАСТНИКА ИЛИ ВЫХОД ИЗ ГРУППЫ
    else if (strcmp(token, "REMOVE_GROUP_MEMBER") == 0 || strcmp(token, "LEAVE_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        int target_uid = state->user_id; 
        
        if (strcmp(token, "REMOVE_GROUP_MEMBER") == 0) {
            char *username = strtok_r(NULL, " ", &saveptr);
            target_uid = db_get_user_id(state->db_conn, username);
            // Если удаляем не себя, нужны права админа
            if (target_uid != state->user_id) {
                char *role = db_get_user_role_in_group(state->db_conn, gid, state->user_id);
                if (!role || strcmp(role, "admin") != 0) {
                    send_response(state, "ERROR", "Only admins can remove members");
                    if (role) free(role);
                    return;
                }
                free(role);
            }
        }

        if (target_uid > 0 && db_remove_group_member(state->db_conn, gid, target_uid)) {
            if (target_uid == state->user_id) {
                logger_write("[GROUP] User %d ('%s') LEFT Group %d", state->user_id, state->login, gid);
            } else {
                logger_write("[GROUP] Admin %d ('%s') REMOVED User %d from Group %d", state->user_id, state->login, target_uid, gid);
            }
            send_response(state, "OK", "Member removed");
            notify_user_if_online(target_uid, "NEW_CHAT", "");
        } else {
            send_response(state, "ERROR", "Failed to remove member");
        }
    }
    // ------------------------------------------------------------------
    // 14. ПОЛУЧИТЬ СПИСОК ВСЕХ ЧАТОВ (последнее сообщение)
    else if (strcmp(token, "GET_CHATS") == 0) {
        char *json = db_get_chats(state->db_conn, state->user_id);
        send_response(state, "CHATS", json);
        if (json) free(json);
    }
    // ------------------------------------------------------------------
    // 15. ИСТОРИЯ ГРУППОВОГО ЧАТА
    else if (strcmp(token, "GROUP_HISTORY") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *json = db_get_group_history(state->db_conn, gid, 50);
        send_response(state, "GROUP_HISTORY", json);
        if (json) free(json);
    }
    // ------------------------------------------------------------------
    // 16. ИСТОРИЯ ЛИЧНОГО ЧАТА
    else if (strcmp(token, "HISTORY") == 0) {
        char *other = strtok_r(NULL, " \t", &saveptr);
        int other_id = db_get_user_id(state->db_conn, other);
        
        if (other_id > 0 && other_id != state->user_id) {
            notify_user_if_online(other_id, "NEW_CHAT", "");
        }

        char *json = db_get_private_history(state->db_conn, state->user_id, other_id, 50);
        send_response(state, "HISTORY", json);
        if (json) free(json);
    }
    // ------------------------------------------------------------------
    // 17. ПОИСК ПОЛЬЗОВАТЕЛЕЙ
    else if (strcmp(token, "SEARCH_USERS") == 0) {
        char *q = strtok_r(NULL, "", &saveptr);
        if (!q) q = "";
        char *json = db_search_users(state->db_conn, q, state->user_id);
        send_response(state, "SEARCH_RESULT", json);
        if (json) free(json);
    }
    // ------------------------------------------------------------------
    // 18. ПОЛУЧИТЬ ПРОФИЛЬ ТЕКУЩЕГО ПОЛЬЗОВАТЕЛЯ
    else if (strcmp(token, "GET_PROFILE") == 0) {
        char *json = db_get_profile(state->db_conn, state->user_id);
        send_response(state, "PROFILE", json);
        if (json) free(json);
    }
    // ------------------------------------------------------------------
    // 19. ЗАВЕРШЕНИЕ СОЕДИНЕНИЯ
    else if (strcmp(token, "EXIT") == 0) {
        send_response(state, "BYE", "Goodbye");
    }
    // ------------------------------------------------------------------
    // 20. ОБНОВИТЬ ПУБЛИЧНЫЙ КЛЮЧ (E2E)
    else if (strcmp(token, "UPDATE_PUBLIC_KEY") == 0) {
        char *k = strtok_r(NULL, "", &saveptr);
        if (k && db_update_public_key(state->db_conn, state->user_id, k)) {
            send_response(state, "OK", "Key updated");
        }
    }
    // ------------------------------------------------------------------
    // 21. ПОЛУЧИТЬ ГРУППОВЫЕ КЛЮЧИ (для E2EE)
    else if (strcmp(token, "GET_GROUP_KEYS") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *k = db_get_group_keys(state->db_conn, gid);
        send_response(state, "GROUP_KEYS", k);
        if (k) free(k);
    }
    // ------------------------------------------------------------------
    // 22. ПОЛУЧИТЬ ПУБЛИЧНЫЙ КЛЮЧ ПОЛЬЗОВАТЕЛЯ
    else if (strcmp(token, "GET_PUBLIC_KEY") == 0) {
        char *target_user = strtok_r(NULL, " \t", &saveptr);
        if (target_user) {
            int uid = db_get_user_id(state->db_conn, target_user);
            if (uid > 0) {
                char *pubkey = db_get_public_key(state->db_conn, uid);
                if (pubkey && strlen(pubkey) > 0) {
                    size_t len = strlen(target_user) + strlen(pubkey) + 32;
                    char *resp = malloc(len);
                    snprintf(resp, len, "%s %s", target_user, pubkey);
                    send_response(state, "PUBLIC_KEY", resp);
                    free(resp);
                    free(pubkey);
                } else {
                    char resp[128]; 
                    snprintf(resp, sizeof(resp), "%s NONE", target_user);
                    send_response(state, "PUBLIC_KEY", resp);
                    if (pubkey) free(pubkey);
                }
            } else {
                char resp[128]; 
                snprintf(resp, sizeof(resp), "%s NONE", target_user);
                send_response(state, "PUBLIC_KEY", resp);
            }
        }
    }
}

/*
 * Обработчик для обычных TCP-подключений (не WebSocket).
 * Вызывается из пула потоков, работает синхронно с блокирующим чтением.
 */
void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg;
    client_state_t state; 
    
    memset(&state, 0, sizeof(state));
    state.fd = client_fd;
    pthread_mutex_init(&state.write_lock, NULL);
    
    // Создаём отдельное подключение к БД для этого клиента
    state.db_conn = db_connect(config.db_conninfo);
    if (!state.db_conn) { 
        close(client_fd); 
        return NULL; 
    }
    
    send_response(&state, "WELCOME", "Messenger Server v1.0");
    char buffer[4096]; 
    ssize_t n;
    
    // Основной цикл: читаем строки из сокета
    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) {
        buffer[n] = '\0';
        // В протоколе команды заканчиваются \r\n, обрезаем
        char *nl = strpbrk(buffer, "\r\n"); 
        if (nl) *nl = '\0';
        process_command(&state, buffer);
    }
    
    // Клиент отключился: очистка
    if (state.user_id != 0) {
        remove_active_user(state.user_id);
        char q[128]; 
        snprintf(q, 128, "UPDATE users SET status = 'offline' WHERE id = %d", state.user_id);
        PQexec(state.db_conn, q);
    }
    
    db_disconnect(state.db_conn); 
    close(client_fd); 
    pthread_mutex_destroy(&state.write_lock);
    return NULL;
}