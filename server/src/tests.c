#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <stdbool.h>
#include <sys/socket.h>

#include "config.h"
#include "logger.h"
#include "server.h"
#include "thread_pool.h"
#include "protocol.h"
#include "db.h"

// Global variables required for linkage (normally residing in main.c)
volatile bool server_running = true;
server_config_t config;

// Forward declaration for the internal base64 function located in protocol.c
void base64_decode(const char *src, unsigned char *target);

// 1. CONFIGURATION TESTS

void test_config_parser() {
    const char *filename = "test_config_valid.conf";
    FILE *f = fopen(filename, "w");
    assert(f != NULL);
    
    fprintf(f, "# Mock config\n");
    fprintf(f, "port = 9090\n");
    fprintf(f, "ws_port= 9091\n");
    fprintf(f, "  thread_pool_size = 15  # comment\n");
    fprintf(f, "db_conninfo = dbname=test user=admin\n");
    fclose(f);

    server_config_t cfg;
    bool result = config_load(filename, &cfg);

    assert(result == true);
    assert(cfg.port == 9090);
    assert(cfg.ws_port == 9091);
    assert(cfg.thread_pool_size == 15);
    assert(strcmp(cfg.db_conninfo, "dbname=test user=admin") == 0);

    unlink(filename);
    printf("[OK] Config Parser (Valid File)\n");
}

void test_config_defaults() {
    const char *filename = "test_config_empty.conf";
    FILE *f = fopen(filename, "w");
    assert(f != NULL);
    fclose(f);

    server_config_t cfg;
    bool result = config_load(filename, &cfg);

    assert(result == true);
    assert(cfg.port == 8080);
    assert(cfg.ws_port == 8081);

    unlink(filename);
    printf("[OK] Config Parser (Fallback Defaults)\n");
}

void test_config_missing() {
    server_config_t cfg;
    // This will naturally print a 'perror' to the console, which is expected
    bool result = config_load("non_existent_file_xyz.conf", &cfg);
    assert(result == false);
    printf("[OK] Config Parser (Missing File Handling)\n");
}

// 2. BASE64 DECODER TESTS

void test_base64_decoder() {
    const char *encoded1 = "SGVsbG8gV29ybGQ="; 
    unsigned char decoded1[32] = {0};
    base64_decode(encoded1, decoded1);
    assert(strncmp((char *)decoded1, "Hello World", 11) == 0);

    const char *encoded2 = "TWVzc2VuZ2Vy"; 
    unsigned char decoded2[32] = {0};
    base64_decode(encoded2, decoded2);
    assert(strncmp((char *)decoded2, "Messenger", 9) == 0);

    const char *encoded_double_pad = "QQ==";
    unsigned char decoded_double_pad[10] = {0};
    base64_decode(encoded_double_pad, decoded_double_pad);
    assert(decoded_double_pad[0] == 'A');

    const char *encoded_empty = "";
    unsigned char decoded_empty[10] = {0};
    base64_decode(encoded_empty, decoded_empty);
    assert(decoded_empty[0] == '\0');

    printf("[OK] Base64 Decoder (All Padding Variations)\n");
}

// 3. LOGGER TESTS

void test_logger() {
    const char *log_name = "test_output.log";
    
    logger_init(log_name);
    logger_write("Test message code: %d", 200);
    logger_close();

    FILE *f = fopen(log_name, "r");
    assert(f != NULL);
    
    char buffer[256];
    char *read_result = fgets(buffer, sizeof(buffer), f);
    assert(read_result != NULL);
    
    assert(strstr(buffer, "Test message code: 200") != NULL);
    
    fclose(f);
    unlink(log_name);
    printf("[OK] File Logger\n");
}

// 4. NETWORK AND THREAD POOL TESTS

void test_server_init() {
    int port = 45678;
    int fd = server_init(port, 10);
    
    assert(fd > 0);
    close(fd);
    
    printf("[OK] TCP Socket Initialization\n");
}

void test_thread_pool() {
    thread_pool_init(2, 10);
    
    // Inject invalid file descriptors. The worker threads should gracefully
    // fail to read from them and close them without crashing the application.
    thread_pool_add_task(-999);
    thread_pool_add_task(-998);
    
    thread_pool_destroy();
    
    printf("[OK] Thread Pool Initialization and Destruction\n");
}

// 5. PROTOCOL PARSER TESTS

void test_protocol_parser() {
    client_state_t state;
    memset(&state, 0, sizeof(client_state_t));
    state.fd = -1;
    state.db_conn = NULL;

    // Test that the parser gracefully handles malformed or incomplete commands
    char cmd1[] = "LOGIN ";
    process_command(&state, cmd1);

    char cmd2[] = "SEND ";
    process_command(&state, cmd2);

    char cmd3[] = "UNKNOWN_COMMAND arg1 arg2";
    process_command(&state, cmd3);

    char cmd4[] = "  ";
    process_command(&state, cmd4);

    printf("[OK] Protocol Parser Robustness\n");
}

