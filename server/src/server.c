#include <stdio.h>      
#include <stdlib.h>    
#include <unistd.h>     
#include <string.h>     
#include <sys/socket.h> 
#include <netinet/in.h> 
#include <arpa/inet.h>  
#include <errno.h>      
#include "server.h"     
#include "thread_pool.h"
#include "logger.h"     

/*
 * Инициализирует TCP-сервер: создаёт сокет, настраивает опции,
 * привязывает к порту и переводит в режим прослушивания.
 * port   — номер порта для прослушивания.
 * backlog — максимальный размер очереди ожидающих соединений.
 * Возвращает файловый дескриптор серверного сокета или -1 при ошибке.
 */
int server_init(int port, int backlog) {
    // Создаём сырой TCP-сокет (IPv4, потоковый, протокол по умолчанию)
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        logger_write("socket() failed: %s", strerror(errno));
        return -1;
    }

    // Разрешаем немедленное повторное использование порта после перезапуска сервера.
    // Без этой опции при повторном запуске может возникать ошибка "Address already in use".
    int opt = 1; // Значение опции: 1 = включить
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) { // Устанавливаем опцию REUSEADDR
        logger_write("setsockopt() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    // Настраиваем структуру адреса сервера
    struct sockaddr_in addr; // Структура для хранения IPv4-адреса и порта
    memset(&addr, 0, sizeof(addr));       // обнуляем структуру
    addr.sin_family = AF_INET;            // семейство IPv4
    addr.sin_addr.s_addr = INADDR_ANY;    // слушаем на всех доступных сетевых интерфейсах
    addr.sin_port = htons(port);          // Преобразуем порт хоста в сетевой порядок байт

    // Привязываем сокет к указанному адресу и порту
    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) { // bind() связывает сокет с адресом
        logger_write("bind() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    // Переводим сокет в режим пассивного ожидания (прослушивания)
    if (listen(fd, backlog) < 0) { // backlog – размер очереди ожидающих соединений
        logger_write("listen() failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

/*
 * Основной цикл приёма входящих TCP-соединений.
 * Блокируется на accept(), пока глобавльный флаг server_running истинен.
 * При поступлении нового клиента передаёт его файловый дескриптор в пул потоков.
 * server_fd — серверный сокет, созданный server_init().
 */
void server_run(int server_fd) {
    struct sockaddr_in client_addr; // Структура для хранения адреса клиента
    socklen_t addr_len = sizeof(client_addr); // Длина структуры адреса (размер в байтах)

    // Принимаем соединения, пока сервер работает
    while (server_running) {
        // Блокирующее ожидание нового клиентского соединения
        int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addr_len);
        
        if (client_fd < 0) {
            // Если accept был прерван системным сигналом (EINTR), продолжаем цикл
            if (errno == EINTR) continue; 
            // Иная ошибка — логируем и продолжаем (сервер не падает)
            logger_write("accept() failed: %s", strerror(errno));
            continue;
        }

        // Преобразуем IP-адрес клиента из бинарного формата в читаемую строку
        char client_ip[INET_ADDRSTRLEN]; // Буфер для строкового IP (максимум 16 байт для IPv4)
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        logger_write("New TCP connection from %s:%d", client_ip, ntohs(client_addr.sin_port));

        // Передаём клиентский сокет в очередь пула потоков для асинхронной обработки
        thread_pool_add_task(client_fd);
    }
}

/*
 * Сигнализирует серверному циклу о необходимости остановки.
 * Устанавливает флаг server_running в false, после чего server_run() завершится.
 */
void server_shutdown(void) {
    server_running = false;
}