#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#include "logger.h"

static FILE *log_file = NULL;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

void logger_init(const char *filename) {
    pthread_mutex_lock(&log_mutex);
    log_file = fopen(filename, "a");
    if (!log_file) perror("Failed to open log file");
    pthread_mutex_unlock(&log_mutex);
}

void logger_write(const char *format, ...) {
    pthread_mutex_lock(&log_mutex);
    if (log_file) {
        time_t now = time(NULL);
        struct tm tm;
        char timestamp[32];
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", localtime_r(&now, &tm));
        fprintf(log_file, "[%s] ", timestamp);

        va_list args;
        va_start(args, format);
        vfprintf(log_file, format, args);
        va_end(args);

        fputc('\n', log_file);
        fflush(log_file);   /* чтобы записи не пропали при аварийном завершении */
    }
    pthread_mutex_unlock(&log_mutex);
}

void logger_close(void) {
    pthread_mutex_lock(&log_mutex);
    if (log_file) fclose(log_file);
    log_file = NULL;
    pthread_mutex_unlock(&log_mutex);
}
