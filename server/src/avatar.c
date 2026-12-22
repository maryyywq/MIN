#include <sodium.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "avatar.h"
#include "logger.h"

/* Каталог uploads раздаётся по HTTP, поэтому пропускаем только растровые картинки (SVG может содержать скрипт). */
static bool is_supported_image(const unsigned char *data, size_t len) {
    if (len < 12) return false;
    return memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0
        || memcmp(data, "\xff\xd8\xff", 3) == 0
        || memcmp(data, "GIF8", 4) == 0
        || (memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0);
}

/* Пишем во временный файл и переименовываем, чтобы по HTTP не отдалась половина картинки. */
static bool write_file(const char *path, const unsigned char *data, size_t len) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (ok && rename(tmp, path) == 0) return true;
    remove(tmp);
    return false;
}

char *save_avatar(int id, const char *prefix, const char *base64_data) {
    const char *comma = strchr(base64_data, ',');
    const char *encoded = comma ? comma + 1 : base64_data;

    unsigned char *image = malloc(MAX_AVATAR_SIZE);
    if (!image) return NULL;

    size_t len = 0;
    bool ok = sodium_base642bin(image, MAX_AVATAR_SIZE, encoded, strlen(encoded), NULL, &len, NULL,
                                sodium_base64_VARIANT_ORIGINAL) == 0
           && is_supported_image(image, len);

    char *url = NULL;
    if (ok) {
        char path[128];
        snprintf(path, sizeof(path), "uploads/%s_%d.png", prefix, id);
        mkdir("uploads", 0755);
        if (write_file(path, image, len)) {
            /* Имя файла не меняется, поэтому версия в URL нужна, чтобы браузер не взял старую картинку из кэша. */
            if (asprintf(&url, "/%s?v=%lld", path, (long long)time(NULL)) < 0) url = NULL;
        } else {
            logger_write("[ERROR] Cannot write avatar %s", path);
        }
    }
    free(image);
    return url;
}
