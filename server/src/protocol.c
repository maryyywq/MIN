// =====================================================
// protocol.c - обработка клиентских команд (TCP и WS)
// =====================================================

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

#include "protocol.h"
#include "db.h"
#include "logger.h"
#include "config.h"
#include "ws_server.h"

#define BUFFER_SIZE (256 * 1024)   // 256 КБ для команд (JSON профиля может быть больше, но мы используем динамику)

extern server_config_t config;

// Фрагментированная отправка для WebSocket
static void send_ws_fragmented(struct lws *wsi, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        size_t chunk = len - sent;
        if (chunk > 8192) chunk = 8192;
        int flags = LWS_WRITE_TEXT;
        if (sent > 0) flags |= LWS_WRITE_CONTINUATION;
        if (sent + chunk >= len) flags &= ~LWS_WRITE_NO_FIN; // финальный фрейм

        unsigned char *buf = malloc(LWS_PRE + chunk);
        if (!buf) {
            logger_write("malloc failed in send_ws_fragmented");
            return;
        }
        memcpy(buf + LWS_PRE, data + sent, chunk);
        int written = lws_write(wsi, buf + LWS_PRE, chunk, flags);
        free(buf);
        if (written < 0) {
            logger_write("lws_write failed (error %d)", written);
            break;
        }
        sent += written;
    }
}

static void send_raw(client_state_t *state, const char *data, size_t len) {
    if (state->fd != -1) {
        send(state->fd, data, len, 0);
    } else if (state->wsi) {
        unsigned char *buf = malloc(LWS_PRE + len);
        if (!buf) {
            logger_write("malloc failed in send_raw");
            return;
        }
        memcpy(buf + LWS_PRE, data, len);
        int written = lws_write(state->wsi, buf + LWS_PRE, len, LWS_WRITE_TEXT);
        free(buf);
        if (written < 0) {
            logger_write("lws_write failed (error %d)", written);
        }
    }
}

void send_response(client_state_t *state, const char *status, const char *message) {
    char buffer[BUFFER_SIZE];
    int len = snprintf(buffer, sizeof(buffer), "%s %s\n", status, message);
    if (len < 0 || len >= (int)sizeof(buffer)) {
        logger_write("send_response: snprintf overflow");
        return;
    }
    send_raw(state, buffer, len);
}

void send_multiline(client_state_t *state, const char *data) {
    send_raw(state, data, strlen(data));
    send_raw(state, "\n", 1);
}

