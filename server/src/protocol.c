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
#include <sys/stat.h>

#include "protocol.h"
#include "db.h"
#include "logger.h"
#include "config.h"
#include "ws_server.h"

#define BUFFER_SIZE (256 * 1024)

extern server_config_t config;

// --- ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ ---

// Сохранение аватара из Base64 в физический файл
char* save_avatar_to_file(int id, const char* prefix, const char* base64_data) {
    if (!base64_data || strlen(base64_data) < 10) return NULL;
    mkdir("uploads", 0777);
    const char *data_start = strstr(base64_data, "base64,");
    if (data_start) data_start += 7; 
    else data_start = base64_data;
    char filename[256]; 
    snprintf(filename, sizeof(filename), "uploads/%s_%d.png", prefix, id);
    FILE *f = fopen(filename, "wb");
    if (!f) return NULL;
    fprintf(f, "%s", data_start);
    fclose(f);
    char *res = malloc(512); 
    if (res) snprintf(res, 512, "/%s", filename); 
    return res;
}

// Рассылка уведомления об обновлении сообщения всем участникам чата
void broadcast_message_update(PGconn *db, int msg_id, int sender_id) {
    char query[512];
    snprintf(query, sizeof(query), "SELECT chat_type, chat_id FROM messages WHERE id = %d", msg_id);
    PGresult *res = PQexec(db, query);
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res); return;
    }
    char *ctype = strdup(PQgetvalue(res, 0, 0));
    int cid = atoi(PQgetvalue(res, 0, 1));
    PQclear(res);
    char notif[64]; snprintf(notif, sizeof(notif), "%d", msg_id);
    if (strcmp(ctype, "private") == 0) {
        snprintf(query, 512, "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END FROM private_chats WHERE id = %d", sender_id, cid);
        PGresult *res2 = PQexec(db, query);
        if (PQresultStatus(res2) == PGRES_TUPLES_OK && PQntuples(res2) > 0) {
            int target_id = atoi(PQgetvalue(res2, 0, 0));
            struct lws *owsi = get_wsi_by_user_id(target_id);
            if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
        }
        PQclear(res2);
    } else {
        char *m_json = db_get_group_members(db, cid);
        if (m_json) {
            char *p = m_json;
            while (*p) {
                if (isdigit(*p)) {
                    int uid = atoi(p);
                    if (uid != sender_id) {
                        struct lws *owsi = get_wsi_by_user_id(uid);
                        if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "MESSAGE_UPDATED", notif);
                    }
                    while (isdigit(*p)) p++;
                } else p++;
            }
            free(m_json);
        }
    }
    free(ctype);
}

static void send_raw(client_state_t *state, const char *data, size_t len) {
    if (state->fd != -1) {
        size_t total = 0;
        while (total < len) {
            ssize_t s = send(state->fd, data + total, len - total, 0);
            if (s <= 0) break;
            total += s;
        }
    } else if (state->wsi) {
        unsigned char *buf = malloc(LWS_PRE + len);
        if (!buf) return;
        memcpy(buf + LWS_PRE, data, len);
        lws_write(state->wsi, buf + LWS_PRE, len, LWS_WRITE_TEXT);
        free(buf);
    }
}

void send_response(client_state_t *state, const char *status, const char *message) {
    if (!message) message = "";
    size_t len = strlen(status) + strlen(message) + 10;
    char *tmp = malloc(len);
    if (!tmp) return;
    int actual = snprintf(tmp, len, "%s %s\n", status, message);
    send_raw(state, tmp, actual);
    free(tmp);
}

