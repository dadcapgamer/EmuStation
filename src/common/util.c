#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#ifndef O_BINARY
#define O_BINARY 0
#endif
#include <time.h>
#ifndef __vita__
#include <sys/time.h>
#endif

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
    /* wall-clock time to the millisecond, so steps can be timed across the frontend -> runner hand-off */
    char ts[16];
#ifdef __vita__
    SceDateTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    snprintf(ts, sizeof(ts), "%02d:%02d:%02d.%03d", t.hour, t.minute, t.second, (int)(t.microsecond / 1000));
    sceClibPrintf("[emustation] %s %s\n", ts, buf);
    /* also append to ux0:data/EmuStation/log.txt, so hardware problems can be read back. The file
     * stays open (one write per line): opening and closing it for every line cost ~40 ms on the
     * memory card, a visible hitch whenever the tick or menu timing lines were written. */
    static int log_fd = -1;
    if (log_fd < 0) log_fd = open("ux0:data/EmuStation/log.txt", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (log_fd >= 0) {
        char line[1100];
        int n = snprintf(line, sizeof(line), "%s %s\n", ts, buf);
        if (n > 0) write(log_fd, line, (size_t)MIN(n, (int)sizeof(line) - 1));
    }
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm lt;
    localtime_r(&tv.tv_sec, &lt);
    snprintf(ts, sizeof(ts), "%02d:%02d:%02d.%03d", lt.tm_hour, lt.tm_min, lt.tm_sec, (int)(tv.tv_usec / 1000));
    fprintf(stderr, "[emustation] %s %s\n", ts, buf);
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

/* Whole-file reads and writes use open/read/write in one call: newlib's stdio on the Vita buffers
 * 1 KB at a time, which made a 512 KB ROM take 150 ms and save states 130-250 ms to load. */
void *file_read_all(const char *path, size_t *out_size) {
    int fd = open(path, O_RDONLY | O_BINARY);
    if (fd < 0) return NULL;
    struct stat st;
    off_t n = fstat(fd, &st) == 0 ? st.st_size : lseek(fd, 0, SEEK_END);
    if (n < 0 || lseek(fd, 0, SEEK_SET) < 0) { close(fd); return NULL; }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { close(fd); return NULL; }
    size_t got = 0;
    while (got < (size_t)n) {
        ssize_t r = read(fd, buf + got, (size_t)n - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    buf[got] = 0;
    if (out_size) *out_size = got;
    return buf;
}

bool file_write_all(const char *path, const void *data, size_t size) {
    /* Write to a temp file then rename so a crash never leaves a half-written save. */
    char tmp[PATH_MAX_LEN];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
    if (fd < 0) return false;
    const char *p = data;
    size_t done = 0;
    while (done < size) {
        ssize_t w = write(fd, p + done, size - done);
        if (w <= 0) break;
        done += (size_t)w;
    }
    bool ok = (close(fd) == 0) && done == size;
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
