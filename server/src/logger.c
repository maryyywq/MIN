#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include "logger.h"

/* Pointer to the active log file */
static FILE *log_file = NULL;

/* Mutex to ensure thread-safe concurrent writes to the log file */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

void logger_init(const char *filename) {
    log_file = fopen(filename, "a");
    if (!log_file) {
        perror("Failed to open log file");
    }
}

void logger_write(const char *format, ...) {
    if (!log_file) return;
    
    // Lock the mutex to prevent text scrambling from concurrent threads
    pthread_mutex_lock(&log_mutex);
    
    // Generate the current local time timestamp
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char time_buf[64];
    strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", tm_info);
    
    // Write the timestamp prefix
    fprintf(log_file, "[%s] ", time_buf);
    
    // Process the variable arguments and write the formatted message
    va_list args;
    va_start(args, format);
    vfprintf(log_file, format, args);
    va_end(args);
    
    fprintf(log_file, "\n");
    
    // Flush immediately to ensure logs are written even if the server crashes
    fflush(log_file);
    
    pthread_mutex_unlock(&log_mutex);
}

void logger_close(void) {
    if (log_file) {
        fclose(log_file);
        log_file = NULL;
    }
}