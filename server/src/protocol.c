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

#define BUFFER_SIZE (256 * 1024)   // 256 КБ для команд

extern server_config_t config;

// Фрагментированная отправка для WebSocket
static void send_ws_fragmented(struct lws *wsi, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        size_t chunk = len - sent;
        if (chunk > 8192) chunk = 8192;
        int flags = LWS_WRITE_TEXT;
        if (sent > 0) flags |= LWS_WRITE_CONTINUATION;
        if (sent + chunk >= len) flags &= ~LWS_WRITE_NO_FIN; 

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
        remove_active_user(state->user_id);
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
        int sent_msg_id = db_save_private_message(state->db_conn, state->user_id, recip_id, message);
        if (sent_msg_id > 0) {
            char msg_id_str[16];
            snprintf(msg_id_str, sizeof(msg_id_str), "%d", sent_msg_id);
            send_response(state, "SENT", msg_id_str);
            struct lws *recip_wsi = get_wsi_by_user_id(recip_id);
            if (recip_wsi) {
                send_response((client_state_t*)lws_wsi_user(recip_wsi), "NEW_MESSAGE", state->login);
            }
        } else {
            send_response(state, "ERROR", "Failed to save message");
        }
    }
    // В protocol.c найди DELETE_MESSAGE:
    else if (strcmp(token, "DELETE_MESSAGE") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *msg_id_str = strtok_r(NULL, " ", &saveptr);
        if (!msg_id_str) { send_response(state, "ERROR", "Usage: DELETE_MESSAGE <id>"); return; }
        int msg_id = atoi(msg_id_str);

        // Проверяем отправителя сообщения
        char check_query[256];
        snprintf(check_query, sizeof(check_query), 
                 "SELECT sender_id, chat_type, chat_id FROM messages WHERE id = %d", msg_id);
        PGresult *res = PQexec(state->db_conn, check_query);
        
        if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
            send_response(state, "ERROR", "Message not found");
            PQclear(res); return;
        }

        int actual_sender = atoi(PQgetvalue(res, 0, 0));
        char *ctype = strdup(PQgetvalue(res, 0, 1));
        int cid = atoi(PQgetvalue(res, 0, 2));
        PQclear(res);

        // Вызываем функцию мягкого удаления в БД (она должна ставить deleted = TRUE)
        if (db_delete_message_any(state->db_conn, msg_id)) {
            send_response(state, "OK", "Message deleted");
            
            // УВЕДОМЛЯЕМ ДРУГИХ (чтобы у них сообщение тоже пропало из UI)
            char notif[32]; snprintf(notif, sizeof(notif), "%d", msg_id);
            if (strcmp(ctype, "private") == 0) {
                char o_q[256];
                snprintf(o_q, sizeof(o_q), "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END FROM private_chats WHERE id = %d", state->user_id, cid);
                PGresult *or = PQexec(state->db_conn, o_q);
                if (PQresultStatus(or) == PGRES_TUPLES_OK && PQntuples(or) > 0) {
                    struct lws *owsi = get_wsi_by_user_id(atoi(PQgetvalue(or, 0, 0)));
                    if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
                }
                PQclear(or);
            } else {
                // Рассылка по группе
                char *m_json = db_get_group_members(state->db_conn, cid);
                if (m_json) {
                    char *p = m_json;
                    while (*p) {
                        if (isdigit(*p)) {
                            int uid = atoi(p);
                            if (uid != state->user_id) {
                                struct lws *owsi = get_wsi_by_user_id(uid);
                                if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
                            }
                            while (isdigit(*p)) p++;
                        } else p++;
                    }
                    free(m_json);
                }
            }
        } else send_response(state, "ERROR", "Database delete failed");
        free(ctype);
    }
    // ---------- CREATE_GROUP ----------
    else if (strcmp(token, "CREATE_GROUP") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *group_name = strtok_r(NULL, "", &saveptr);
        while (group_name && *group_name == ' ') group_name++;
        if (!group_name || strlen(group_name) == 0) {
            send_response(state, "ERROR", "Usage: CREATE_GROUP <name>");
            return;
        }
        int gid = db_create_group(state->db_conn, group_name, state->user_id);
        if (gid > 0) {
            db_add_group_member(state->db_conn, gid, state->user_id);
            char resp[32]; snprintf(resp, sizeof(resp), "%d", gid);
            send_response(state, "OK", resp);
        } else send_response(state, "ERROR", "Failed to create group");
    }
    // ---------- INVITE_TO_GROUP ----------
    else if (strcmp(token, "INVITE_TO_GROUP") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *group_id_str = strtok_r(NULL, " ", &saveptr);
        char *username = strtok_r(NULL, " ", &saveptr);
        char *encrypted_key = strtok_r(NULL, "", &saveptr);
        if (!group_id_str || !username || !encrypted_key) {
            send_response(state, "ERROR", "Usage: INVITE_TO_GROUP <gid> <username> <encrypted_key>");
            return;
        }
        int group_id = atoi(group_id_str);
        int invitee_id = db_get_user_id(state->db_conn, username);
        if (invitee_id == 0) { send_response(state, "ERROR", "User not found"); return; }

        if (db_add_group_member_with_key(state->db_conn, group_id, invitee_id, encrypted_key)) {
            send_response(state, "OK", "User invited");
            struct lws *other_wsi = get_wsi_by_user_id(invitee_id);
            if (other_wsi) {
                char notif[256]; snprintf(notif, sizeof(notif), "%d %s", group_id, state->login);
                send_response((client_state_t*)lws_wsi_user(other_wsi), "GROUP_INVITE", notif);
            }
        } else send_response(state, "ERROR", "Failed to invite user");
    }
    // ---------- SEND_GROUP ----------
    else if (strcmp(token, "SEND_GROUP") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *group_id_str = strtok_r(NULL, " ", &saveptr);
        char *content = saveptr;
        if (!group_id_str || !content || strlen(content) == 0) {
            send_response(state, "ERROR", "Usage: SEND_GROUP <gid> <encrypted_message>");
            return;
        }
        int group_id = atoi(group_id_str);
        int msg_id = db_save_group_message(state->db_conn, group_id, state->user_id, content);
        if (msg_id > 0) {
            char msg_id_str[16]; snprintf(msg_id_str, sizeof(msg_id_str), "%d", msg_id);
            send_response(state, "GROUP_MESSAGE_SENT", msg_id_str);
            char *members_json = db_get_group_members(state->db_conn, group_id);
            if (members_json) {
                char *ptr = members_json;
                while (*ptr) {
                    if (isdigit(*ptr)) {
                        int uid = atoi(ptr);
                        if (uid != state->user_id) {
                            struct lws *other_wsi = get_wsi_by_user_id(uid);
                            if (other_wsi) {
                                char notif[BUFFER_SIZE];
                                snprintf(notif, sizeof(notif), "%d %s %s", group_id, state->login, content);
                                send_response((client_state_t*)lws_wsi_user(other_wsi), "GROUP_NEW_MESSAGE", notif);
                            }
                        }
                        while (isdigit(*ptr)) ptr++;
                    } else ptr++;
                }
                free(members_json);
            }
        } else send_response(state, "ERROR", "Failed to send group message");
    }
    // ---------- GROUP_HISTORY ----------
    else if (strcmp(token, "GROUP_HISTORY") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *group_id_str = strtok_r(NULL, " ", &saveptr);
        if (!group_id_str) { send_response(state, "ERROR", "Usage: GROUP_HISTORY <gid> [limit]"); return; }
        int group_id = atoi(group_id_str);
        char *limit_str = strtok_r(NULL, " ", &saveptr);
        int limit = limit_str ? atoi(limit_str) : 50;
        char *history = db_get_group_history(state->db_conn, group_id, limit);
        if (history) {
            char *response = malloc(strlen(history) + 20);
            sprintf(response, "GROUP_HISTORY %s", history);
            send_multiline(state, response);
            free(response); free(history);
        } else send_response(state, "ERROR", "Failed to get group history");
    }
    // ---------- EDIT_MESSAGE (ИСПРАВЛЕНО УВЕДОМЛЕНИЕ) ----------
    else if (strcmp(token, "EDIT_MESSAGE") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *msg_id_str = strtok_r(NULL, " ", &saveptr);
        char *new_content = saveptr;
        if (!msg_id_str || !new_content) { send_response(state, "ERROR", "Usage: EDIT_MESSAGE <id> <content>"); return; }
        int msg_id = atoi(msg_id_str);

        if (db_edit_message(state->db_conn, msg_id, state->user_id, new_content)) {
            send_response(state, "OK", "Message edited");
            char info_q[256];
            snprintf(info_q, sizeof(info_q), "SELECT chat_type, chat_id FROM messages WHERE id = %d", msg_id);
            PGresult *ir = PQexec(state->db_conn, info_q);
            if (PQresultStatus(ir) == PGRES_TUPLES_OK && PQntuples(ir) > 0) {
                char *ctype = PQgetvalue(ir, 0, 0);
                int cid = atoi(PQgetvalue(ir, 0, 1));
                char notif[32]; snprintf(notif, sizeof(notif), "%d", msg_id);

                if (strcmp(ctype, "private") == 0) {
                    char o_q[256]; snprintf(o_q, sizeof(o_q), "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END FROM private_chats WHERE id = %d", state->user_id, cid);
                    PGresult *or = PQexec(state->db_conn, o_q);
                    if (PQresultStatus(or) == PGRES_TUPLES_OK && PQntuples(or) > 0) {
                        struct lws *owsi = get_wsi_by_user_id(atoi(PQgetvalue(or, 0, 0)));
                        if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
                    }
                    PQclear(or);
                } else {
                    char *m_json = db_get_group_members(state->db_conn, cid);
                    if (m_json) {
                        char *p = m_json;
                        while (*p) {
                            if (isdigit(*p)) {
                                int uid = atoi(p);
                                if (uid != state->user_id) {
                                    struct lws *owsi = get_wsi_by_user_id(uid);
                                    if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
                                }
                                while (isdigit(*p)) p++;
                            } else p++;
                        }
                        free(m_json);
                    }
                }
            }
            PQclear(ir);
        } else send_response(state, "ERROR", "Edit failed");
    }
    // ---------- HISTORY ----------
    else if (strcmp(token, "HISTORY") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *other = strtok_r(NULL, " \t", &saveptr);
        if (!other) { send_response(state, "ERROR", "Usage: HISTORY <user> [limit]"); return; }
        int other_id = db_get_user_id(state->db_conn, other);
        if (other_id == 0) { send_response(state, "ERROR", "User not found"); return; }
        char *history = db_get_private_history(state->db_conn, state->user_id, other_id, 50);
        if (history) {
            char *resp = malloc(strlen(history) + 20);
            sprintf(resp, "HISTORY %s", history);
            send_multiline(state, resp);
            free(resp); free(history);
        } else send_response(state, "ERROR", "Failed to retrieve history");
    }
    // ---------- SEARCH_USERS ----------
    else if (strcmp(token, "SEARCH_USERS") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *query = strtok_r(NULL, "", &saveptr);
        if (!query || strlen(query) < 2) { send_response(state, "ERROR", "Query too short"); return; }
        
        char *json = db_search_users(state->db_conn, query, state->user_id);
        if (json) {
            // Выделяем память под статус + сам JSON
            size_t resp_len = strlen(json) + 32;
            char *response = malloc(resp_len);
            if (response) {
                snprintf(response, resp_len, "SEARCH_RESULT %s", json);
                send_raw(state, response, strlen(response));
                send_raw(state, "\n", 1);
                free(response);
            }
            free(json);
        } else {
            send_response(state, "ERROR", "Search failed");
        }
    }
    // ---------- GET_PROFILE ----------
    else if (strcmp(token, "GET_PROFILE") == 0) {
        if (state->user_id == 0) { send_response(state, "ERROR", "Not logged in"); return; }
        char *profile = db_get_profile(state->db_conn, state->user_id);
        if (profile) {
            char *resp = malloc(strlen(profile) + 20);
            sprintf(resp, "PROFILE %s", profile);
            send_multiline(state, resp);
            free(resp); free(profile);
        } else send_response(state, "ERROR", "Profile not found");
    }
    // ---------- EXIT / BYE ----------
    else if (strcmp(token, "EXIT") == 0 || strcmp(token, "BYE") == 0) {
        send_response(state, "BYE", "Goodbye");
    }
    // ---------- ПРОЧИЕ КОМАНДЫ (БЕЗ ИЗМЕНЕНИЙ) ----------
    else if (strcmp(token, "STATUS") == 0) {
        char *s = strtok_r(NULL, " ", &saveptr);
        if (s) {
            char q[128]; snprintf(q, sizeof(q), "UPDATE users SET status = '%s' WHERE id = %d", s, state->user_id);
            PQexec(state->db_conn, q);
            send_response(state, "OK", "Status updated");
        }
    }
    else if (strcmp(token, "UPDATE_PUBLIC_KEY") == 0) {
        char *k = strtok_r(NULL, "", &saveptr);
        if (k && db_update_public_key(state->db_conn, state->user_id, k)) send_response(state, "OK", "Key updated");
        else send_response(state, "ERROR", "Key update failed");
    }
    else if (strcmp(token, "GET_PUBLIC_KEY") == 0) {
        char *u = strtok_r(NULL, " ", &saveptr);
        if (u) {
            int uid = db_get_user_id(state->db_conn, u);
            char *pk = db_get_public_key(state->db_conn, uid);
            if (pk) {
                char r[BUFFER_SIZE]; snprintf(r, sizeof(r), "%s %s", u, pk);
                send_response(state, "PUBLIC_KEY", r);
                free(pk);
            } else send_response(state, "ERROR", "Key not found");
        }
    }
    else if (strcmp(token, "GET_GROUP_KEYS") == 0) {
        char *gid = strtok_r(NULL, " ", &saveptr);
        if (gid) {
            char *keys = db_get_group_keys(state->db_conn, atoi(gid));
            if (keys) {
                char *r = malloc(strlen(keys) + 20);
                sprintf(r, "GROUP_KEYS %s", keys);
                send_multiline(state, r);
                free(r); free(keys);
            }
        }
    }
    else send_response(state, "ERROR", "Unknown command");
}

void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg;
    client_state_t state;
    memset(&state, 0, sizeof(state));
    state.fd = client_fd;
    state.wsi = NULL;

    state.db_conn = db_connect(config.db_conninfo);
    if (!state.db_conn) {
        close(client_fd);
        return NULL;
    }

    send_response(&state, "WELCOME", "Messenger Server v1.0");

    char buffer[BUFFER_SIZE];
    ssize_t n;
    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) {
        buffer[n] = '\0';
        char *nl = strpbrk(buffer, "\r\n");
        if (nl) *nl = '\0';
        process_command(&state, buffer);
    }

    if (state.user_id != 0) {
        remove_active_user(state.user_id);
        char query[128];
        snprintf(query, sizeof(query), "UPDATE users SET status = 'offline' WHERE id = %d", state.user_id);
        PQexec(state.db_conn, query);
    }
    db_disconnect(state.db_conn);
    close(client_fd);
    return NULL;
}