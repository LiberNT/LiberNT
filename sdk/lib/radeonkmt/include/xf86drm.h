/*
 * PROJECT:     LiberNT Radeon user-mode transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Minimal xf86drm.h surface for Mesa Gallium radeon winsys over radeonkmt
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <radeonkmt.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DRM_CLOEXEC
#define DRM_CLOEXEC 02000000
#endif
#ifndef DRM_RDWR
#define DRM_RDWR 02
#endif

typedef struct _drmVersion
{
    int version_major;
    int version_minor;
    int version_patchlevel;
    int name_len;
    char *name;
    int date_len;
    char *date;
    int desc_len;
    char *desc;
} drmVersion, *drmVersionPtr;

drmVersionPtr radeonkmt_drmGetVersion(int fd);
void radeonkmt_drmFreeVersion(drmVersionPtr v);

int radeonkmt_drmIoctl(int fd, unsigned long request, void *arg);
int radeonkmt_drmCommandNone(int fd, unsigned long drmCommandIndex);
int radeonkmt_drmCommandRead(int fd, unsigned long drmCommandIndex, void *data, unsigned long size);
int radeonkmt_drmCommandWrite(int fd, unsigned long drmCommandIndex, void *data, unsigned long size);
int radeonkmt_drmCommandWriteRead(int fd, unsigned long drmCommandIndex, void *data, unsigned long size);

int radeonkmt_drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd);
int radeonkmt_drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle);

/* Namespace libdrm symbols so libradeonkmt never collides with other winsys libraries (e.g. v3d) */
#define drmGetVersion       radeonkmt_drmGetVersion
#define drmFreeVersion      radeonkmt_drmFreeVersion
#define drmIoctl            radeonkmt_drmIoctl
#define drmCommandNone      radeonkmt_drmCommandNone
#define drmCommandRead      radeonkmt_drmCommandRead
#define drmCommandWrite     radeonkmt_drmCommandWrite
#define drmCommandWriteRead radeonkmt_drmCommandWriteRead
#define drmPrimeHandleToFD  radeonkmt_drmPrimeHandleToFD
#define drmPrimeFDToHandle  radeonkmt_drmPrimeFDToHandle

#ifdef __cplusplus
}
#endif
