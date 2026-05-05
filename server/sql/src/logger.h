#ifndef LOGGER_H
#define LOGGER_H

// Инициализация лог-файла
void logger_init(const char *filename);

// Запись сообщения в лог с временной меткой
void logger_write(const char *format, ...);

// Закрытие лог-файла
void logger_close(void);

#endif