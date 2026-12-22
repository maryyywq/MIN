// test.c — комплексный набор юнит-тестов для всех модулей сервера:
// конфигурация, base64, логгер, сеть, пул потоков, парсер протокола, бизнес-логика БД.
// Запускается отдельно, не требует основного сервера.

#include <stdio.h>      
#include <stdlib.h>     
#include <string.h>     
#include <assert.h>
#include <sodium.h>
#include <stdarg.h>     
#include <unistd.h>    
#include <stdbool.h>    
#include <sys/socket.h>
#include <sys/stat.h>

#include "avatar.h"
#include "config.h"     // server_config_t, config_load
#include "logger.h"     // logger_init, logger_write, logger_close
#include "server.h"     // server_init, server_run (не используется в тесте), server_running
#include "thread_pool.h"// thread_pool_init, thread_pool_add_task, thread_pool_destroy
#include "protocol.h"   // client_state_t, process_command
#include "db.h"         // все функции работы с БД

// Глобальные переменные, которые в реальном main.c определяются, но здесь нужны для линковки
atomic_bool server_running = true;   // флаг работы сервера (для теста не важен)
server_config_t config;                // экземпляр конфигурации (заполняется тестами)

// ========== 1. ТЕСТЫ КОНФИГУРАЦИИ ==========

/*
 * Тест парсера конфигурации на корректном файле.
 * Создаёт временный файл с параметрами, загружает его и проверяет значения.
 */
void test_config_parser() {
    const char *filename = "test_config_valid.conf";
    FILE *f = fopen(filename, "w");    // открываем на запись
    assert(f != NULL);                 // если не открылся — тест провален
    
    // Пишем содержимое файла конфигурации
    fprintf(f, "# Mock config\n");
    fprintf(f, "port = 9090\n");
    fprintf(f, "ws_port= 9091\n");
    fprintf(f, "  thread_pool_size = 15  # comment\n");
    fprintf(f, "db_conninfo = dbname=test user=admin\n");
    fclose(f);

    server_config_t cfg;
    bool result = config_load(filename, &cfg);   // загружаем

    // Проверки
    assert(result == true);
    assert(cfg.port == 9090);
    assert(cfg.ws_port == 9091);
    assert(cfg.thread_pool_size == 15);
    assert(strcmp(cfg.db_conninfo, "dbname=test user=admin") == 0);

    unlink(filename);   // удаляем временный файл
    printf("[OK] Config Parser (Valid File)\n");
}

/*
 * Тест конфигурации при пустом файле (должны использоваться значения по умолчанию).
 */
void test_config_defaults() {
    const char *filename = "test_config_empty.conf";
    FILE *f = fopen(filename, "w");
    assert(f != NULL);
    fclose(f);          // файл существует, но пустой

    server_config_t cfg;
    bool result = config_load(filename, &cfg);

    assert(result == true);
    assert(cfg.port == 8080);        // значения по умолчанию
    assert(cfg.ws_port == 8081);

    unlink(filename);
    printf("[OK] Config Parser (Fallback Defaults)\n");
}

/*
 * Тест обработки отсутствующего файла конфигурации.
 * config_load должна вернуть false.
 */
void test_config_missing() {
    server_config_t cfg;
    // Файл не существует, будет выведен perror, но тест продолжает работу
    bool result = config_load("non_existent_file_xyz.conf", &cfg);
    assert(result == false);
    printf("[OK] Config Parser (Missing File Handling)\n");
}

// ========== 2. АВАТАРЫ ==========

void test_avatar() {
    // Обрывок Base64 и картинка неподдерживаемого типа отклоняются
    assert(save_avatar(0, "test", "data:image/png;base64,A") == NULL);
    assert(save_avatar(0, "test", "PHN2Zz48c2NyaXB0Lz48L3N2Zz4=") == NULL);

    char *url = save_avatar(0, "test", "data:image/png;base64,iVBORw0KGgoAAAANSUhEUg==");
    assert(url != NULL);
    assert(strncmp(url, "/uploads/test_0.png?v=", 22) == 0);
    free(url);

    struct stat st;
    assert(stat("uploads/test_0.png", &st) == 0);
    assert(st.st_size == 16);
    unlink("uploads/test_0.png");
    printf("[OK] Avatar Validation\n");
}

