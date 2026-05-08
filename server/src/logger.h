#ifndef LOGGER_H
#define LOGGER_H

/* 
 * Initializes the logging system by opening or creating the specified log file 
 * in append mode. Must be called before any logging occurs.
 */
void logger_init(const char *filename);

/* 
 * Writes a formatted message to the log file. 
 * Automatically prepends the current timestamp to the message.
 * This function is thread-safe and can be called concurrently from multiple threads.
 */
void logger_write(const char *format, ...);

/* 
 * Safely flushes and closes the active log file.
 */
void logger_close(void);

#endif