void process_command(client_state_t *state, char *cmd) {
    char *end = cmd + strlen(cmd) - 1;
    while (end >= cmd && isspace(*end)) *end-- = '\0';

    char *saveptr;
    char *token = strtok_r(cmd, " \t", &saveptr);
    if (!token) return;

    for (char *p = token; *p; p++) *p = toupper(*p);

    // ---------- REGISTER ----------
    if (strcmp(token, "REGISTER") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        char *pubkey = strtok_r(NULL, "", &saveptr);
        if (!login || !pass) {
            send_response(state, "ERROR", "Usage: REGISTER <login> <password> [public_key]");
            return;
        }
        if (db_register_user(state->db_conn, login, pass, pubkey)) {
            send_response(state, "OK", "Registration successful");
            db_log_event(state->db_conn, "user_register", 0, NULL, login);
        } else {
            send_response(state, "ERROR", "Registration failed");
        }
    }
    // ---------- LOGIN ----------
    else if (strcmp(token, "LOGIN") == 0) {
        if (state->user_id != 0) {
            send_response(state, "ERROR", "Already logged in");
            return;
        }
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        if (!login || !pass) {
            send_response(state, "ERROR", "Usage: LOGIN <login> <password>");
            return;
        }
        int uid = db_check_credentials(state->db_conn, login, pass);
        if (uid > 0) {
            state->user_id = uid;
            strncpy(state->login, login, sizeof(state->login)-1);
            if (state->wsi != NULL) {
                add_active_user(uid, state->wsi);
            }
            // Отправляем ID пользователя в ответе
            char resp[16];
            snprintf(resp, sizeof(resp), "%d", uid);
            send_response(state, "OK", resp);
            db_log_event(state->db_conn, "user_login", uid, NULL, NULL);
            char query[128];
            snprintf(query, sizeof(query), 
                     "UPDATE users SET last_seen = NOW(), status = 'online' WHERE id = %d", uid);
            PQexec(state->db_conn, query);
        } else {
            send_response(state, "ERROR", "Invalid credentials");
        }
    }
    // ---------- LOGOUT ----------
    else if (strcmp(token, "LOGOUT") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        db_log_event(state->db_conn, "user_logout", state->user_id, NULL, NULL);
        char query[128];
        snprintf(query, sizeof(query), 
                 "UPDATE users SET status = 'offline' WHERE id = %d", state->user_id);
        PQexec(state->db_conn, query);
        state->user_id = 0;
        state->login[0] = '\0';
        send_response(state, "OK", "Logged out");
    }
    // ---------- GET_CHATS ----------
    else if (strcmp(token, "GET_CHATS") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *json = db_get_chats(state->db_conn, state->user_id);
        if (json) {
            char *response = malloc(strlen(json) + 10);
            sprintf(response, "CHATS %s", json);
            send_raw(state, response, strlen(response));
            send_raw(state, "\n", 1);
            free(response);
            free(json);
        } else {
            send_response(state, "ERROR", "Failed to get chats");
        }
    }
    // ---------- CREATE_CHAT ----------
    else if (strcmp(token, "CREATE_CHAT") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *username = strtok_r(NULL, " ", &saveptr);
        if (!username) {
            send_response(state, "ERROR", "Usage: CREATE_CHAT <username>");
            return;
        }
        int other_id = db_get_user_id(state->db_conn, username);
        if (other_id == 0) {
            send_response(state, "ERROR", "User not found");
            return;
        }
        int chat_id = db_create_private_chat_if_not_exists(state->db_conn, state->user_id, other_id);
        if (chat_id == 0) {
            send_response(state, "ERROR", "Failed to create chat");
            return;
        }

        char response[32];
        snprintf(response, sizeof(response), "%d", chat_id);
        send_response(state, "CHAT_ID", response);

        // Уведомить инициатора обновлённым списком чатов
        char *initiator_chats = db_get_chats(state->db_conn, state->user_id);
        if (initiator_chats) {
            char *buf = malloc(strlen(initiator_chats) + 10);
            sprintf(buf, "CHATS %s", initiator_chats);
            send_raw(state, buf, strlen(buf));
            send_raw(state, "\n", 1);
            free(buf);
            free(initiator_chats);
        }

        // Уведомить второго пользователя, если он онлайн
        struct lws *other_wsi = get_wsi_by_user_id(other_id);
        if (other_wsi) {
            // Отправить ему новый чат
            char notif[256];
            snprintf(notif, sizeof(notif), "%s", state->login);
            send_response((client_state_t*)lws_wsi_user(other_wsi), "NEW_CHAT", notif);
            // Отправить обновлённый список чатов
            PGconn *other_conn = ((client_state_t*)lws_wsi_user(other_wsi))->db_conn;
            char *other_chats = db_get_chats(other_conn, other_id);
            if (other_chats) {
                char *buf = malloc(strlen(other_chats) + 10);
                sprintf(buf, "CHATS %s", other_chats);
                send_raw((client_state_t*)lws_wsi_user(other_wsi), buf, strlen(buf));
                send_raw((client_state_t*)lws_wsi_user(other_wsi), "\n", 1);
                free(buf);
                free(other_chats);
            }
        }
    }
    // ---------- SEND ----------
    else if (strcmp(token, "SEND") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *recipient = strtok_r(NULL, " \t", &saveptr);
        if (!recipient) {
            send_response(state, "ERROR", "Usage: SEND <recipient> <encrypted_message>");
            return;
        }
        char *message = saveptr;
        if (!message || *message == '\0') {
            send_response(state, "ERROR", "Message cannot be empty");
            return;
        }
        int recip_id = db_get_user_id(state->db_conn, recipient);
        if (recip_id == 0) {
            send_response(state, "ERROR", "Recipient not found");
            return;
        }
        if (recip_id == state->user_id) {
            send_response(state, "ERROR", "Cannot send message to yourself");
            return;
        }

        int sent_msg_id = db_save_private_message(state->db_conn, state->user_id, recip_id, message);
        if (sent_msg_id > 0) {
            // Подтверждение отправителю с ID сообщения
            char msg_id_str[16];
            snprintf(msg_id_str, sizeof(msg_id_str), "%d", sent_msg_id);
            send_response(state, "SENT", msg_id_str);

            // Уведомить получателя (если онлайн) о новом сообщении
            struct lws *recip_wsi = get_wsi_by_user_id(recip_id);
            if (recip_wsi) {
                client_state_t *recip_state = (client_state_t *)lws_wsi_user(recip_wsi);
                if (recip_state) {
                    char notif[128];
                    snprintf(notif, sizeof(notif), "%s", state->login);
                    send_response(recip_state, "NEW_MESSAGE", notif);
                }
            }
        } else {
            send_response(state, "ERROR", "Failed to save message");
        }
    }
    // ---------- DELETE_MESSAGE ----------
    else if (strcmp(token, "DELETE_MESSAGE") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *msg_id_str = strtok_r(NULL, " ", &saveptr);
        if (!msg_id_str) {
            send_response(state, "ERROR", "Usage: DELETE_MESSAGE <id>");
            return;
        }
        int msg_id = atoi(msg_id_str);

        // Проверим, что пользователь имеет доступ к сообщению (участник того же чата)
        char check[256];
        snprintf(check, sizeof(check),
                "SELECT m.chat_type, m.chat_id FROM messages m "
                "JOIN private_chats pc ON (m.chat_type = 'private' AND m.chat_id = pc.id) "
                "WHERE m.id = %d AND (pc.user1_id = %d OR pc.user2_id = %d)",
                msg_id, state->user_id, state->user_id);
        PGresult *check_res = PQexec(state->db_conn, check);
        if (PQresultStatus(check_res) != PGRES_TUPLES_OK || PQntuples(check_res) == 0) {
            // Нет прав или сообщение не существует
            send_response(state, "ERROR", "Cannot delete this message");
            PQclear(check_res);
            return;
        }
        char *chat_type_str = PQgetvalue(check_res, 0, 0);
        int chat_id = atoi(PQgetvalue(check_res, 0, 1));
        PQclear(check_res);

        // Выполняем удаление
        if (db_delete_message_any(state->db_conn, msg_id)) {
            send_response(state, "OK", "Message deleted");

            // Уведомляем собеседника
            if (strcmp(chat_type_str, "private") == 0) {
                int other_uid;
                char other_query[128];
                snprintf(other_query, sizeof(other_query),
                        "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END "
                        "FROM private_chats WHERE id = %d", state->user_id, chat_id);
                PGresult *other_res = PQexec(state->db_conn, other_query);
                if (PQresultStatus(other_res) == PGRES_TUPLES_OK && PQntuples(other_res) > 0) {
                    other_uid = atoi(PQgetvalue(other_res, 0, 0));
                    struct lws *other_wsi = get_wsi_by_user_id(other_uid);
                    if (other_wsi) {
                        char notif[32];
                        snprintf(notif, sizeof(notif), "%d", msg_id);
                        send_response((client_state_t*)lws_wsi_user(other_wsi), "MESSAGE_UPDATED", notif);
                    }
                }
                PQclear(other_res);
            }
        } else {
            send_response(state, "ERROR", "Could not delete message");
        }
    }
    // ---------- EDIT_MESSAGE ----------
    else if (strcmp(token, "EDIT_MESSAGE") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *msg_id_str = strtok_r(NULL, " ", &saveptr);
        char *new_content = saveptr;
        if (!msg_id_str || !new_content || strlen(new_content) == 0) {
            send_response(state, "ERROR", "Usage: EDIT_MESSAGE <id> <new_content>");
            return;
        }
        int msg_id = atoi(msg_id_str);
        if (db_edit_message(state->db_conn, msg_id, state->user_id, new_content)) {
            send_response(state, "OK", "Message edited");

            // --- УВЕДОМЛЕНИЕ СОБЕСЕДНИКУ ---
            char info_query[128];
            snprintf(info_query, sizeof(info_query), "SELECT chat_type, chat_id FROM messages WHERE id = %d", msg_id);
            PGresult *info_res = PQexec(state->db_conn, info_query);
            if (PQresultStatus(info_res) == PGRES_TUPLES_OK && PQntuples(info_res) > 0) {
                char *chat_type_str = PQgetvalue(info_res, 0, 0);
                int chat_id = atoi(PQgetvalue(info_res, 0, 1));
                PQclear(info_res);

                if (strcmp(chat_type_str, "private") == 0) {
                    snprintf(info_query, sizeof(info_query),
                            "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END AS other_id "
                            "FROM private_chats WHERE id = %d",
                            state->user_id, chat_id);
                    info_res = PQexec(state->db_conn, info_query);
                    if (PQresultStatus(info_res) == PGRES_TUPLES_OK && PQntuples(info_res) > 0) {
                        int other_uid = atoi(PQgetvalue(info_res, 0, 0));
                        struct lws *other_wsi = get_wsi_by_user_id(other_uid);
                        if (other_wsi) {
                            char notif[32];
                            snprintf(notif, sizeof(notif), "%d", msg_id);
                            send_response((client_state_t*)lws_wsi_user(other_wsi), "MESSAGE_UPDATED", notif);
                        }
                        PQclear(info_res);
                    } else {
                        PQclear(info_res);
                    }
                }
            } else {
                PQclear(info_res);
            }
            // ---------------------------------
        } else {
            send_response(state, "ERROR", "Could not edit message");
        }
    }
    // ---------- HISTORY ----------
    else if (strcmp(token, "HISTORY") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *other = strtok_r(NULL, " \t", &saveptr);
        if (!other) {
            send_response(state, "ERROR", "Usage: HISTORY <user> [limit]");
            return;
        }
        char *limit_str = strtok_r(NULL, " \t", &saveptr);
        int limit = limit_str ? atoi(limit_str) : 50;
        if (limit <= 0) limit = 50;

        int other_id = db_get_user_id(state->db_conn, other);
        if (other_id == 0) {
            send_response(state, "ERROR", "User not found");
            return;
        }
        char *history = db_get_private_history(state->db_conn, state->user_id, other_id, limit);
        if (history) {
            char *response = malloc(strlen(history) + 15);
            sprintf(response, "HISTORY %s", history);
            send_raw(state, response, strlen(response));
            send_raw(state, "\n", 1);
            free(response);
            free(history);
        } else {
            send_response(state, "ERROR", "Failed to retrieve history");
        }
    }
    // ---------- STATUS ----------
    else if (strcmp(token, "STATUS") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *new_status = strtok_r(NULL, " \t", &saveptr);
        if (!new_status) {
            send_response(state, "ERROR", "Usage: STATUS <online|offline|away|busy>");
            return;
        }
        char query[256];
        snprintf(query, sizeof(query), 
                 "UPDATE users SET status = '%s' WHERE id = %d", 
                 new_status, state->user_id);
        PGresult *res = PQexec(state->db_conn, query);
        if (PQresultStatus(res) == PGRES_COMMAND_OK) {
            send_response(state, "OK", "Status updated");
        } else {
            send_response(state, "ERROR", "Failed to update status");
        }
        PQclear(res);
    }
    // ---------- GET_PUBLIC_KEY ----------
    else if (strcmp(token, "GET_PUBLIC_KEY") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *username = strtok_r(NULL, " \t", &saveptr);
        if (!username) {
            send_response(state, "ERROR", "Usage: GET_PUBLIC_KEY <username>");
            return;
        }
        int user_id = db_get_user_id(state->db_conn, username);
        if (user_id == 0) {
            send_response(state, "ERROR", "User not found");
            return;
        }
        char *public_key = db_get_public_key(state->db_conn, user_id);
        if (public_key) {
            char response[BUFFER_SIZE];
            snprintf(response, sizeof(response), "%s %s", username, public_key);
            send_response(state, "PUBLIC_KEY", response);
            free(public_key);
        } else {
            send_response(state, "ERROR", "Public key not found");
        }
    }
    // ---------- UPDATE_PUBLIC_KEY ----------
    else if (strcmp(token, "UPDATE_PUBLIC_KEY") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *new_key = strtok_r(NULL, "", &saveptr);
        if (!new_key || strlen(new_key) == 0) {
            send_response(state, "ERROR", "Usage: UPDATE_PUBLIC_KEY <new_key>");
            return;
        }
        if (db_update_public_key(state->db_conn, state->user_id, new_key)) {
            send_response(state, "OK", "Public key updated");
        } else {
            send_response(state, "ERROR", "Failed to update public key");
        }
    }
    // ---------- SEARCH_USERS ----------
    else if (strcmp(token, "SEARCH_USERS") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *query = strtok_r(NULL, "", &saveptr);
        if (!query || strlen(query) < 2) {
            send_response(state, "ERROR", "Search query too short");
            return;
        }
        char *json = db_search_users(state->db_conn, query, state->user_id);
        if (json) {
            send_response(state, "SEARCH_RESULT", "");
            send_multiline(state, json);
            free(json);
        } else {
            send_response(state, "ERROR", "Search failed");
        }
    }
    // ---------- GET_PROFILE ----------
    else if (strcmp(token, "GET_PROFILE") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *profile = db_get_profile(state->db_conn, state->user_id);
        if (profile) {
            char *response = malloc(strlen(profile) + 20);
            sprintf(response, "PROFILE %s", profile);
            send_raw(state, response, strlen(response));
            send_raw(state, "\n", 1);
            free(response);
            free(profile);
        } else {
            send_response(state, "ERROR", "Could not fetch profile");
        }
    }
    // ---------- UPDATE_PROFILE ----------
    else if (strcmp(token, "UPDATE_PROFILE") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *display_name = NULL;
        char *avatar = NULL;
        char *part;
        while ((part = strtok_r(NULL, " ", &saveptr)) != NULL) {
            if (strcmp(part, "DISPLAY_NAME") == 0) {
                display_name = strtok_r(NULL, "\"", &saveptr);
            } else if (strcmp(part, "AVATAR") == 0) {
                avatar = strtok_r(NULL, "\"", &saveptr);
            }
        }
        if (db_update_profile(state->db_conn, state->user_id, display_name, avatar)) {
            send_response(state, "OK", "Profile updated");
        } else {
            send_response(state, "ERROR", "Profile update failed");
        }
    }
    // ---------- CHANGE_PASSWORD ----------
    else if (strcmp(token, "CHANGE_PASSWORD") == 0) {
        if (state->user_id == 0) {
            send_response(state, "ERROR", "Not logged in");
            return;
        }
        char *old_pass = strtok_r(NULL, " ", &saveptr);
        char *new_pass = strtok_r(NULL, " ", &saveptr);
        if (!old_pass || !new_pass) {
            send_response(state, "ERROR", "Usage: CHANGE_PASSWORD <old> <new>");
            return;
        }
        if (db_change_password(state->db_conn, state->user_id, old_pass, new_pass)) {
            send_response(state, "OK", "Password changed");
        } else {
            send_response(state, "ERROR", "Invalid current password or update failed");
        }
    }
    // ---------- EXIT ----------
    else if (strcmp(token, "EXIT") == 0) {
        send_response(state, "BYE", "Connection closed");
    }
    else {
        send_response(state, "ERROR", "Unknown command");
    }
}