// ========== 3. ТЕСТЫ ЛОГГЕРА ==========

/*
 * Проверяет, что логгер создаёт файл, пишет сообщение и содержимое соответствует ожидаемому.
 */
void test_logger() {
    const char *log_name = "test_output.log";
    
    logger_init(log_name);                // создаём/открываем файл
    logger_write("Test message code: %d", 200); // пишем
    logger_close();                       // закрываем

    FILE *f = fopen(log_name, "r");
    assert(f != NULL);
    
    char buffer[256];
    char *read_result = fgets(buffer, sizeof(buffer), f);
    assert(read_result != NULL);
    
    // Ищем текст сообщения (временная метка игнорируется)
    assert(strstr(buffer, "Test message code: 200") != NULL);
    
    fclose(f);
    unlink(log_name);    // удаляем временный файл
    printf("[OK] File Logger\n");
}

// ========== 4. ТЕСТЫ СЕТИ И ПУЛА ПОТОКОВ ==========

/*
 * Тест инициализации TCP-серверного сокета: создание, привязка, прослушивание.
 */
void test_server_init() {
    int port = 45678;                     // любой свободный порт
    int fd = server_init("127.0.0.1", port, 10);
    assert(fd > 0);
    close(fd);                           // закрываем
    printf("[OK] TCP Socket Initialization\n");
}

/*
 * Тест пула потоков: инициализация, добавление некорректных задач,
 * завершение. Проверяет, что пул не падает при ошибочных fd.
 */
void test_thread_pool() {
    assert(thread_pool_init(2, 10, handle_client));             // 2 потока, очередь на 10 задач
    
    // Передаём заведомо невалидные файловые дескрипторы
    // Рабочие потоки должны обработать их без краха (close и завершение)
    thread_pool_add_task(-999);
    thread_pool_add_task(-998);
    
    thread_pool_destroy();
    printf("[OK] Thread Pool Initialization and Destruction\n");
}

// ========== 5. ТЕСТЫ ПАРСЕРА ПРОТОКОЛА (process_command) ==========

/*
 * Проверяет, что process_command корректно обрабатывает неполные,
 * пустые или неизвестные команды без падения.
 */
void test_protocol_parser() {
    client_state_t state;
    memset(&state, 0, sizeof(client_state_t));
    state.fd = -1;               // нет реального сокета
    state.db_conn = NULL;        // нет БД — тест не требует реальных операций

    // Команда LOGIN без аргументов
    char cmd1[] = "LOGIN ";
    process_command(&state, cmd1);

    // Команда SEND без аргументов
    char cmd2[] = "SEND ";
    process_command(&state, cmd2);

    // Неизвестная команда
    char cmd3[] = "UNKNOWN_COMMAND arg1 arg2";
    process_command(&state, cmd3);

    // Пустая команда
    char cmd4[] = "  ";
    process_command(&state, cmd4);

    printf("[OK] Protocol Parser Robustness\n");
}

// ========== 6. ПОЛНЫЙ ТЕСТ БИЗНЕС-ЛОГИКИ БАЗЫ ДАННЫХ ==========

/*
 * Тестирует все основные функции db.c:
 * регистрация, логин, профили, публичные ключи, личные сообщения,
 * реакции, группы, групповые ключи, удаление сообщений.
 * Требует работающей PostgreSQL (параметры подключения берутся из config.conf).
 * Если подключиться не удалось — тест пропускается.
 */
