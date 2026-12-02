/* vfs.c - the libretro file interface (RETRO_ENVIRONMENT_GET_VFS_INTERFACE) for cores that read
 * their own files (gpSP reads the ROM itself, need_fullpath).
 *
 * Why: without it, cores fall back to libretro-common's stdio files, and newlib on the Vita buffers
 * those 1 KB at a time, so a 1 MB read becomes ~1000 tiny memory card reads (gpSP took 4.8 s to
 * load an 8 MB ROM, ~1.7 MB/s). Plain open/read/write go straight to sceIo in one call. */
#include "runner.h"
#include "../common/util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

struct retro_vfs_file_handle {
    int fd;
    char path[PATH_MAX_LEN];
};

static const char *RETRO_CALLCONV v_get_path(struct retro_vfs_file_handle *h) { return h ? h->path : NULL; }

static struct retro_vfs_file_handle *RETRO_CALLCONV v_open(const char *path, unsigned mode, unsigned hints) {
    (void)hints;
    if (!path) return NULL;
    int flags = O_BINARY;
    bool rd = mode & RETRO_VFS_FILE_ACCESS_READ, wr = mode & RETRO_VFS_FILE_ACCESS_WRITE;
    if (rd && wr) flags |= O_RDWR;
    else if (wr) flags |= O_WRONLY;
    else flags |= O_RDONLY;
    if (wr) {
        flags |= O_CREAT;
        if (!(mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING)) flags |= O_TRUNC;
    }
    int fd = open(path, flags, 0666);
    if (fd < 0) return NULL;
    struct retro_vfs_file_handle *h = calloc(1, sizeof(*h));
    if (!h) { close(fd); return NULL; }
    h->fd = fd;
    str_copy(h->path, sizeof(h->path), path);
    return h;
}

static int RETRO_CALLCONV v_close(struct retro_vfs_file_handle *h) {
    if (!h) return -1;
    int r = close(h->fd);
    free(h);
    return r;
}

static int64_t RETRO_CALLCONV v_tell(struct retro_vfs_file_handle *h) { return h ? (int64_t)lseek(h->fd, 0, SEEK_CUR) : -1; }

static int64_t RETRO_CALLCONV v_seek(struct retro_vfs_file_handle *h, int64_t off, int whence) {
    if (!h) return -1;
    int w = whence == RETRO_VFS_SEEK_POSITION_CURRENT ? SEEK_CUR : whence == RETRO_VFS_SEEK_POSITION_END ? SEEK_END : SEEK_SET;
    return (int64_t)lseek(h->fd, (off_t)off, w);
}

static int64_t RETRO_CALLCONV v_size(struct retro_vfs_file_handle *h) {
    if (!h) return -1;
    struct stat st;
    if (fstat(h->fd, &st) == 0) return (int64_t)st.st_size;
    off_t cur = lseek(h->fd, 0, SEEK_CUR), end = lseek(h->fd, 0, SEEK_END);
    lseek(h->fd, cur, SEEK_SET);
    return (int64_t)end;
}

static int64_t RETRO_CALLCONV v_read(struct retro_vfs_file_handle *h, void *s, uint64_t len) {
    if (!h) return -1;
    uint8_t *p = s;
    uint64_t done = 0;
    while (done < len) {   /* sceIo may return short reads on big requests: keep going */
        ssize_t n = read(h->fd, p + done, (size_t)(len - done));
        if (n < 0) return done ? (int64_t)done : -1;
        if (n == 0) break;
        done += (uint64_t)n;
    }
    return (int64_t)done;
}

static int64_t RETRO_CALLCONV v_write(struct retro_vfs_file_handle *h, const void *s, uint64_t len) {
    if (!h) return -1;
    const uint8_t *p = s;
    uint64_t done = 0;
    while (done < len) {
        ssize_t n = write(h->fd, p + done, (size_t)(len - done));
        if (n <= 0) return done ? (int64_t)done : -1;
        done += (uint64_t)n;
    }
    return (int64_t)done;
}

static int RETRO_CALLCONV v_flush(struct retro_vfs_file_handle *h) { return h ? 0 : -1; }
static int RETRO_CALLCONV v_remove(const char *path) { return path ? remove(path) : -1; }
static int RETRO_CALLCONV v_rename(const char *a, const char *b) {
    if (!a || !b) return -1;
    remove(b);   /* the Vita's rename does not overwrite */
    return rename(a, b);
}
static int64_t RETRO_CALLCONV v_truncate(struct retro_vfs_file_handle *h, int64_t len) {
#ifdef __vita__
    (void)h; (void)len;
    return -1;   /* not needed by the cores we ship */
#else
    return h ? (int64_t)ftruncate(h->fd, (off_t)len) : -1;
#endif
}

static struct retro_vfs_interface g_vfs = {
    v_get_path, v_open, v_close, v_size, v_tell, v_seek, v_read, v_write, v_flush, v_remove, v_rename,
    v_truncate,
};

bool vfs_provide(struct retro_vfs_interface_info *info) {
    if (!info || info->required_interface_version > 2) return false;
    info->required_interface_version = 2;
    info->iface = &g_vfs;
    return true;
}
