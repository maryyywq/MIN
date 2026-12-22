#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

typedef struct {
    char tcp_address[64];   /* адрес TCP-порта; он без шифрования, поэтому по умолчанию 127.0.0.1 */
    int port;               /* TCP */
    int ws_port;            /* WSS и HTTPS (аватары) */
    int thread_pool_size;   /* сколько TCP-клиентов обслуживается одновременно */
    int max_clients;        /* сколько TCP-клиентов может ждать свободного потока */
    char db_conninfo[256];  /* строка подключения libpq */
    char log_file[256];
} server_config_t;

extern server_config_t config;

/*
 * Читает файл вида "ключ = значение"; '#' начинает комментарий.
 * Для отсутствующих ключей остаются значения по умолчанию.
 * Возвращает false, если файл не открылся или число в нём некорректно.
 */
bool config_load(const char *filename, server_config_t *cfg);

#endif
