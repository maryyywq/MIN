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

extern server_config_t config;

static const char base64_table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/*
 * Decodes a Base64 encoded string into raw binary data.
 * Safely handles padding characters and ignores invalid input to prevent buffer overflows.
 */
void base64_decode(const char *src, unsigned char *target) {
    int i, j = 0;
    int d[4];
    for (i = 0; src[i] && src[i] != '='; i += 4) {
        for (int k = 0; k < 4; k++) {
            if (src[i+k] == '\0' || src[i+k] == '=') {
                d[k] = 0;
            } else {
                const char *p = strchr(base64_table, src[i+k]);
                d[k] = p ? (int)(p - base64_table) : 0;
            }
        }
        target[j++] = (d[0] << 2) | (d[1] >> 4);
        target[j++] = (d[1] << 4) | (d[2] >> 2);
        target[j++] = (d[2] << 6) | d[3];
    }
}

/*
 * Parses a Base64 image payload, decodes it, and saves it to the local filesystem.
 * Ensures the 'uploads' directory exists before writing.
 * Returns the relative HTTP URL path to access the saved avatar.
 */
char* save_avatar_to_file(int id, const char* prefix, const char* base64_data) {
    if (!base64_data || strlen(base64_data) < 10) return NULL;
    
    mkdir("uploads", 0777);
    
    // Skip the data URI scheme prefix (e.g., "data:image/png;base64,") if present
    const char *comma = strchr(base64_data, ',');
    const char *data_start = comma ? comma + 1 : base64_data;
    
    char filename[256]; 
    snprintf(filename, 256, "uploads/%s_%d.png", prefix, id);
    
    size_t len = strlen(data_start);
    unsigned char *binary_data = malloc(len);
    if (!binary_data) return NULL;
    
    base64_decode(data_start, binary_data);
    
    FILE *f = fopen(filename, "wb");
    if (!f) { 
        free(binary_data); 
        return NULL; 
    }
    
    // Calculate the actual binary size from the base64 string length
    fwrite(binary_data, 1, (len * 3) / 4, f); 
    fclose(f);
    free(binary_data);
    
    char *url = malloc(256);
    snprintf(url, 256, "/uploads/%s_%d.png", prefix, id);
    return url;
}

/*
 * Notifies all relevant clients that a specific message has been updated.
 * Used when a message is edited, deleted, or receives a new reaction.
 * Queries the database to find the chat type and members, then pushes the event
 * to their active WebSocket connections.
 */
