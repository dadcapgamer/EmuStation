/* util.h - small portable helpers shared by the frontend and the runner. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#define PATH_MAX_LEN 512

void log_msg(const char *fmt, ...);
#define LOG(...) log_msg(__VA_ARGS__)

/* Bounded string copy / append that always NUL-terminate. */
void str_copy(char *dst, size_t cap, const char *src);
void str_append(char *dst, size_t cap, const char *src);
bool str_ends_with_ci(const char *s, const char *suffix);
int  str_cmp_ci(const char *a, const char *b);
char *str_trim(char *s);

void path_join(char *dst, size_t cap, const char *a, const char *b);
const char *path_filename(const char *path);
/* "Foo Bar (USA).gba" -> "Foo Bar (USA)" */
void path_stem(char *dst, size_t cap, const char *path);
const char *path_ext(const char *path); /* returns ".gba" or "" */

bool file_exists(const char *path);
bool dir_exists(const char *path);
int64_t file_size(const char *path);
bool mkdir_p(const char *path);
/* Reads a whole file. Caller frees. Returns NULL on failure. */
void *file_read_all(const char *path, size_t *out_size);
bool file_write_all(const char *path, const void *data, size_t size);
bool file_remove(const char *path);

int64_t time_now_epoch(void);
uint32_t fnv1a(const void *data, size_t len);