void process_command(client_state_t *state, char *cmd) {
    char *end = cmd + strlen(cmd) - 1;
    while (end >= cmd && isspace(*end)) *end-- = '\0';
    char *saveptr;
    char *token = strtok_r(cmd, " \t", &saveptr);
    if (!token) return;
    for (char *p = token; *p; p++) *p = toupper(*p);

    if (strcmp(token, "REGISTER") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        char *pubkey = strtok_r(NULL, "", &saveptr);
        if (login && pass && db_register_user(state->db_conn, login, pass, pubkey)) send_response(state, "OK", "Registration successful");
        else send_response(state, "ERROR", "Registration failed");
    }
    else if (strcmp(token, "LOGIN") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        int uid = db_check_credentials(state->db_conn, login, pass);
        if (uid > 0) {
            state->user_id = uid;
            strncpy(state->login, login, sizeof(state->login)-1);
            if (state->wsi) add_active_user(uid, state->wsi);
            char resp[16]; snprintf(resp, 16, "%d", uid);
            send_response(state, "OK", resp);
            char q[128]; snprintf(q, 128, "UPDATE users SET status = 'online' WHERE id = %d", uid);
            PQexec(state->db_conn, q);
        } else send_response(state, "ERROR", "Invalid credentials");
    }
    else if (strcmp(token, "UPDATE_PROFILE") == 0) {
        if (state->user_id == 0) return;
        char *display_name = NULL, *avatar_b64 = NULL, *part;
        while ((part = strtok_r(NULL, " ", &saveptr)) != NULL) {
            if (strcmp(part, "DISPLAY_NAME") == 0) display_name = strtok_r(NULL, "\"", &saveptr);
            else if (strcmp(part, "AVATAR") == 0) avatar_b64 = strtok_r(NULL, "\"", &saveptr);
        }
        char *avatar_path = avatar_b64 ? save_avatar_to_file(state->user_id, "user", avatar_b64) : NULL;
        if (db_update_profile(state->db_conn, state->user_id, display_name, avatar_path)) send_response(state, "OK", "Profile updated");
        else send_response(state, "ERROR", "Update failed");
        if (avatar_path) free(avatar_path);
    }
    else if (strcmp(token, "SEND") == 0) {
        if (state->user_id == 0) return;
        char *recipient = strtok_r(NULL, " \t", &saveptr);
        int reply_id = 0;
        char *content = saveptr;
        if (saveptr && strncmp(saveptr, "REPLY_TO ", 9) == 0) {
            saveptr += 9; reply_id = atoi(saveptr);
            while (*saveptr && *saveptr != ' ') saveptr++;
            content = (*saveptr == ' ') ? saveptr + 1 : "";
        }
        int rid = db_get_user_id(state->db_conn, recipient);
        int mid = db_save_private_message(state->db_conn, state->user_id, rid, content, reply_id);
        if (mid > 0) {
            char r[16]; snprintf(r, 16, "%d", mid); send_response(state, "SENT", r);
            struct lws *owsi = get_wsi_by_user_id(rid);
            if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "NEW_MESSAGE", state->login);
        }
    }
    else if (strcmp(token, "DELETE_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        char *msg_id_s = strtok_r(NULL, " ", &saveptr);
        if (!msg_id_s) return;
        int msg_id = atoi(msg_id_s);
        char cq[128]; snprintf(cq, 128, "SELECT sender_id, deleted FROM messages WHERE id = %d", msg_id);
        PGresult *cr = PQexec(state->db_conn, cq);
        if (PQresultStatus(cr) == PGRES_TUPLES_OK && PQntuples(cr) > 0) {
            int auth = atoi(PQgetvalue(cr, 0, 0));
            int is_del = strcmp(PQgetvalue(cr, 0, 1), "t") == 0;
            PQclear(cr);
            if (is_del) { send_response(state, "ERROR", "Already deleted"); return; }
            if (auth == state->user_id) {
                if (db_delete_message_any(state->db_conn, msg_id)) {
                    send_response(state, "OK", "Deleted");
                    broadcast_message_update(state->db_conn, msg_id, state->user_id);
                }
            } else send_response(state, "ERROR", "Not yours");
        } else { PQclear(cr); send_response(state, "ERROR", "Not found"); }
    }
    else if (strcmp(token, "EDIT_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        int msg_id = atoi(strtok_r(NULL, " ", &saveptr));
        if (db_edit_message(state->db_conn, msg_id, state->user_id, saveptr)) {
            send_response(state, "OK", "Edited");
            broadcast_message_update(state->db_conn, msg_id, state->user_id);
        } else send_response(state, "ERROR", "Failed");
    }
    else if (strcmp(token, "UPDATE_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *new_name = NULL, *avatar_b64 = NULL, *part;
        while ((part = strtok_r(NULL, " ", &saveptr)) != NULL) {
            if (strcmp(part, "NAME") == 0) new_name = strtok_r(NULL, "\"", &saveptr);
            else if (strcmp(part, "AVATAR") == 0) avatar_b64 = strtok_r(NULL, "\"", &saveptr);
        }
        char *avatar_path = avatar_b64 ? save_avatar_to_file(gid, "group", avatar_b64) : NULL;
        if (db_update_group_info(state->db_conn, gid, new_name, avatar_path)) send_response(state, "OK", "Group updated");
        else send_response(state, "ERROR", "Update failed");
        if (avatar_path) free(avatar_path);
    }
    else if (strcmp(token, "CREATE_GROUP") == 0) {
        if (state->user_id == 0) return;
        char *name = strtok_r(NULL, "", &saveptr);
        while (name && *name == ' ') name++;
        int gid = db_create_group(state->db_conn, name, state->user_id);
        if (gid > 0) { 
            db_add_group_member(state->db_conn, gid, state->user_id); 
            char resp[32]; snprintf(resp, 32, "%d", gid); 
            send_response(state, "OK", resp); 
        }
        else send_response(state, "ERROR", "Failed");
    }
    else if (strcmp(token, "SEND_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        int reply_id = 0;
        char *content = saveptr;
        if (saveptr && strncmp(saveptr, "REPLY_TO ", 9) == 0) {
            saveptr += 9; reply_id = atoi(saveptr);
            while (*saveptr && *saveptr != ' ') saveptr++;
            content = (*saveptr == ' ') ? saveptr + 1 : "";
        }
        int mid = db_save_group_message(state->db_conn, gid, state->user_id, content, reply_id);
        if (mid > 0) {
            char r[16]; snprintf(r, 16, "%d", mid); send_response(state, "GROUP_MESSAGE_SENT", r);
            char *m_json = db_get_group_members(state->db_conn, gid);
            if (m_json) {
                char *p = m_json;
                while (*p) {
                    if (isdigit(*p)) {
                        int uid = atoi(p);
                        if (uid != state->user_id) {
                            struct lws *owsi = get_wsi_by_user_id(uid);
                            if (owsi) {
                                size_t n_len = strlen(content) + 128;
                                char *n = malloc(n_len);
                                snprintf(n, n_len, "%d %s %s", gid, state->login, content);
                                send_response((client_state_t*)lws_wsi_user(owsi), "GROUP_NEW_MESSAGE", n);
                                free(n);
                            }
                        }
                        while (isdigit(*p)) p++;
                    } else p++;
                }
                free(m_json);
            }
        }
    }
    else if (strcmp(token, "GET_CHATS") == 0) {
        char *json = db_get_chats(state->db_conn, state->user_id);
        send_response(state, "CHATS", json);
        if (json) free(json);
    }
    else if (strcmp(token, "GROUP_HISTORY") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *json = db_get_group_history(state->db_conn, gid, 50);
        send_response(state, "GROUP_HISTORY", json);
        if (json) free(json);
    }
    else if (strcmp(token, "HISTORY") == 0) {
        char *other = strtok_r(NULL, " \t", &saveptr);
        int other_id = db_get_user_id(state->db_conn, other);
        char *json = db_get_private_history(state->db_conn, state->user_id, other_id, 50);
        send_response(state, "HISTORY", json);
        if (json) free(json);
    }
    else if (strcmp(token, "SEARCH_USERS") == 0) {
        char *q = strtok_r(NULL, "", &saveptr);
        char *json = db_search_users(state->db_conn, q, state->user_id);
        send_response(state, "SEARCH_RESULT", json);
        if (json) free(json);
    }
    else if (strcmp(token, "GET_PROFILE") == 0) {
        char *json = db_get_profile(state->db_conn, state->user_id);
        send_response(state, "PROFILE", json);
        if (json) free(json);
    }
    else if (strcmp(token, "EXIT") == 0) send_response(state, "BYE", "Goodbye");
    else if (strcmp(token, "UPDATE_PUBLIC_KEY") == 0) {
        char *k = strtok_r(NULL, "", &saveptr);
        if (k && db_update_public_key(state->db_conn, state->user_id, k)) send_response(state, "OK", "Key updated");
    }
    else if (strcmp(token, "GET_GROUP_KEYS") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *k = db_get_group_keys(state->db_conn, gid);
        send_response(state, "GROUP_KEYS", k);
        if (k) free(k);
    }
}

void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg;
    client_state_t state; memset(&state, 0, sizeof(state));
    state.fd = client_fd;
    state.db_conn = db_connect(config.db_conninfo);
    if (!state.db_conn) { close(client_fd); return NULL; }
    send_response(&state, "WELCOME", "Messenger Server v1.0");
    char buffer[4096]; ssize_t n;
    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) {
        buffer[n] = '\0';
        char *nl = strpbrk(buffer, "\r\n"); if (nl) *nl = '\0';
        process_command(&state, buffer);
    }
    if (state.user_id != 0) remove_active_user(state.user_id);
    db_disconnect(state.db_conn); close(client_fd); return NULL;
}