// 6. DATABASE BUSINESS LOGIC TESTS

void test_full_database_logic() {
    // Attempt to load the configuration
    if (!config_load("config.conf", &config)) {
        // If it fails (file not found/permissions), don't crash. 
        // Provide a safe fallback specific to this test environment.
        strcpy(config.db_conninfo, "dbname=postgres user=victor password=123 host=localhost");
    }

    PGconn *conn = db_connect(config.db_conninfo);
    if (conn == NULL) {
        printf("[SKIP] Database tests skipped (Could not connect to database)\n");
        return;
    }

    PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'");

    // Registration and Authentication
    bool reg1 = db_register_user(conn, "test_user_A", "pass123", "pub_key_A");
    bool reg2 = db_register_user(conn, "test_user_B", "pass456", "pub_key_B");
    assert(reg1 == true && reg2 == true);

    int uid_A = db_check_credentials(conn, "test_user_A", "pass123");
    int uid_B = db_check_credentials(conn, "test_user_B", "pass456");
    assert(uid_A > 0 && uid_B > 0);
    
    int invalid_login = db_check_credentials(conn, "test_user_A", "wrong_pass");
    assert(invalid_login == 0);

    // Profile and Search
    bool prof_update = db_update_profile(conn, uid_A, "Alice Tester", "/avatarA.png");
    assert(prof_update == true);

    char *search_res = db_search_users(conn, "Alice", uid_B);
    assert(strstr(search_res, "test_user_A") != NULL);
    free(search_res);

    // Public Keys
    char *key_A = db_get_public_key(conn, uid_A);
    assert(key_A != NULL);
    assert(strcmp(key_A, "pub_key_A") == 0);
    free(key_A);

    bool key_update = db_update_public_key(conn, uid_B, "new_pub_key_B");
    assert(key_update == true);

    // Private Messaging and History
    int msg_id_1 = db_save_private_message(conn, uid_A, uid_B, "Hello B!", 0);
    assert(msg_id_1 > 0);

    int msg_id_2 = db_save_private_message(conn, uid_B, uid_A, "Hi A, replying to you.", msg_id_1);
    assert(msg_id_2 > 0);

    bool edited = db_edit_message(conn, msg_id_1, uid_A, "Hello B! (edited)");
    assert(edited == true);

    char *priv_history = db_get_private_history(conn, uid_A, uid_B, 10);
    assert(strstr(priv_history, "Hello B! (edited)") != NULL);
    assert(strstr(priv_history, "reply_to_id") != NULL);
    free(priv_history);

    // Reactions
    bool react1 = db_toggle_reaction(conn, msg_id_2, uid_A, "EMOJI_TEST");
    assert(react1 == true);
    
    char *hist_with_reaction = db_get_private_history(conn, uid_A, uid_B, 10);
    assert(strstr(hist_with_reaction, "EMOJI_TEST") != NULL);
    free(hist_with_reaction);

    bool react2 = db_toggle_reaction(conn, msg_id_2, uid_A, "EMOJI_TEST");
    assert(react2 == true);

    // Group chats
    int group_id = db_create_group(conn, "Test Group", uid_A);
    assert(group_id > 0);

    bool add_member = db_add_group_member_with_key(conn, group_id, uid_B, "encrypted_group_key_for_B");
    assert(add_member == true);

    int group_msg_id = db_save_group_message(conn, group_id, uid_A, "Welcome to the group", 0);
    assert(group_msg_id > 0);

    char *group_keys = db_get_group_keys(conn, group_id);
    assert(strstr(group_keys, "encrypted_group_key_for_B") != NULL);
    free(group_keys);

    char *group_members = db_get_group_members(conn, group_id);
    
    char uid_b_str[16];
    sprintf(uid_b_str, "%d", uid_B);
    assert(strstr(group_members, uid_b_str) != NULL);
    free(group_members);

    bool remove_member = db_remove_group_member(conn, group_id, uid_B);
    assert(remove_member == true);

    // Message Deletion
    bool deleted = db_delete_message_any(conn, msg_id_1);
    assert(deleted == true);

    // Cleanup via Cascade Deletion
    PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'");

    db_disconnect(conn);
    printf("[OK] Comprehensive Database Logic (Auth, P2P, Groups, E2E Keys, Reactions)\n");
}

int main() {
    printf("\nStarting Comprehensive Test Suite for Messenger Server\n\n");

    test_config_parser();
    test_config_defaults();
    test_config_missing();
    
    test_base64_decoder();
    
    test_logger();
    
    test_server_init();
    
    test_thread_pool();
    
    test_protocol_parser();
    
    test_full_database_logic();

    printf("\nAll tests completed successfully!\n\n");
    return 0;
}