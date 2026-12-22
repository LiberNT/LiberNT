/*
 * PROJECT:     LiberNT Radeon user-mode transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Public C API for radeonkmt D3DKMT transport (Mesa r600 / Gallium)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef _IOC_NRBITS
#define _IOC_NRBITS     8
#define _IOC_TYPEBITS   8
#define _IOC_SIZEBITS   14
#define _IOC_DIRBITS    2

#define _IOC_NRSHIFT    0
#define _IOC_TYPESHIFT  (_IOC_NRSHIFT + _IOC_NRBITS)
#define _IOC_SIZESHIFT  (_IOC_TYPESHIFT + _IOC_TYPEBITS)
#define _IOC_DIRSHIFT   (_IOC_SIZESHIFT + _IOC_SIZEBITS)

#define _IOC_NONE       0U
#define _IOC_WRITE      1U
#define _IOC_READ       2U

#define _IOC(dir, type, nr, size) \
    (((unsigned long)(dir) << _IOC_DIRSHIFT) | \
     ((unsigned long)(type) << _IOC_TYPESHIFT) | \
     ((unsigned long)(nr) << _IOC_NRSHIFT) | \
     ((unsigned long)(size) << _IOC_SIZESHIFT))

#define _IO(type, nr)           _IOC(_IOC_NONE, (type), (nr), 0)
#define _IOR(type, nr, size)    _IOC(_IOC_READ, (type), (nr), sizeof(size))
#define _IOW(type, nr, size)    _IOC(_IOC_WRITE, (type), (nr), sizeof(size))
#define _IOWR(type, nr, size)   _IOC(_IOC_READ | _IOC_WRITE, (type), (nr), sizeof(size))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define RADEONKMT_MAP_READ          (1u << 0)
#define RADEONKMT_MAP_WRITE         (1u << 1)
#define RADEONKMT_MAP_DISCARD_WHOLE (1u << 2)

int radeonkmt_open_primary(void);
int radeonkmt_open_luid(uint64_t luid64);
int radeonkmt_dup(int fd);
int radeonkmt_close(int fd);
int radeonkmt_is_fd(int fd);
int radeonkmt_is_proxy(int fd);
int radeonkmt_is_available(void);

int radeonkmt_ioctl(int fd, unsigned long request, void *arg);
void *radeonkmt_mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset);
int radeonkmt_munmap(void *addr, size_t length);
int radeonkmt_bo_prepare_map(int fd, uint32_t handle, uint32_t map_flags);

int radeonkmt_query_info(int fd,
                         uint16_t *vendor_id,
                         uint16_t *device_id,
                         uint32_t *family,
                         uint64_t *vram_size,
                         uint64_t *gtt_size);

int radeonkmt_present_blit(int fd,
                           const void *pixels,
                           int dst_x,
                           int dst_y,
                           uint32_t width,
                           uint32_t height,
                           uint32_t src_pitch,
                           uint32_t wait_bo_handle);

#define RADEONKMT_VRAM_PRESENT_ASYNC (1u << 0)

int radeonkmt_has_vram_present(int fd);

int radeonkmt_vram_present(int fd,
                           uint32_t bo_handle,
                           uint64_t bo_offset,
                           uint32_t width,
                           uint32_t height,
                           uint32_t src_pitch,
                           uint32_t flags);

#define RADEONKMT_SHARED_BO_ATTACH 1u
#define RADEONKMT_SHARED_BO_DETACH 2u
#define RADEONKMT_SHARED_BO_QUERY  3u

int radeonkmt_shared_bo_op(int fd,
                           uint32_t op,
                           uint32_t flink_name,
                           uint32_t *consumer_count_out);

#ifdef __cplusplus
}
#endif