void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg;
    client_state_t state;
    memset(&state, 0, sizeof(state));
    state.fd = client_fd;
    state.wsi = NULL;

    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    char client_ip[INET_ADDRSTRLEN] = "unknown";
    if (getpeername(client_fd, (struct sockaddr*)&addr, &addr_len) == 0) {
        inet_ntop(AF_INET, &addr.sin_addr, client_ip, sizeof(client_ip));
    }

    state.db_conn = db_connect(config.db_conninfo);
    if (!state.db_conn) {
        const char *err = "ERROR Database connection failed\n";
        send(client_fd, err, strlen(err), 0);
        close(client_fd);
        return NULL;
    }

    logger_write("[fd=%d, ip=%s] New connection", client_fd, client_ip);
    send_response(&state, "WELCOME", "Messenger Server v1.0");

    char buffer[BUFFER_SIZE];
    ssize_t n;

    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) {
        buffer[n] = '\0';
        char *nl = strpbrk(buffer, "\r\n");
        if (nl) *nl = '\0';

        logger_write("[fd=%d, user=%s, ip=%s] CMD: %s", 
                     client_fd, 
                     state.login[0] ? state.login : "<anon>", 
                     client_ip, 
                     buffer);

        process_command(&state, buffer);
        if (strncasecmp(buffer, "EXIT", 4) == 0) break;
    }

    if (n == 0) {
        logger_write("[fd=%d, ip=%s] Client disconnected", client_fd, client_ip);
    } else if (n < 0) {
        logger_write("[fd=%d, ip=%s] recv error: %s", client_fd, client_ip, strerror(errno));
    }

    if (state.user_id != 0) {
        db_log_event(state.db_conn, "user_logout", state.user_id, client_ip, "connection closed");
        char query[128];
        snprintf(query, sizeof(query), 
                 "UPDATE users SET status = 'offline', last_seen = NOW() WHERE id = %d", 
                 state.user_id);
        PQexec(state.db_conn, query);
    }
    db_disconnect(state.db_conn);
    close(client_fd);
    return NULL;
}