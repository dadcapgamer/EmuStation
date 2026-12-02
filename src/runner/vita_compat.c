/* vita_compat.c - what libretro cores expect from the frontend or libc on the Vita.
 *
 * getVMBlock: executable memory for dynarec cores (gpSP, PicoDrive).
 * RetroArch for Vita provides getVMBlock(); cores built with platform=vita call it to get a
 * memory block they can write code into (sceKernelAllocMemBlockForVM). The core declares the
 * size it needs in _newlib_vm_size_user. */
#ifdef __vita__
#include <psp2/kernel/sysmem.h>
#include <errno.h>
#include <malloc.h>
#include <stddef.h>
#include <stdlib.h>

extern int _newlib_vm_size_user __attribute__((weak));

int getVMBlock(void) {
    static int block = -1;
    if (block < 0) {
        int want = &_newlib_vm_size_user ? _newlib_vm_size_user : 0;
        if (want <= 0) return -1;
        unsigned size = ((unsigned)want + 0xFFFFF) & ~0xFFFFFu; /* VM blocks are 1 MiB aligned */
        block = sceKernelAllocMemBlockForVM("emustation_dynarec", size);
    }
    return block;
}

/* mmap/munmap: PicoDrive maps plain anonymous memory for its RAM and caches (RetroArch provides
 * these on the Vita). Only anonymous mappings are supported: page-aligned, zeroed heap memory.
 * Executable memory never goes through here; dynarecs use getVMBlock() above. */
#include <string.h>
#define EMUSTATION_MAP_FAILED ((void *)-1)
void *mmap(void *addr, size_t len, int prot, int flags, int fd, size_t off) {
    (void)addr; (void)prot; (void)flags; (void)off;
    if (fd != -1 || !len) return EMUSTATION_MAP_FAILED;   /* file mappings are not supported */
    void *p = memalign(4096, len);
    if (!p) return EMUSTATION_MAP_FAILED;
    memset(p, 0, len);
    return p;
}

int munmap(void *addr, size_t len) {
    (void)len;
    free(addr);
    return 0;
}

/* newlib on the Vita has memalign() but not posix_memalign() (Genesis Plus GX's LZMA uses it). */
int posix_memalign(void **out, size_t align, size_t size) {
    if (align < sizeof(void *) || (align & (align - 1))) return EINVAL;
    void *p = memalign(align, size);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}
#endif
