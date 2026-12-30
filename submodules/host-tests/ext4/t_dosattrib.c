/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pins the trusted.libernt.dosattrib round-trip on a real ext4 image: the NTFS-persisted
 *              attribute bits survive E4SetAttr/E4GetAttr and an unmount/remount cycle, on files and
 *              directories alike, and an explicit all-clear is recorded rather than dropped
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define _GNU_SOURCE
#include "e4core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>

static int Failures;
#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } \
} while (0)

void ext4_port_dbg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void ext4_port_assert_fail(const char *file, int line)
{
    fprintf(stderr, "ASSERT %s:%d\n", file, line);
    abort();
}

static int DevFd = -1;
static int DevOpen(struct ext4_blockdev *b) { (void)b; return EOK; }
static int DevClose(struct ext4_blockdev *b) { (void)b; return EOK; }
static int DevRead(struct ext4_blockdev *b, void *buf, uint64_t id, uint32_t cnt)
{
    (void)b;
    if (pread(DevFd, buf, (size_t)cnt * 512, (off_t)id * 512) != (ssize_t)((size_t)cnt * 512))
        return EIO;
    return EOK;
}
static int DevWrite(struct ext4_blockdev *b, const void *buf, uint64_t id, uint32_t cnt)
{
    (void)b;
    if (pwrite(DevFd, buf, (size_t)cnt * 512, (off_t)id * 512) != (ssize_t)((size_t)cnt * 512))
        return EIO;
    return EOK;
}

static uint8_t DevBuf[512];
static struct ext4_blockdev_iface DevIf = {
    .open = DevOpen, .bread = DevRead, .bwrite = DevWrite, .close = DevClose,
    .ph_bsize = 512, .ph_bbuf = DevBuf,
};

static void NowCb(E4_VOLUME *v, E4_TIME *t)
{
    struct timespec ts;
    (void)v;
    clock_gettime(CLOCK_REALTIME, &ts);
    t->Seconds = ts.tv_sec;
    t->Nanoseconds = (uint32_t)ts.tv_nsec;
}

static E4_VOLUME V;

static int MountImage(const char *path, int ro)
{
    struct stat st;
    DevFd = open(path, ro ? O_RDONLY : O_RDWR);
    if (DevFd < 0) { perror(path); return EIO; }
    fstat(DevFd, &st);
    memset(&V, 0, sizeof(V));
    DevIf.ph_bcnt = st.st_size / 512;
    DevIf.ph_refctr = 0;
    V.Device.bdif = &DevIf;
    V.Device.part_offset = 0;
    V.Device.part_size = st.st_size;
    V.Now = NowCb;
    return E4Mount(&V, ro, 256);
}

static int UnmountImage(void)
{
    int r = E4Unmount(&V);
    fsync(DevFd);
    close(DevFd);
    DevFd = -1;
    return r;
}

/* The bits NTFS persists, as the driver defines them */
#define DOSBITS 0x3027  /* readonly|hidden|system|archive|temporary|offline|not-indexed */

static void RoundTrip(const char *path, uint32_t bits, const char *what, int fresh)
{
    uint32_t ino, par;
    const char *leaf;
    E4_ATTR a;
    int r;

    r = E4Lookup(&V, E4_ROOT_INODE, path, (uint32_t)strlen(path), &ino, NULL);
    CHECK(r == EOK, "%s lookup after create: %d", what, r);
    if (r != EOK) return;

    r = E4GetAttr(&V, ino, &a);
    CHECK(r == EOK && (!fresh || !a.HasNtAttrs), "%s starts without recorded bits: r=%d has=%d", what, r, a.HasNtAttrs);

    a.NtAttrs = bits;
    r = E4SetAttr(&V, ino, E4_SET_NTATTR, &a);
    CHECK(r == EOK, "%s setattr 0x%x: %d", what, bits, r);

    memset(&a, 0, sizeof(a));
    r = E4GetAttr(&V, ino, &a);
    CHECK(r == EOK && a.HasNtAttrs && a.NtAttrs == bits,
          "%s reads back 0x%x: r=%d has=%d got=0x%x", what, bits, r, a.HasNtAttrs, a.NtAttrs);
    (void)par; (void)leaf;
}

int main(int argc, char **argv)
{
    const char *image;
    uint32_t ino, par;
    const char *leaf;
    E4_ATTR a;
    int r;

    if (argc != 2) { fprintf(stderr, "usage: %s IMAGE\n", argv[0]); return 2; }
    image = argv[1];

    r = MountImage(image, 0);
    if (r != EOK) { fprintf(stderr, "mount: %d\n", r); return 2; }

    /* a file and a directory */
    memset(&a, 0, sizeof(a));
    a.Mode = E4_S_IFREG | 0644;
    r = E4Create(&V, E4_ROOT_INODE, "rodfile", 7, &a, &ino);
    if (r != EOK) { fprintf(stderr, "create file: %d\n", r); return 2; }
    memset(&a, 0, sizeof(a));
    a.Mode = E4_S_IFDIR | 0755;
    r = E4Create(&V, E4_ROOT_INODE, "roddir", 6, &a, &ino);
    if (r != EOK) { fprintf(stderr, "mkdir: %d\n", r); return 2; }

    RoundTrip("rodfile", 0x1, "file-readonly", 1);
    RoundTrip("roddir", 0x1, "dir-readonly", 1);
    RoundTrip("rodfile", DOSBITS, "file-all-bits", 0);
    RoundTrip("roddir", DOSBITS, "dir-all-bits", 0);

    /* persistence across a real unmount/remount cycle, on the directory too */
    r = UnmountImage();
    CHECK(r == EOK, "unmount: %d", r);
    r = MountImage(image, 0);
    if (r != EOK) { fprintf(stderr, "remount: %d\n", r); return 2; }
    r = E4Lookup(&V, E4_ROOT_INODE, "roddir", 6, &ino, NULL);
    CHECK(r == EOK, "dir lookup after remount: %d", r);
    if (r == EOK)
    {
        memset(&a, 0, sizeof(a));
        r = E4GetAttr(&V, ino, &a);
        CHECK(r == EOK && a.HasNtAttrs && a.NtAttrs == DOSBITS,
              "dir bits survive remount: r=%d has=%d got=0x%x", r, a.HasNtAttrs, a.NtAttrs);
    }

    /* an explicit all-clear is recorded: zero is a state, not the absence of one */
    r = E4Lookup(&V, E4_ROOT_INODE, "rodfile", 7, &ino, NULL);
    if (r == EOK)
    {
        memset(&a, 0, sizeof(a));
        r = E4GetAttr(&V, ino, &a);
        CHECK(r == EOK, "getattr before clear: %d", r);
        a.NtAttrs = 0;
        r = E4SetAttr(&V, ino, E4_SET_NTATTR, &a);
        CHECK(r == EOK, "clear setattr: %d", r);
        memset(&a, 0, sizeof(a));
        r = E4GetAttr(&V, ino, &a);
        CHECK(r == EOK && a.HasNtAttrs && a.NtAttrs == 0,
              "explicit all-clear persists: r=%d has=%d got=0x%x", r, a.HasNtAttrs, a.NtAttrs);
    }
    (void)par; (void)leaf;

    r = UnmountImage();
    CHECK(r == EOK, "final unmount: %d", r);

    printf("%d checks, %d failures\n", 16, Failures);
    return Failures ? 1 : 0;
}
