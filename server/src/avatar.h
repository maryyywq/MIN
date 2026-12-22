#ifndef AVATAR_H
#define AVATAR_H

#define MAX_AVATAR_SIZE (1024 * 1024)

/*
 * Сохраняет картинку (Base64, с префиксом data:...;base64, или без него) в uploads/<prefix>_<id>.png.
 * Принимает только PNG, JPEG, GIF и WebP размером до MAX_AVATAR_SIZE.
 * Возвращает URL файла (освобождает вызывающий) или NULL, если данные не подошли.
 */
char *save_avatar(int id, const char *prefix, const char *base64_data);

#endif
