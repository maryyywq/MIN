#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"

/*
 * Helper function to trim leading and trailing whitespace from a string.
 * It modifies the original string in place and returns a pointer to the 
 * first non-whitespace character.
 */
static char* trim(char *str) {
    // Skip leading whitespace characters
    while (isspace((unsigned char)*str)) str++;
    
    if (*str == 0) return str;
    
    // Trim trailing whitespace by moving the null terminator backwards
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    
    return str;
}

/*
 * Loads server configuration from a key-value text file.
 * If the file is missing or a key is not specified, safe default values are used.
 * Lines starting with '#' or containing '#' are treated as comments and ignored.
 */
bool config_load(const char *filename, server_config_t *cfg) {
    FILE *f = fopen(filename, "r");
    if (!f) {
        perror("fopen config error");
        return false;
    }

    // Initialize with safe fallback default values
    cfg->port = 8080;
    cfg->ws_port = 8081;
    cfg->thread_pool_size = 10;
    cfg->max_clients = 100;
    strcpy(cfg->db_conninfo, "dbname=messenger user=postgres password=postgres host=localhost");
    strcpy(cfg->log_file, "server.log");

    char line[256];
    
    // Parse the configuration file line by line
    while (fgets(line, sizeof(line), f)) {
        // Strip out comments (ignore everything after the '#' character)
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';

        // Trim the line to handle blank lines and indentation
        char *key = trim(line);
        if (*key == '\0') continue;

        // Find the '=' delimiter separating the key and the value
        char *value = strchr(key, '=');
        if (!value) continue;
        
        // Split the string and trim both the key and the extracted value
        *value++ = '\0';
        key = trim(key);
        value = trim(value);

        // Map the parsed keys to the configuration structure fields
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