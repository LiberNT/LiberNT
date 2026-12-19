/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Region rectangle counts whose size does not fit 32 bits are refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

/* Sizes are 32-bit, as on i386 */
#define sizeof(...) ((ULONG)sizeof(__VA_ARGS__))
#include "subsystems/win/win32k/gdi/ntgdi/region.c"
#undef sizeof
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

#define LARGE_COUNT 0x10000001
#define DATA_SIZE (sizeof(RGNDATAHEADER) + sizeof(RECT))

static REGION Object;
static RECT Rects[4];
static SIZE_T Requested;
static ULONG Objects;

POBJ NTAPI GDIOBJ_AllocateObject(UCHAR Type, ULONG Size, FLONG Flags)
{
    Objects++;
    memset(&Object, 0, sizeof(Object));
    return &Object.BaseObject;
}

HGDIOBJ NTAPI GDIOBJ_hInsertObject(POBJ Obj, ULONG Owner)
{
    Obj->hHmgr = (HGDIOBJ)(ULONG_PTR)0x40001;
    return Obj->hHmgr;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Requested = NumberOfBytes;
    return NumberOfBytes <= sizeof(Rects) ? Rects : NULL;
}

VOID NTAPI GDIOBJ_vUnlockObject(POBJ Obj) { }
VOID NTAPI GDIOBJ_vDeleteObject(POBJ Obj) { }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
VOID APIENTRY EngSetLastError(ULONG Error) { }
ULONG NTAPI GreGetObjectOwner(HGDIOBJ Object) { return GDI_OBJ_HMGR_POWNED; }
VOID NTAPI GDIOBJ_vSetObjectAttr(POBJ Obj, PVOID Attribute) { }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    static PROCESSINFO Process;

    return &Process;
}

PVOID NTAPI GdiPoolAllocate(PGDI_POOL Pool)
{
    static RGN_ATTR Attribute;

    return &Attribute;
}

int main(void)
{
    const size_t Page = getpagesize();
    PUCHAR Pages = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    LPRGNDATA Data = (LPRGNDATA)(Pages + Page - DATA_SIZE);
    PREGION Region;

    Region = REGION_AllocRgnWithHandle(3);
    HOST_CHECK(Region && Region->rdh.nCount == 3 && Region->rdh.nRgnSize == 3 * sizeof(RECT) && Requested == 3 * sizeof(RECT));

    Requested = 0;
    Region = REGION_AllocRgnWithHandle(LARGE_COUNT);
    HOST_CHECK_MSG(!Region, "a region of 0x%x rectangles got a buffer of %llu bytes", LARGE_COUNT, (unsigned long long)Requested);
    HOST_CHECK(!REGION_AllocRgnWithHandle(-1));

    /* Nothing behind the one rectangle can be read */
    mprotect(Pages + Page, Page, PROT_NONE);
    Data->rdh.dwSize = sizeof(RGNDATAHEADER);
    Data->rdh.iType = RDH_RECTANGLES;
    Data->rdh.nCount = LARGE_COUNT - 1;
    ((PRECT)Data->Buffer)->right = ((PRECT)Data->Buffer)->bottom = 10;
    Objects = 0;
    HOST_CHECK(!NtGdiExtCreateRegion(NULL, DATA_SIZE, Data));
    HOST_CHECK_MSG(!Objects, "a header with more rectangles than its bytes hold was accepted");
    Data->rdh.nCount = 1;
    Objects = 0;
    HOST_CHECK(!NtGdiExtCreateRegion(NULL, sizeof(RGNDATAHEADER) - 1, Data) && !Objects);
    HOST_CHECK(!NtGdiExtCreateRegion(NULL, DATA_SIZE - 1, Data) && !Objects);
    HOST_CHECK(NtGdiExtCreateRegion(NULL, DATA_SIZE, Data) && Objects == 1);
    HOST_CHECK(Object.rdh.rcBound.right == 10 && Object.rdh.rcBound.bottom == 10);
    return HOST_CHECK_DONE();
}
