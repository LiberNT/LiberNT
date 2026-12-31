/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver can list more than 256 source modes, and a full mode list stays usable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include <hostrt.h>

/* The Intel HD Graphics 620 of issue #4513 lists 33 sizes in 8 formats each, the native 3840 x 2160 last */
#define SIZES 33
#define FORMATS 8

static VOID
TestSourceModes(VOID)
{
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *Interface = NULL;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *Mode = NULL, *Next;
    D3DKMDT_HVIDPNSOURCEMODESET Set = NULL;
    D3DKMDT_VIDPN_SOURCE_MODE *New;
    static DXGKP_VIDPN VidPn;
    ULONG Size, Format, Refused = 0, Listed = 0, Native = 0;
    SIZE_T Count = 0;
    NTSTATUS Status;

    VidPn.Signature = DXGKP_VIDPN_SIGNATURE;
    VidPn.NumSources = 1;
    InitializeListHead(&VidPn.PendingObjects);
    Status = VidPn_CreateNewSourceModeSet((D3DKMDT_HVIDPN)&VidPn, 0, &Set, &Interface);
    HOST_CHECK(Status == STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        return;

    for (Size = 0; Size < SIZES; Size++)
    {
        for (Format = 0; Format < FORMATS; Format++)
        {
            Status = Interface->pfnCreateNewModeInfo(Set, &New);
            if (Status != STATUS_SUCCESS)
            {
                HOST_CHECK_MSG(FALSE, "no mode object, status 0x%08x", (unsigned)Status);
                return;
            }
            New->Type = D3DKMDT_RMT_GRAPHICS;
            New->Format.Graphics.PrimSurfSize.cx = Size == SIZES - 1 ? 3840 : 640 + Size * 8;
            New->Format.Graphics.PrimSurfSize.cy = Size == SIZES - 1 ? 2160 : 480;
            New->Format.Graphics.VisibleRegionSize = New->Format.Graphics.PrimSurfSize;
            New->Format.Graphics.Stride = New->Format.Graphics.PrimSurfSize.cx * 4;
            New->Format.Graphics.PixelFormat = (D3DDDIFORMAT)(D3DDDIFMT_A8R8G8B8 + Format);
            New->Format.Graphics.ColorBasis = D3DKMDT_CB_SRGB;
            New->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
            Status = Interface->pfnAddMode(Set, New);
            if (Status != STATUS_SUCCESS)
            {
                Refused++;
                Interface->pfnReleaseModeInfo(Set, New);
            }
        }
    }
    HOST_CHECK_MSG(Refused == 0, "%u modes refused", (unsigned)Refused);
    HOST_CHECK(IsListEmpty(&VidPn.PendingObjects));
    HOST_CHECK(Interface->pfnGetNumModes(Set, &Count) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Count == SIZES * FORMATS, "%u modes", (unsigned)Count);

    Status = Interface->pfnAcquireFirstModeInfo(Set, &Mode);
    while (Status == STATUS_SUCCESS)
    {
        Listed++;
        if (Mode->Format.Graphics.PrimSurfSize.cx == 3840 && Mode->Format.Graphics.PrimSurfSize.cy == 2160)
            Native++;
        Status = Interface->pfnAcquireNextModeInfo(Set, Mode, &Next);
        Interface->pfnReleaseModeInfo(Set, Mode);
        Mode = Next;
    }
    HOST_CHECK_MSG(Listed == SIZES * FORMATS, "%u modes listed", (unsigned)Listed);
    HOST_CHECK_MSG(Native == FORMATS, "3840 x 2160 is listed %u times", (unsigned)Native);
    ExFreePoolWithTag(Set, TAG_DXGK_MODESET);
}

static VOID
TestFullModeList(VOID)
{
    CONST ULONG Room = DXGKP_DISPLAY_MODE_INDEX_MASK + 1;
    D3DKMDT_VIDPN_SOURCE_MODE Source = { 0 };
    D3DKMDT_VIDEO_SIGNAL_INFO Target = { 0 };
    DXGKP_DISPLAY_MODE_CACHE *Cache;
    ULONG Index, Failed = 0;

    Cache = ExAllocatePoolZero(PagedPool, sizeof(*Cache), TAG_DXGK_MODESET);
    HOST_CHECK(Cache != NULL);
    if (Cache == NULL)
        return;
    Source.Type = D3DKMDT_RMT_GRAPHICS;
    Source.Format.Graphics.PrimSurfSize.cy = 480;
    Source.Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
    Target.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    for (Index = 0; Index < Room; Index++)
    {
        Source.Format.Graphics.PrimSurfSize.cx = 640 + Index;
        if (DxgkpAppendDisplayMode(Cache, &Source, &Target, D3DKMDT_VPPR_IDENTITY) != STATUS_SUCCESS)
            Failed++;
    }
    HOST_CHECK(Failed == 0);
    HOST_CHECK(Cache->Count == Room);

    /* A failure here would throw the whole list away, with the current mode in it */
    Source.Format.Graphics.PrimSurfSize.cx = 640 + Room;
    HOST_CHECK(DxgkpAppendDisplayMode(Cache, &Source, &Target, D3DKMDT_VPPR_IDENTITY) == STATUS_SUCCESS);
    HOST_CHECK(Cache->Count == Room);
    HOST_CHECK(Cache->Entries[0].Mode.Width == 640);
    HOST_CHECK(Cache->Entries[Room - 1].Mode.Width == 640 + Room - 1);
    DxgkpFreeDisplayModeCache(Cache);
}

int
main(void)
{
    TestSourceModes();
    TestFullModeList();
    return HOST_CHECK_DONE();
}
