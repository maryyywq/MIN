#ifndef LOGGER_H
#define LOGGER_H

/* Потокобезопасный журнал. До logger_init и после logger_close сообщения отбрасываются. */
void logger_init(const char *filename);
void logger_write(const char *format, ...) __attribute__((format(printf, 1, 2)));
void logger_close(void);

#endif
