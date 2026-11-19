#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef __vita__
#include <psp2/kernel/clib.h>
#include <psp2/io/stat.h>
#include <psp2/rtc.h>
#endif

void log_msg(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
#ifdef __vita__
    sceClibPrintf("[crescent] %s\n", buf);
#else
    fprintf(stderr, "[crescent] %s\n", buf);
#endif
}

void str_copy(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    if (!src) src = "";
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

void str_append(char *dst, size_t cap, const char *src) {
    size_t len = strlen(dst);
    if (len < cap) str_copy(dst + len, cap - len, src);
}

bool str_ends_with_ci(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && str_cmp_ci(s + a - b, suffix) == 0;
}

int str_cmp_ci(const char *a, const char *b) {
    for (;; a++, b++) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb || !ca) return ca - cb;
    }
}

char *str_trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

void path_join(char *dst, size_t cap, const char *a, const char *b) {
    char tmp[PATH_MAX_LEN];
    size_t la = strlen(a);
    if (la && (a[la - 1] == '/' || a[la - 1] == ':'))
        snprintf(tmp, sizeof(tmp), "%s%s", a, b);
    else
        snprintf(tmp, sizeof(tmp), "%s/%s", a, b);
    str_copy(dst, cap, tmp);
}

const char *path_filename(const char *path) {
    const char *s = strrchr(path, '/');
    const char *c = strrchr(path, ':');
    if (c > s) s = c;
    return s ? s + 1 : path;
}

const char *path_ext(const char *path) {
    const char *base = path_filename(path);
    const char *dot = strrchr(base, '.');
    return dot ? dot : "";
}

void path_stem(char *dst, size_t cap, const char *path) {
    str_copy(dst, cap, path_filename(path));
    char *dot = strrchr(dst, '.');
    if (dot && dot != dst) *dot = 0;
}

bool file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && !S_ISDIR(st.st_mode);
}

bool dir_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int64_t file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (int64_t)st.st_size : -1;
}

static bool mkdir_one(const char *p) {
#ifdef __vita__
    int r = sceIoMkdir(p, 0777);
    return r >= 0 || dir_exists(p);
#else
    return mkdir(p, 0777) == 0 || errno == EEXIST;
#endif
}

bool mkdir_p(const char *path) {
    char tmp[PATH_MAX_LEN];
    str_copy(tmp, sizeof(tmp), path);
    size_t len = strlen(tmp);
    if (len && tmp[len - 1] == '/') tmp[len - 1] = 0;
    char *start = strchr(tmp, ':'); /* skip "ux0:" device prefix */
    start = start ? start + 1 : tmp;
    if (*start == '/') start++;
    for (char *p = start; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir_one(tmp);
            *p = '/';
        }
    }
    return mkdir_one(tmp);
}

void *file_read_all(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    if (out_size) *out_size = got;
    return buf;
}

bool file_write_all(const char *path, const void *data, size_t size) {
    /* Write to a temp file then rename so a crash never leaves a half-written save. */
    char tmp[PATH_MAX_LEN];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(tmp); return false; }
    remove(path); /* Vita's rename does not overwrite */
    return rename(tmp, path) == 0;
}

bool file_remove(const char *path) { return remove(path) == 0; }

int64_t time_now_epoch(void) { return (int64_t)time(NULL); }

uint32_t fnv1a(const void *data, size_t len) {
    const uint8_t *p = data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