void test_full_database_logic() {
    // Пытаемся загрузить конфигурацию из стандартного файла
    if (!config_load("config.conf", &config)) {
        // Если файл отсутствует, используем тестовую строку подключения
        strcpy(config.db_conninfo, "dbname=postgres user=victor password=123 host=localhost");
    }

    PGconn *conn = db_connect(config.db_conninfo);
    if (conn == NULL) {
        printf("[SKIP] Database tests skipped (Could not connect to database)\n");
        return;
    }

    // Очищаем таблицу пользователей от предыдущих тестовых записей
    PQclear(PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'"));

    // --- Регистрация и аутентификация ---
    bool reg1 = db_register_user(conn, "test_user_A", "pass123", "pub_key_A");
    bool reg2 = db_register_user(conn, "test_user_B", "pass456", "pub_key_B");
    assert(reg1 == true && reg2 == true);

    int uid_A = db_check_credentials(conn, "test_user_A", "pass123");
    int uid_B = db_check_credentials(conn, "test_user_B", "pass456");
    assert(uid_A > 0 && uid_B > 0);
    
    // Неверный пароль
    int invalid_login = db_check_credentials(conn, "test_user_A", "wrong_pass");
    assert(invalid_login == 0);

    // --- Профили и поиск ---
    bool prof_update = db_update_profile(conn, uid_A, "Alice Tester", "/avatarA.png");
    assert(prof_update == true);

    char *search_res = db_search_users(conn, "Alice", uid_B);
    assert(strstr(search_res, "test_user_A") != NULL);
    free(search_res);

    // --- Публичные ключи ---
    char *key_A = db_get_public_key(conn, uid_A);
    assert(key_A != NULL);
    assert(strcmp(key_A, "pub_key_A") == 0);
    free(key_A);

    bool key_update = db_save_public_key(conn, uid_B, "new_pub_key_B");
    assert(key_update == true);

    // --- Личные сообщения и история ---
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

    // --- Реакции ---
    bool react1 = db_toggle_reaction(conn, msg_id_2, uid_A, "EMOJI_TEST");
    assert(react1 == true);
    
    char *hist_with_reaction = db_get_private_history(conn, uid_A, uid_B, 10);
    assert(strstr(hist_with_reaction, "EMOJI_TEST") != NULL);
    free(hist_with_reaction);

    bool react2 = db_toggle_reaction(conn, msg_id_2, uid_A, "EMOJI_TEST");
    assert(react2 == true);    // повторное нажатие — удаление реакции

    // --- Групповые чаты ---
    int group_id = db_create_group(conn, "Test Group", uid_A);
    assert(group_id > 0);

    bool add_member = db_add_group_member_with_key(conn, group_id, uid_B, 1, "encrypted_group_key_for_B");
    assert(add_member == true);

    int group_msg_id = db_save_group_message(conn, group_id, uid_A, "Welcome to the group", 0);
    assert(group_msg_id > 0);

    char *group_keys = db_get_group_keys(conn, group_id, uid_B);
    assert(strstr(group_keys, "encrypted_group_key_for_B") != NULL);
    free(group_keys);

    char *group_members = db_get_group_members(conn, group_id);
    char uid_b_str[16];
    sprintf(uid_b_str, "%d", uid_B);
    assert(strstr(group_members, uid_b_str) != NULL);
    free(group_members);

    bool remove_member = db_remove_group_member(conn, group_id, uid_B);
    assert(remove_member == true);

    // --- Удаление сообщения (soft delete) ---
    bool deleted = db_delete_message(conn, msg_id_1, uid_A);
    assert(deleted == true);

    // Полная очистка тестовых данных (каскадом удалятся сообщения, ключи, участники групп)
    PQclear(PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'"));

    db_disconnect(conn);
    printf("[OK] Comprehensive Database Logic (Auth, P2P, Groups, E2E Keys, Reactions)\n");
}

// ========== 7. ПРАВА ДОСТУПА В КОМАНДАХ ПРОТОКОЛА ==========

// Клиент, подключённый к process_command через пару сокетов: ответы читаются с другого конца
typedef struct {
    client_state_t state;
    int peer;
    char reply[8192];
} test_client_t;

static test_client_t *client_open(void) {
    test_client_t *c = calloc(1, sizeof(*c));
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    c->state.fd = fds[0];
    c->peer = fds[1];
    pthread_mutex_init(&c->state.write_lock, NULL);
    c->state.db_conn = db_connect(config.db_conninfo);
    assert(c->state.db_conn != NULL);
    return c;
}

static void client_close(test_client_t *c) {
    db_disconnect(c->state.db_conn);
    pthread_mutex_destroy(&c->state.write_lock);
    close(c->state.fd);
    close(c->peer);
    free(c);
}

// Выполняет команду и возвращает всё, что сервер на неё ответил
static const char *run(test_client_t *c, const char *format, ...) {
    char cmd[4096];
    va_list args;
    va_start(args, format);
    vsnprintf(cmd, sizeof(cmd), format, args);
    va_end(args);
    process_command(&c->state, cmd);
    ssize_t n = recv(c->peer, c->reply, sizeof(c->reply) - 1, MSG_DONTWAIT);
    c->reply[n > 0 ? n : 0] = '\0';
    return c->reply;
}

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

#define ASSERT_REPLY(client, prefix, ...) do { \
    const char *reply_ = run(client, __VA_ARGS__); \
    if (!starts_with(reply_, prefix)) { \
        fprintf(stderr, "%s:%d: expected '%s', got '%s'\n", __FILE__, __LINE__, prefix, reply_); \
        abort(); \
    } \
} while (0)

static test_client_t *client_login(const char *name) {
    test_client_t *c = client_open();
    ASSERT_REPLY(c, "REGISTERED", "REGISTER %s password pub_%s", name, name);
    ASSERT_REPLY(c, "AUTH_OK", "LOGIN %s password", name);
    return c;
}

static int reply_id(const char *reply) {
    return atoi(strchr(reply, ' ') + 1);
}

// Команды собираются из потока байтов независимо от того, как он порезан на части
void test_command_framing(void) {
    client_state_t state = {.fd = -1};
    pthread_mutex_init(&state.write_lock, NULL);
    const char *part1 = "EXI", *part2 = "T\nREGISTER";

    assert(connection_receive(&state, part1, strlen(part1)));
    assert(!state.closing && state.in_len == 3);
    assert(connection_receive(&state, part2, strlen(part2)));
    assert(state.closing);
    connection_close(&state);

    // Гость не может занять память сервера бесконечной строкой
    client_state_t guest = {.fd = -1};
    pthread_mutex_init(&guest.write_lock, NULL);
    char *huge = calloc(1, MAX_GUEST_COMMAND + 1);
    memset(huge, 'x', MAX_GUEST_COMMAND + 1);
    assert(!connection_receive(&guest, huge, MAX_GUEST_COMMAND + 1));
    free(huge);
    connection_close(&guest);
    printf("[OK] Command Framing\n");
}

void test_registration_rules(void) {
    test_client_t *c = client_open();
    ASSERT_REPLY(c, "AUTH_ERROR Invalid username", "REGISTER test:user password key");
    ASSERT_REPLY(c, "AUTH_ERROR Password", "REGISTER test_user_spaces short key");
    ASSERT_REPLY(c, "AUTH_ERROR Password", "REGISTER test_user_spaces bad%%0Apassword key");
    ASSERT_REPLY(c, "AUTH_ERROR Public key", "REGISTER test_user_spaces password");

    // Пробелы в пароле передаются как %20
    ASSERT_REPLY(c, "REGISTERED", "REGISTER test_user_spaces my%%20long%%20pass key");
    ASSERT_REPLY(c, "AUTH_ERROR Username already exists", "REGISTER test_user_spaces password key");
    ASSERT_REPLY(c, "AUTH_ERROR", "LOGIN test_user_spaces");
    ASSERT_REPLY(c, "AUTH_ERROR", "LOGIN test_user_spaces my");
    ASSERT_REPLY(c, "AUTH_OK", "LOGIN test_user_spaces my%%20long%%20pass");
    ASSERT_REPLY(c, "PUBLIC_KEY test_user_spaces key", "GET_PUBLIC_KEY test_user_spaces");

    ASSERT_REPLY(c, "OK", "UPDATE_PROFILE DISPLAY_NAME \"Say %%22hi%%22\"");
    assert(strstr(run(c, "GET_PROFILE"), "Say \\\"hi\\\"") != NULL);
    client_close(c);
    printf("[OK] Registration Rules\n");
}

void test_sessions(void) {
    test_client_t *phone = client_login("test_user_session");
    test_client_t *laptop = client_open();
    char phone_token[SESSION_TOKEN_SIZE], laptop_token[SESSION_TOKEN_SIZE];
    int uid;
    strcpy(phone_token, phone->state.session);
    assert(sscanf(run(laptop, "LOGIN test_user_session password"), "AUTH_OK %d %43s", &uid, laptop_token) == 2);
    assert(strcmp(phone_token, laptop_token) != 0);

    // Токен заменяет пароль при переподключении
    test_client_t *again = client_open();
    ASSERT_REPLY(again, "AUTH_ERROR", "RESUME wrong");
    ASSERT_REPLY(again, "AUTH_ERROR", "RESUME");
    ASSERT_REPLY(again, "AUTH_OK", "RESUME %s", laptop_token);
    ASSERT_REPLY(again, "PROFILE", "GET_PROFILE");

    // Смена пароля завершает остальные сессии
    ASSERT_REPLY(phone, "PASSWORD_ERROR", "CHANGE_PASSWORD wrong new%%20password");
    ASSERT_REPLY(phone, "PASSWORD_ERROR", "CHANGE_PASSWORD password");
    ASSERT_REPLY(phone, "PASSWORD_CHANGED", "CHANGE_PASSWORD password new%%20password");
    ASSERT_REPLY(again, "AUTH_ERROR", "RESUME %s", laptop_token);
    ASSERT_REPLY(again, "AUTH_ERROR", "LOGIN test_user_session password");

    // Выход отзывает токен и снимает вход с соединения
    ASSERT_REPLY(phone, "LOGGED_OUT", "LOGOUT");
    ASSERT_REPLY(phone, "ERROR Not authenticated", "GET_CHATS");
    ASSERT_REPLY(phone, "AUTH_ERROR", "RESUME %s", phone_token);

    client_close(phone);
    client_close(laptop);
    client_close(again);
    printf("[OK] Sessions\n");
}

void test_group_key_rotation(void) {
    test_client_t *alice = client_login("test_user_alice");
    test_client_t *bob = client_login("test_user_bob");
    test_client_t *carol = client_login("test_user_carol");

    int group = reply_id(run(alice, "CREATE_GROUP Team"));
    ASSERT_REPLY(alice, "OK", "ADD_GROUP_MEMBER %d test_user_alice 1 a1", group);
    ASSERT_REPLY(alice, "OK", "ADD_GROUP_MEMBER %d test_user_bob 1 b1", group);
    ASSERT_REPLY(alice, "OK", "ADD_GROUP_MEMBER %d test_user_carol 1 c1", group);
    ASSERT_REPLY(alice, "ERROR", "ADD_GROUP_MEMBER %d test_user_carol 2 c2", group);

    // Каждый видит только собственный ключ
    const char *keys = run(bob, "GET_GROUP_KEYS %d", group);
    assert(strstr(keys, "b1") && !strstr(keys, "a1") && !strstr(keys, "c1"));

    // После удаления участника ключ устарел; новый должен достаться всем оставшимся
    ASSERT_REPLY(alice, "OK", "REMOVE_GROUP_MEMBER %d test_user_carol", group);
    assert(strstr(run(alice, "GET_GROUP_KEYS %d", group), "\"stale\" : true"));
    ASSERT_REPLY(bob, "ERROR", "ROTATE_GROUP_KEY %d 2 test_user_alice a2 test_user_bob b2", group);
    ASSERT_REPLY(alice, "ERROR", "ROTATE_GROUP_KEY %d 2 test_user_alice a2", group);
    ASSERT_REPLY(alice, "ERROR", "ROTATE_GROUP_KEY %d 2 test_user_alice a2 test_user_alice b2", group);
    ASSERT_REPLY(alice, "ERROR", "ROTATE_GROUP_KEY %d 2 test_user_alice a2 test_user_carol c2", group);
    ASSERT_REPLY(alice, "ERROR", "ROTATE_GROUP_KEY %d 3 test_user_alice a2 test_user_bob b2", group);
    ASSERT_REPLY(alice, "OK", "ROTATE_GROUP_KEY %d 2 test_user_alice a2 test_user_bob b2", group);

    // Старая версия остаётся: ею зашифрованы прежние сообщения
    keys = run(bob, "GET_GROUP_KEYS %d", group);
    assert(strstr(keys, "b1") && strstr(keys, "b2") && strstr(keys, "\"stale\" : false"));

    // Новая пара ключей у участника тоже требует смены группового ключа
    ASSERT_REPLY(bob, "OK", "UPDATE_PUBLIC_KEY pub_test_user_bob");
    assert(strstr(run(alice, "GET_GROUP_KEYS %d", group), "\"stale\" : false"));
    ASSERT_REPLY(bob, "OK", "UPDATE_PUBLIC_KEY another");
    assert(strstr(run(alice, "GET_GROUP_KEYS %d", group), "\"stale\" : true"));

    // Когда уходит единственный администратор, его роль получает другой участник
    ASSERT_REPLY(alice, "OK", "LEAVE_GROUP %d", group);
    assert(strstr(run(bob, "GET_GROUP_KEYS %d", group), "\"role\" : \"admin\""));
    ASSERT_REPLY(bob, "OK", "LEAVE_GROUP %d", group);

    client_close(alice);
    client_close(bob);
    client_close(carol);
    PGconn *conn = db_connect(config.db_conninfo);
    PQclear(PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'"));
    db_disconnect(conn);
    printf("[OK] Group Key Rotation\n");
}

void test_access_control(void) {
    PGconn *conn = db_connect(config.db_conninfo);
    if (!conn) {
        printf("[SKIP] Access control tests skipped (Could not connect to database)\n");
        return;
    }
    PQclear(PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'"));

    test_registration_rules();
    test_sessions();
    test_group_key_rotation();

    test_client_t *alice = client_login("test_user_alice");
    test_client_t *bob = client_login("test_user_bob");
    test_client_t *mallory = client_login("test_user_mallory");
    test_client_t *guest = client_open();

    int msg = reply_id(run(alice, "SEND test_user_bob secret"));
    int group = reply_id(run(alice, "CREATE_GROUP Team"));
    assert(msg > 0 && group > 0);
    ASSERT_REPLY(alice, "OK", "ADD_GROUP_MEMBER %d test_user_bob 1 sealed", group);

    // Без входа доступны только REGISTER, LOGIN и EXIT; команды без аргументов не роняют сервер
    ASSERT_REPLY(guest, "ERROR Not authenticated", "GROUP_HISTORY %d", group);
    ASSERT_REPLY(guest, "ERROR Not authenticated", "GROUP_HISTORY");
    ASSERT_REPLY(guest, "ERROR Not authenticated", "SEARCH_USERS test");
    ASSERT_REPLY(alice, "ERROR Bad arguments", "GROUP_HISTORY");
    ASSERT_REPLY(alice, "ERROR Bad arguments", "SEND_GROUP abc text");

    // Посторонний не видит группу и не может в ней ничего менять
    ASSERT_REPLY(mallory, "ERROR", "GROUP_HISTORY %d", group);
    ASSERT_REPLY(mallory, "ERROR", "GET_GROUP_MEMBERS %d", group);
    ASSERT_REPLY(mallory, "ERROR", "GET_GROUP_KEYS %d", group);
    ASSERT_REPLY(mallory, "SEND_FAILED 7", "SEND_GROUP %d REF 7 spam", group);
    ASSERT_REPLY(mallory, "ERROR", "UPDATE_GROUP %d NAME \"pwned\"", group);
    ASSERT_REPLY(mallory, "ERROR", "ADD_GROUP_MEMBER %d test_user_mallory 1 sealed", group);
    ASSERT_REPLY(mallory, "ERROR", "REMOVE_GROUP_MEMBER %d test_user_bob", group);
    ASSERT_REPLY(mallory, "ERROR", "REACT %d x", msg);

    // Обычный участник читает и пишет, но не управляет группой
    ASSERT_REPLY(bob, "GROUP_HISTORY", "GROUP_HISTORY %d", group);
    ASSERT_REPLY(bob, "GROUP_MESSAGE_SENT", "SEND_GROUP %d hello", group);
    ASSERT_REPLY(bob, "ERROR", "UPDATE_GROUP %d NAME \"mine\"", group);
    ASSERT_REPLY(bob, "OK", "REACT %d x", msg);

    // Неудача не выдаётся за успех
    ASSERT_REPLY(mallory, "ERROR", "EDIT_MESSAGE %d hacked", msg);
    ASSERT_REPLY(alice, "SEND_FAILED 5", "SEND test_user_nobody REF 5 hi");
    ASSERT_REPLY(alice, "SEND_FAILED 0", "SEND test_user_alice hi");

    // Номер REF возвращается вместе с id сообщения, в историю он не попадает
    int id, ref;
    assert(sscanf(run(alice, "SEND test_user_bob REF 42 REPLY_TO %d second", msg), "SENT %d %d", &id, &ref) == 2);
    assert(id > msg && ref == 42);
    const char *history = run(bob, "HISTORY test_user_alice");
    assert(strstr(history, "\"chat\" : \"test_user_alice\"") && strstr(history, "\"content\":\"second\""));

    ASSERT_REPLY(mallory, "ERROR", "LEAVE_GROUP %d", group);

    // Удалить сообщение может только автор, и содержимое после этого не отдаётся
    ASSERT_REPLY(mallory, "ERROR", "DELETE_MESSAGE %d", msg);
    ASSERT_REPLY(bob, "ERROR", "DELETE_MESSAGE %d", msg);
    ASSERT_REPLY(alice, "OK", "DELETE_MESSAGE %d", msg);
    assert(strstr(run(bob, "HISTORY test_user_alice"), "secret") == NULL);

    // После удаления из группы доступ пропадает
    ASSERT_REPLY(alice, "OK", "REMOVE_GROUP_MEMBER %d test_user_bob", group);
    ASSERT_REPLY(bob, "ERROR", "GROUP_HISTORY %d", group);

    client_close(alice);
    client_close(bob);
    client_close(mallory);
    client_close(guest);
    PQclear(PQexec(conn, "DELETE FROM users WHERE username LIKE 'test_user_%'"));
    db_disconnect(conn);
    printf("[OK] Protocol Access Control\n");
}

/*
 * Главная функция тестового комплекса.
 * Последовательно запускает все тесты и выводит результат.
 */
int main() {
    assert(sodium_init() >= 0);
    printf("\nStarting Comprehensive Test Suite for Messenger Server\n\n");

    test_config_parser();
    test_config_defaults();
    test_config_missing();
    
    test_avatar();
    
    test_logger();
    
    test_server_init();
    
    test_thread_pool();
    
    test_protocol_parser();
    
    test_command_framing();

    test_full_database_logic();

    test_access_control();

    printf("\nAll tests completed successfully!\n\n");
    return 0;
}