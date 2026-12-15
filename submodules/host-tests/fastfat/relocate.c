/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how FatLocateDirent moves a pinned dirent pointer to the search start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>

typedef void VOID;
typedef uint8_t UCHAR;
typedef int32_t LONG;
typedef uint32_t ULONG32;
typedef ULONG32 VBO, *PVBO;
typedef struct { UCHAR Bytes[32]; } DIRENT, *PDIRENT;
typedef void *PBCB;
typedef void *PIRP_CONTEXT;
#define PAGE_SIZE 4096u

static int Unpins;
#define FatUnpinBcb(IRPCONTEXT, BCB) ((void)(IRPCONTEXT), (BCB) = NULL, ++Unpins)
#include "driver.inc"

static _Alignas(4096) DIRENT Page[2 * PAGE_SIZE / sizeof(DIRENT)];

static PDIRENT
moved(VBO From, VBO To)
{
    PDIRENT Dirent = &Page[From / sizeof(DIRENT)];
    PBCB Bcb = Page;
    VBO ByteOffset = From;

    relocate(NULL, To, &Dirent, &Bcb, &ByteOffset);
    assert(Bcb == Page);
    assert(ByteOffset == From);
    return Dirent;
}

int main(void)
{
    PDIRENT Dirent = NULL;
    PBCB Bcb = Page;
    VBO ByteOffset = 0xbe0;

    assert(moved(0xbe0, 0xc00) == &Page[0xc00 / sizeof(DIRENT)]);
    assert(moved(0xbe0, 0xbe0) == &Page[0xbe0 / sizeof(DIRENT)]);
    assert(moved(0xbe0, 0x20) == &Page[0x20 / sizeof(DIRENT)]);
    assert(moved(0xbe0, 0) == &Page[0]);
    assert(moved(PAGE_SIZE + 0x40, PAGE_SIZE) == &Page[PAGE_SIZE / sizeof(DIRENT)]);
    assert(Unpins == 0);

    relocate(NULL, PAGE_SIZE, &Dirent, &Bcb, &ByteOffset);
    assert(Bcb == NULL);
    assert(Unpins == 1);
    return 0;
}
