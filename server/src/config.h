#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

/*
 * Structure representing the global server configuration.
 * These values are populated from the configuration file at startup.
 */
typedef struct {
    int port;               // TCP port
    int ws_port;            // Port used for Secure WebSocket (WSS) and HTTPS connections
    int thread_pool_size;   // Number of worker threads handling background tasks
    int max_clients;        // Maximum number of concurrent client connections allowed
    char db_conninfo[256];  // PostgreSQL connection string (DSN)
    char log_file[256];     // Path to the server output log file
} server_config_t;

/* Global configuration instance accessible across different modules */
extern server_config_t config;

/*
 * Parses the configuration file and populates the provided structure.
 * Returns true if the file was read successfully, or false if an error occurred.
 */
bool config_load(const char *filename, server_config_t *cfg);

#endif