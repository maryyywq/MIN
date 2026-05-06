#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"

static char* trim(char *str) {
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return str;
}

bool config_load(const char *filename, server_config_t *cfg) {
    FILE *f = fopen(filename, "r");
    if (!f) {
        perror("fopen config");
        return false;
    }

    // Значения по умолчанию
    cfg->port = 8080;
    cfg->ws_port = 8081;
    cfg->thread_pool_size = 10;
    cfg->max_clients = 100;
    strcpy(cfg->db_conninfo, "dbname=messenger user=postgres password=postgres host=localhost");
    strcpy(cfg->log_file, "server.log");

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';

        char *key = trim(line);
        if (*key == '\0') continue;

        char *value = strchr(key, '=');
        if (!value) continue;
        *value++ = '\0';
        key = trim(key);
        value = trim(value);

        if (strcmp(key, "port") == 0) {
            cfg->port = atoi(value);
        } else if (strcmp(key, "ws_port") == 0) {
            cfg->ws_port = atoi(value);
        } else if (strcmp(key, "thread_pool_size") == 0) {
            cfg->thread_pool_size = atoi(value);
        } else if (strcmp(key, "max_clients") == 0) {
            cfg->max_clients = atoi(value);
        } else if (strcmp(key, "db_conninfo") == 0) {
            strncpy(cfg->db_conninfo, value, sizeof(cfg->db_conninfo) - 1);
        } else if (strcmp(key, "log_file") == 0) {
            strncpy(cfg->log_file, value, sizeof(cfg->log_file) - 1);
        }
    }
    fclose(f);
    return true;
}