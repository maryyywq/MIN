#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "connection.h"

/*
 * Выполняет одну команду текстового протокола и отвечает клиенту через send_response().
 * Список команд — таблица commands в protocol.c. Строка cmd изменяется при разборе.
 */
void process_command(client_state_t *state, char *cmd);

#endif
