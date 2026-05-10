#ifndef DB_H
#define DB_H

#include <libpq-fe.h>
#include <stdbool.h>

/* 
 * Connects to the PostgreSQL database using the provided connection string.
 * Returns a pointer to the PGconn object, or NULL on failure.
 */
PGconn* db_connect(const char *conninfo);

/* 
 * Safely closes the database connection and frees memory.
 */
void db_disconnect(PGconn *conn);

/* USER MANAGEMENT */

/* 
 * Registers a new user. Hashes the password using bcrypt.
 * Stores the user's public key for E2E encryption.
 * Returns true if successful, false if the username already exists.
 */
bool db_register_user(PGconn *conn, const char *login, const char *password, const char *public_key);

/* 
 * Validates user credentials during login.
 * Returns the user's ID if successful, or 0 if validation fails.
 */
int db_check_credentials(PGconn *conn, const char *login, const char *password);

/* 
 * Retrieves a user's ID by their username.
 * Returns the user's ID, or 0 if not found.
 */
int db_get_user_id(PGconn *conn, const char *login);

/* 
 * Searches for users by username or display name (pattern matching).
 * Excludes the calling user from the results.
 * Returns a JSON-formatted string of matched users.
 */
char* db_search_users(PGconn *conn, const char *query, int exclude_user_id);

/* 
 * Retrieves a user's profile info (display name, avatar).
 * Returns a JSON-formatted string.
 */
char* db_get_profile(PGconn *conn, int user_id);

/* 
 * Updates a user's profile information. NULL values are ignored.
 * Returns true on success, false on error.
 */
bool db_update_profile(PGconn *conn, int user_id, const char *display_name, const char *avatar_url);

/* 
 * Changes a user's password after validating the old password.
 * Returns true on success, false if the old password is wrong.
 */
bool db_change_password(PGconn *conn, int user_id, const char *old_password, const char *new_password);

/* E2E ENCRYPTION */

/* 
 * Saves or updates a user's public key (crypto_box) in the database.
 */
bool db_save_public_key(PGconn *conn, int user_id, const char *public_key);

/* 
 * Retrieves a user's public key by their ID.
 * Returns the Base64-encoded key, or NULL if not found.
 */
char* db_get_public_key(PGconn *conn, int user_id);

/* Alias for db_save_public_key */
bool db_update_public_key(PGconn *conn, int user_id, const char *public_key);

/* PRIVATE CHATS */

/* 
 * Saves a private message between two users.
 * Returns the newly created message ID, or 0 on error.
 */
int db_save_private_message(PGconn *conn, int sender_id, int recipient_id, const char *content, int reply_to_id);

/* 
 * Retrieves the message history for a private chat.
 * Returns a JSON-formatted array of messages, including emoji reactions.
 */
char* db_get_private_history(PGconn *conn, int user1_id, int user2_id, int limit);

/* 
 * Retrieves the chat ID between two users, creating it if it doesn't exist.
 * Ensures that user IDs are ordered correctly to prevent duplicates.
 */
int db_create_private_chat_if_not_exists(PGconn *conn, int user1_id, int user2_id);

/* 
 * Retrieves the chat ID between two users. Returns 0 if no chat exists.
 */
int db_get_private_chat_id(PGconn *conn, int user1, int user2);

/* GROUP CHATS */

/* 
 * Creates a new group chat.
 * Returns the newly created group ID, or 0 on error.
 */
int db_create_group(PGconn *conn, const char *group_name, int owner_id);

/* 
 * Adds a user to a group chat.
 */
bool db_add_group_member(PGconn *conn, int group_id, int user_id);

/* 
 * Adds a user to a group chat and saves their specific encrypted group key.
 */
bool db_add_group_member_with_key(PGconn *conn, int group_id, int user_id, const char *encrypted_key);

/* 
 * Removes a user from a group chat.
 */
bool db_remove_group_member(PGconn *conn, int group_id, int user_id);

/* 
 * Retrieves a list of members in a specific group.
 * Returns a JSON-formatted array of users.
 */
char* db_get_group_members(PGconn *conn, int group_id);

/* 
 * Retrieves the message history for a group chat.
 * Returns a JSON-formatted array of messages, including sender details and emoji reactions.
 */
char* db_get_group_history(PGconn *conn, int group_id, int limit);

/* 
 * Saves a message in a group chat.
 * Returns the newly created message ID, or 0 on error.
 */
int db_save_group_message(PGconn *conn, int group_id, int sender_id, const char *content, int reply_to_id);

/* 
 * Retrieves all encrypted group keys for members of a specific group.
 * Used when sharing or rotating group E2E keys.
 * Returns a JSON object mapping user_ids to their encrypted keys.
 */
char* db_get_group_keys(PGconn *conn, int group_id);

/* 
 * Updates a group's metadata (name and avatar).
 */
bool db_update_group_info(PGconn *conn, int gid, const char *name, const char *avatar);

/*
 * Get user's role in group.
*/
char* db_get_user_role_in_group(PGconn *conn, int group_id, int user_id);

/* MESSAGE OPERATIONS */

/* 
 * Edits the content of an existing message.
 * Verifies that the sender_id matches the message author.
 */
bool db_edit_message(PGconn *conn, int message_id, int sender_id, const char *new_content);

/* 
 * Soft-deletes a message by setting the 'deleted' flag to true.
 * Used for both private and group messages.
 */
bool db_delete_message_any(PGconn *conn, int message_id);

/* 
 * Toggles an emoji reaction on a message (adds if missing, removes if exists).
 * Returns true on success.
 */
bool db_toggle_reaction(PGconn *conn, int message_id, int user_id, const char *emoji);

/* GENERAL */

/* 
 * Retrieves the unified chat list (both private and group) for a user.
 * Returns a JSON-formatted array of chat metadata and the last sent message.
 */
char* db_get_chats(PGconn *conn, int user_id);

/* 
 * Logs an event into the audit_log table.
 */
void db_log_event(PGconn *conn, const char *event_type, int user_id, const char *ip, const char *details);

#endif