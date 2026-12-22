#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"

/*
 * Вспомогательная функция для удаления начальных и конечных пробелов в строке.
 * Изменяет исходную строку и возвращает указатель на первый значимый символ.
 */
static char* trim(char *str) {
    // Пропускаем все пробельные символы в начале строки
    while (isspace((unsigned char)*str)) str++;
    
    // Если после пропуска дошли до конца — строка пуста
    if (*str == 0) return str;
    
    // Удаляем пробельные символы в конце, сдвигая нуль-терминатор влево
    char *end = str + strlen(str) - 1;   // указатель на последний символ
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';                       // обрезаем строку после последнего значимого символа
    
    return str;
}

/*
 * Загружает конфигурацию сервера из текстового файла формата «ключ = значение».
 * Если файл отсутствует или какой-то ключ не задан, используются безопасные значения по умолчанию.
 * Строки, начинающиеся с '#' или содержащие '#', считаются комментариями и игнорируются.
 */
bool config_load(const char *filename, server_config_t *cfg) {
    // Открываем файл конфигурации для чтения
    FILE *f = fopen(filename, "r");
    if (!f) {
        perror("fopen config error");   // выводим системное сообщение об ошибке
        return false;
    }

    // Устанавливаем безопасные значения по умолчанию (fallback)
    cfg->port = 8080;
    strcpy(cfg->tcp_address, "127.0.0.1");
    cfg->ws_port = 8081;
    cfg->thread_pool_size = 10;
    cfg->max_clients = 100;
    strcpy(cfg->db_conninfo, "dbname=messenger user=postgres password=postgres host=localhost");
    strcpy(cfg->log_file, "server.log");

    char line[256];   // буфер для чтения строк файла
    
    // Читаем файл построчно
    while (fgets(line, sizeof(line), f)) {
        // Отсекаем комментарии: всё, что идёт после символа '#', удаляем
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';

        // Удаляем начальные и конечные пробелы в строке
        char *key = trim(line);
        if (*key == '\0') continue;   // пустая строка — пропускаем

        // Ищем разделитель '=' между ключом и значением
        char *value = strchr(key, '=');
        if (!value) continue;          // нет '=' — строка некорректна, пропускаем
        
        // Разделяем строку на ключ и значение (заменяем '=' на '\0')
        *value++ = '\0';
        key = trim(key);               // очищаем ключ от лишних пробелов
        value = trim(value);           // очищаем значение от лишних пробелов

        // Сопоставляем распарсенный ключ с полями структуры конфигурации
        if (strcmp(key, "port") == 0) {
            cfg->port = atoi(value);
        } else if (strcmp(key, "ws_port") == 0) {
            cfg->ws_port = atoi(value);
        } else if (strcmp(key, "thread_pool_size") == 0) {
            cfg->thread_pool_size = atoi(value);
        } else if (strcmp(key, "max_clients") == 0) {
            cfg->max_clients = atoi(value);
        } else if (strcmp(key, "db_conninfo") == 0) {
            // Копируем строку подключения к БД с ограничением длины, чтобы не переполнить буфер
            strncpy(cfg->db_conninfo, value, sizeof(cfg->db_conninfo) - 1);
            // Принудительно добавляем завершающий нуль (strncpy не делает этого, если строка длиннее буфера)
            cfg->db_conninfo[sizeof(cfg->db_conninfo) - 1] = '\0';
        } else if (strcmp(key, "tcp_address") == 0) {
            snprintf(cfg->tcp_address, sizeof(cfg->tcp_address), "%s", value);
        } else if (strcmp(key, "log_file") == 0) {
            strncpy(cfg->log_file, value, sizeof(cfg->log_file) - 1);
            cfg->log_file[sizeof(cfg->log_file) - 1] = '\0';
        }
    }
    
    fclose(f);
    return true;
}
