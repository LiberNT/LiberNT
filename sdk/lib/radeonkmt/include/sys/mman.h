/*
 * PROJECT:     LiberNT Radeon user-mode transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Minimal sys/mman.h shim redirecting mmap/munmap to radeonkmt
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <radeonkmt.h>

#ifndef PROT_NONE
#define PROT_NONE   0x0
#define PROT_READ   0x1
#define PROT_WRITE  0x2
#define PROT_EXEC   0x4
#endif

#ifndef MAP_SHARED
#define MAP_SHARED  0x01
#define MAP_PRIVATE 0x02
#endif

#ifndef MAP_FAILED
#define MAP_FAILED  ((void *)-1)
#endif

static inline void *mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset)
{
    return radeonkmt_mmap(addr, length, prot, flags, fd, offset);
}

static inline int munmap(void *addr, size_t length)
{
    return radeonkmt_munmap(addr, length);
}
