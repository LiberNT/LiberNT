/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two displays that ask for the hardware pointer at the same time both get it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static NTSTATUS CapsStatus;
static ULONG Color, Queries;
static BOOLEAN OtherAsks;

static NTSTATUS Ask(ULONG Source, PVIDEO_POINTER_CAPABILITIES Caps)
{
    ULONG_PTR Returned;

    RtlZeroMemory(Caps, sizeof(*Caps));
    return DxgkpPointerControl(&Adapter, Source, IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES, Caps, 0, sizeof(*Caps), &Returned);
}

/* The second display asks while the first one waits for the answer of the driver */
NTSTATUS DxgkpGetDriverCaps(PDXGKRNL_ADAPTER Queried, PDXGK_DRIVERCAPS Caps)
{
    VIDEO_POINTER_CAPABILITIES Other;

    Queries++;
    if (OtherAsks)
    {
        OtherAsks = FALSE;
        HOST_CHECK_MSG(Ask(1, &Other) == STATUS_SUCCESS, "the second display is told that there is no hardware pointer");
        HOST_CHECK_MSG(Other.MaxWidth == 64 && Other.MaxHeight == 48, "the second display is told a pointer of %ux%u",
                       (unsigned)Other.MaxWidth, (unsigned)Other.MaxHeight);
    }
    RtlZeroMemory(Caps, DXGKP_DRIVERCAPS_QUERY_SIZE);
    Caps->PointerCaps.Color = Color;
    Caps->MaxPointerWidth = 64;
    Caps->MaxPointerHeight = 48;
    return CapsStatus;
}

static NTSTATUS APIENTRY SetShape(HANDLE Device, const DXGKARG_SETPOINTERSHAPE *Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY SetPosition(HANDLE Device, const DXGKARG_SETPOINTERPOSITION *Args) { return STATUS_SUCCESS; }

static VOID Start(NTSTATUS Status, ULONG HasColor)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MiniportContext = &Miniport;
    Adapter.VidPnCommitted = TRUE;
    Adapter.NumberOfVideoPresentSources = 2;
    CapsStatus = Status;
    Color = HasColor;
    Queries = 0;
    OtherAsks = FALSE;
}

int main(void)
{
    VIDEO_POINTER_CAPABILITIES Caps;

    Miniport.InitData.s.DxgkDdiSetPointerShape = SetShape;
    Miniport.InitData.s.DxgkDdiSetPointerPosition = SetPosition;

    Start(STATUS_SUCCESS, 1);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Queries == 1);

    Start(STATUS_SUCCESS, 0);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED && Queries == 1);
    HOST_CHECK(Ask(1, &Caps) == STATUS_NOT_SUPPORTED && Queries == 1);

    Start(STATUS_UNSUCCESSFUL, 1);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED);

    Start(STATUS_SUCCESS, 1);
    OtherAsks = TRUE;
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64);
    HOST_CHECK(!OtherAsks && Ask(1, &Caps) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