void broadcast_message_update(PGconn *db, int msg_id, int sender_id) {
    char query[256];
    snprintf(query, sizeof(query), "SELECT chat_type, chat_id FROM messages WHERE id = %d", msg_id);
    PGresult *res = PQexec(db, query);
    
    if (PQresultStatus(res) != PGRES_TUPLES_OK || PQntuples(res) == 0) {
        PQclear(res); 
        return;
    }
    
    char *ctype = strdup(PQgetvalue(res, 0, 0));
    int cid = atoi(PQgetvalue(res, 0, 1));
    PQclear(res);
    
    char notif[64]; 
    snprintf(notif, 64, "%d", msg_id);
    
    if (strcmp(ctype, "private") == 0) {
        snprintf(query, 256, "SELECT CASE WHEN user1_id = %d THEN user2_id ELSE user1_id END FROM private_chats WHERE id = %d", sender_id, cid);
        PGresult *res2 = PQexec(db, query);
        if (PQresultStatus(res2) == PGRES_TUPLES_OK && PQntuples(res2) > 0) {
            struct lws *owsi = get_wsi_by_user_id(atoi(PQgetvalue(res2, 0, 0)));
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

/*
 * Low-level transmission function.
 * Handles massive payloads (like E2E files) by properly splitting them into
 * WebSocket Continuation Frames, preventing the "Invalid frame header" crash.
 */
static void send_raw(client_state_t *state, const char *data, size_t len) {
    pthread_mutex_lock(&state->write_lock);

    if (state->fd != -1) {
        // Raw TCP handling
        size_t total = 0;
        while (total < len) {
            ssize_t s = send(state->fd, data + total, len - total, 0);
            if (s <= 0) break;
            total += s;
        }
    } else if (state->wsi) {
        // Secure WebSocket handling with proper fragmentation
        size_t chunk_size = 64 * 1024; // 64 KB per frame (Standard safe WebSocket size)
        unsigned char *buf = malloc(LWS_PRE + chunk_size);
        
        if (buf) {
            size_t sent = 0;
            bool is_first = true;

            while (sent < len) {
                size_t to_send = len - sent;
                if (to_send > chunk_size) {
                    to_send = chunk_size;
                }

                memcpy(buf + LWS_PRE, data + sent, to_send);

                // Determine the correct WebSocket flag for this chunk
                int flags = 0;
                
                if (is_first && (sent + to_send >= len)) {
                    // Single small message fits entirely in one chunk
                    flags = LWS_WRITE_TEXT;
                } else if (is_first) {
                    // First chunk of a large message
                    flags = LWS_WRITE_TEXT | LWS_WRITE_NO_FIN;
                    is_first = false;
                } else if (sent + to_send >= len) {
                    // Final chunk of a large message
                    flags = LWS_WRITE_CONTINUATION;
                } else {
                    // Middle chunk of a large message
                    flags = LWS_WRITE_CONTINUATION | LWS_WRITE_NO_FIN;
                }

                // Write to socket
                int n = lws_write(state->wsi, buf + LWS_PRE, to_send, flags);
                if (n < 0) {
                    logger_write("[ERROR] WebSocket write failed during fragmentation");
                    break;
                }

                sent += to_send;
            }
            free(buf);
        } else {
            logger_write("[ERROR] Failed to allocate memory for WebSocket transmission");
        }
    }
    
    pthread_mutex_unlock(&state->write_lock);
}
/*
 * High-level response sender.
 * Concatenates the status code and message payload, appending a newline,
 * before passing it to the raw sender.
 */
void send_response(client_state_t *state, const char *status, const char *message) {
    if (!message) message = "";
    size_t len = strlen(status) + strlen(message) + 16;
    char *tmp = malloc(len);
    if (!tmp) return;
    int actual = snprintf(tmp, len, "%s %s\n", status, message);
    send_raw(state, tmp, actual);
    free(tmp);
}

/*
 * The Core Command Processor.
 * Takes incoming strings, tokenizes them using spaces/tabs, extracts arguments,
 * performs database operations, and triggers real-time network events.
 */
void process_command(client_state_t *state, char *cmd) {
    // Strip trailing whitespace and newlines
    char *end = cmd + strlen(cmd) - 1;
    while (end >= cmd && isspace(*end)) *end-- = '\0';
    
    char *saveptr;
    char *token = strtok_r(cmd, " \t", &saveptr);
    if (!token) return;
    
    // Normalize command token to uppercase for case-insensitive matching
    for (char *p = token; *p; p++) *p = toupper(*p);

    // Authentication Commands
    if (strcmp(token, "REGISTER") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        char *pubkey = strtok_r(NULL, "", &saveptr);
        
        if (login && pass && db_register_user(state->db_conn, login, pass, pubkey)) {
            logger_write("[AUTH] New user registered successfully: '%s'", login);
            send_response(state, "OK", "Registration successful");
        } else {
            logger_write("[AUTH] Registration failed for username: '%s'", login ? login : "UNKNOWN");
            send_response(state, "ERROR", "Registration failed");
        }
    }
    else if (strcmp(token, "LOGIN") == 0) {
        char *login = strtok_r(NULL, " \t", &saveptr);
        char *pass = strtok_r(NULL, " \t", &saveptr);
        int uid = db_check_credentials(state->db_conn, login, pass);
        
        if (uid > 0) {
            state->user_id = uid;
            strncpy(state->login, login, sizeof(state->login)-1);
            if (state->wsi) add_active_user(uid, state->wsi);
            logger_write("[AUTH] User %d ('%s') logged in", uid, login);
            
            char resp[16]; snprintf(resp, 16, "%d", uid);
            send_response(state, "OK", resp);
            
            char q[128]; snprintf(q, 128, "UPDATE users SET status = 'online' WHERE id = %d", uid);
            PQexec(state->db_conn, q);
        } else {
            logger_write("[AUTH] Failed login attempt for user: '%s'", login ? login : "UNKNOWN");
            send_response(state, "ERROR", "Invalid credentials");
        }
    }
    
    // Profile Management
    else if (strcmp(token, "UPDATE_PROFILE") == 0) {
        if (state->user_id == 0) return;
        char *display_name = NULL, *avatar_b64 = NULL, *part;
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
    
    // Direct Messaging
    else if (strcmp(token, "SEND") == 0) {
        if (state->user_id == 0) return;
        char *recipient = strtok_r(NULL, " \t", &saveptr);
        char *rest = strtok_r(NULL, "", &saveptr);
        if (!rest) rest = "";
        
        int reply_id = 0;
        char *content = rest;
        
        // Parse the optional REPLY_TO prefix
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
            logger_write("[CHAT] User %d ('%s') sent private msg ID %d to User %d ('%s')", state->user_id, state->login, mid, rid, recipient);
            char r[16]; snprintf(r, 16, "%d", mid); 
            send_response(state, "SENT", r);
            
            // Push notification to the recipient if they are online
            struct lws *owsi = get_wsi_by_user_id(rid);
            if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "NEW_MESSAGE", state->login);
        }
    }
    
    // Message Moderation
    else if (strcmp(token, "DELETE_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        char *msg_id_s = strtok_r(NULL, " ", &saveptr);
        if (!msg_id_s) return;
        int msg_id = atoi(msg_id_s);

        char cq[256]; snprintf(cq, 256, "SELECT sender_id, deleted FROM messages WHERE id = %d", msg_id);
        PGresult *cr = PQexec(state->db_conn, cq);
        
        if (PQresultStatus(cr) == PGRES_TUPLES_OK && PQntuples(cr) > 0) {
            int is_del = strcmp(PQgetvalue(cr, 0, 1), "t") == 0;
            PQclear(cr);
            if (is_del) { send_response(state, "ERROR", "Already deleted"); return; }
            
            if (db_delete_message_any(state->db_conn, msg_id)) {
                logger_write("[MSG_EDIT] User %d ('%s') deleted message ID %d", state->user_id, state->login, msg_id);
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
    else if (strcmp(token, "EDIT_MESSAGE") == 0) {
        if (state->user_id == 0) return;
        int msg_id = atoi(strtok_r(NULL, " ", &saveptr));
        char *new_content = strtok_r(NULL, "", &saveptr);
        if (!new_content) new_content = "";

        if (db_edit_message(state->db_conn, msg_id, state->user_id, new_content)) {
            logger_write("[MSG_EDIT] User %d ('%s') edited message ID %d", state->user_id, state->login, msg_id);
            send_response(state, "OK", "Edited");
            broadcast_message_update(state->db_conn, msg_id, state->user_id);
        } else {
            send_response(state, "ERROR", "Failed");
        }
    }
    
    // Group Management
    else if (strcmp(token, "CREATE_GROUP") == 0) {
        if (state->user_id == 0) return;
        char *name = strtok_r(NULL, "", &saveptr);
        while (name && *name == ' ') name++;
        if (!name) name = "Group";
        
        int gid = db_create_group(state->db_conn, name, state->user_id);
        if (gid > 0) { 
            db_add_group_member(state->db_conn, gid, state->user_id); 
            logger_write("[GROUP] User %d ('%s') created new group ID %d ('%s')", state->user_id, state->login, gid, name);
            char resp[32]; snprintf(resp, 32, "%d", gid); 
            send_response(state, "OK", resp); 
        } else {
            send_response(state, "ERROR", "Failed");
        }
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
        if (db_update_group_info(state->db_conn, gid, new_name, avatar_path)) {
            logger_write("[GROUP] User %d ('%s') updated group ID %d", state->user_id, state->login, gid);
            send_response(state, "OK", "Group updated");
        } else {
            send_response(state, "ERROR", "Update failed");
        }
        if (avatar_path) free(avatar_path);
    }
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
            
            // Broadcast group message to all online members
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
    
    // Interactive Features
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
    else if (strcmp(token, "ADD_GROUP_MEMBER") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *username = strtok_r(NULL, " ", &saveptr);
        char *enc_key = strtok_r(NULL, "", &saveptr);
        
        int uid = db_get_user_id(state->db_conn, username);
        if (uid > 0 && enc_key) {
            if (db_add_group_member_with_key(state->db_conn, gid, uid, enc_key)) {
                logger_write("[GROUP] User %d ('%s') added User %d ('%s') to Group %d", state->user_id, state->login, uid, username, gid);
                send_response(state, "OK", "Member added");
                struct lws *owsi = get_wsi_by_user_id(uid);
                if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "NEW_CHAT", "");
            } else {
                send_response(state, "ERROR", "Failed to add member");
            }
        } else {
            send_response(state, "ERROR", "User not found or key missing");
        }
    }
    else if (strcmp(token, "REMOVE_GROUP_MEMBER") == 0 || strcmp(token, "LEAVE_GROUP") == 0) {
        if (state->user_id == 0) return;
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        int target_uid = state->user_id; 
        
        if (strcmp(token, "REMOVE_GROUP_MEMBER") == 0) {
            char *username = strtok_r(NULL, " ", &saveptr);
            target_uid = db_get_user_id(state->db_conn, username);
        }

        if (target_uid > 0 && db_remove_group_member(state->db_conn, gid, target_uid)) {
            if (target_uid == state->user_id) {
                logger_write("[GROUP] User %d ('%s') LEFT Group %d", state->user_id, state->login, gid);
            } else {
                logger_write("[GROUP] User %d ('%s') REMOVED User %d from Group %d", state->user_id, state->login, target_uid, gid);
            }
            send_response(state, "OK", "Member removed");
            struct lws *owsi = get_wsi_by_user_id(target_uid);
            if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "NEW_CHAT", "");
        } else {
            send_response(state, "ERROR", "Failed to remove member");
        }
    }
    
    // Data Retrieval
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
        
        // Push event so the peer's chat list updates to reflect the new chat
        if (other_id > 0 && other_id != state->user_id) {
            struct lws *owsi = get_wsi_by_user_id(other_id);
            if (owsi) send_response((client_state_t*)lws_wsi_user(owsi), "NEW_CHAT", "");
        }

        char *json = db_get_private_history(state->db_conn, state->user_id, other_id, 50);
        send_response(state, "HISTORY", json);
        if (json) free(json);
    }
    else if (strcmp(token, "SEARCH_USERS") == 0) {
        char *q = strtok_r(NULL, "", &saveptr);
        if (!q) q = "";
        char *json = db_search_users(state->db_conn, q, state->user_id);
        send_response(state, "SEARCH_RESULT", json);
        if (json) free(json);
    }
    else if (strcmp(token, "GET_PROFILE") == 0) {
        char *json = db_get_profile(state->db_conn, state->user_id);
        send_response(state, "PROFILE", json);
        if (json) free(json);
    }
    
    // System and Keys
    else if (strcmp(token, "EXIT") == 0) {
        send_response(state, "BYE", "Goodbye");
    }
    else if (strcmp(token, "UPDATE_PUBLIC_KEY") == 0) {
        char *k = strtok_r(NULL, "", &saveptr);
        if (k && db_update_public_key(state->db_conn, state->user_id, k)) {
            send_response(state, "OK", "Key updated");
        }
    }
    else if (strcmp(token, "GET_GROUP_KEYS") == 0) {
        int gid = atoi(strtok_r(NULL, " ", &saveptr));
        char *k = db_get_group_keys(state->db_conn, gid);
        send_response(state, "GROUP_KEYS", k);
        if (k) free(k);
    }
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
 * Handler for direct TCP socket connections.
 * Operates in a blocking loop until the client disconnects or an error occurs.
 */
void* handle_client(void *arg) {
    int client_fd = (int)(intptr_t)arg;
    client_state_t state; 
    
    memset(&state, 0, sizeof(state));
    state.fd = client_fd;
    state.db_conn = db_connect(config.db_conninfo);
    
    if (!state.db_conn) { 
        close(client_fd); 
        return NULL; 
    }
    
    send_response(&state, "WELCOME", "Messenger Server v1.0");
    char buffer[4096]; 
    ssize_t n;
    
    // Receive data stream and process line by line
    while ((n = recv(client_fd, buffer, sizeof(buffer)-1, 0)) > 0) {
        buffer[n] = '\0';
        // Strip out carriage returns and newlines
        char *nl = strpbrk(buffer, "\r\n"); 
        if (nl) *nl = '\0';
        process_command(&state, buffer);
    }
    
    // Perform cleanup upon disconnection
    if (state.user_id != 0) {
        remove_active_user(state.user_id);
        char q[128]; 
        snprintf(q, 128, "UPDATE users SET status = 'offline' WHERE id = %d", state.user_id);
        PQexec(state.db_conn, q);
    }
    
    db_disconnect(state.db_conn); 
    close(client_fd); 
    return NULL;
}