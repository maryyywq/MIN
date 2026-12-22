#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

static char *trim(char *str) {
    while (isspace((unsigned char)*str)) str++;
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) len--;
    str[len] = '\0';
    return str;
}

static bool parse_number(const char *key, const char *value, int *out) {
    char *end;
    long number = strtol(value, &end, 10);
    if (end == value || *end || number < 1 || number > 65535) {
        fprintf(stderr, "Config: %s must be a number from 1 to 65535, got '%s'\n", key, value);
        return false;
    }
    *out = (int)number;
    return true;
}

static bool apply_option(server_config_t *cfg, const char *key, const char *value) {
    if (strcmp(key, "port") == 0) return parse_number(key, value, &cfg->port);
    if (strcmp(key, "ws_port") == 0) return parse_number(key, value, &cfg->ws_port);
    if (strcmp(key, "thread_pool_size") == 0) return parse_number(key, value, &cfg->thread_pool_size);
    if (strcmp(key, "max_clients") == 0) return parse_number(key, value, &cfg->max_clients);

    if (strcmp(key, "tcp_address") == 0) snprintf(cfg->tcp_address, sizeof(cfg->tcp_address), "%s", value);
    else if (strcmp(key, "db_conninfo") == 0) snprintf(cfg->db_conninfo, sizeof(cfg->db_conninfo), "%s", value);
    else if (strcmp(key, "log_file") == 0) snprintf(cfg->log_file, sizeof(cfg->log_file), "%s", value);
    else fprintf(stderr, "Config: unknown option '%s' ignored\n", key);
    return true;
}

bool config_load(const char *filename, server_config_t *cfg) {
    FILE *f = fopen(filename, "r");
    if (!f) {
        perror(filename);
        return false;
    }

    *cfg = (server_config_t){
        .tcp_address = "127.0.0.1",
        .port = 8080,
        .ws_port = 8081,
        .thread_pool_size = 10,
        .max_clients = 100,
        .db_conninfo = "dbname=messenger user=postgres password=postgres host=localhost",
        .log_file = "server.log",
    };

    char line[512];
    bool ok = true;
    while (ok && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "#")] = '\0';
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = '\0';
        ok = apply_option(cfg, trim(line), trim(value));
    }
    fclose(f);
    return ok;
}
