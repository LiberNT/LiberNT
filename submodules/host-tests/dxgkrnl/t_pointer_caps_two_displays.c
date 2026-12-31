/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two displays that ask for the hardware pointer at the same time both get it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#define DxgkpGetDriverCaps DriverCapsOfAdapter
#include "drivers/directx/dxgkrnl/adapter.c"
#undef DxgkpGetDriverCaps
#include <hostrt.h>

LIST_ENTRY DxgkAdapterGlobalListHead;
KSPIN_LOCK DxgkAdapterGlobalListLock;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static NTSTATUS CapsStatus;
static ULONG Color, Queries, Width, Height;
static BOOLEAN OtherAsks, ChangeInQuery, OtherAsksAfterChange;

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
    Caps->MaxPointerWidth = Width;
    Caps->MaxPointerHeight = Height;
    if (ChangeInQuery)
    {
        DXGKARGCB_NOTIFYCURSORSUPPORTCHANGE Change = { &Adapter, 0 };

        /* The answer above is from before the change */
        ChangeInQuery = FALSE;
        Width = 128;
        Height = 96;
        HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
        if (OtherAsksAfterChange)
            HOST_CHECK(Ask(1, &Other) == STATUS_SUCCESS && Other.MaxWidth == 128 && Other.MaxHeight == 96);
    }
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
    Width = 64;
    Height = 48;
    OtherAsks = FALSE;
}

/* The driver says that its pointer has changed: the next question asks it again, the one after that does not */
static VOID TestSupportChange(VOID)
{
    DXGKARGCB_NOTIFYCURSORSUPPORTCHANGE Change = { &Adapter, 0 };
    VIDEO_POINTER_CAPABILITIES Caps;

    Start(STATUS_SUCCESS, 1);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);

    Width = 128;
    Height = 96;
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);
    Change.VidPnSourceId = 2;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Queries == 1);

    Change.VidPnSourceId = 0;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Queries == 2);
    HOST_CHECK_MSG(Caps.MaxWidth == 128 && Caps.MaxHeight == 96, "the pointer is still %ux%u", (unsigned)Caps.MaxWidth, (unsigned)Caps.MaxHeight);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 128 && Caps.MaxHeight == 96 && Queries == 2);

    Color = 0;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED && Ask(1, &Caps) == STATUS_NOT_SUPPORTED && Queries == 3);
}

/* The pointer changes while the driver answers: that answer is not the last one, also when another display has the new one already */
static VOID TestChangeInQuery(BOOLEAN Other)
{
    VIDEO_POINTER_CAPABILITIES Caps;
    ULONG Asked;

    Start(STATUS_SUCCESS, 1);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    ChangeInQuery = TRUE;
    OtherAsksAfterChange = Other;
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && !ChangeInQuery);

    Asked = Queries;
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Caps.MaxWidth == 128 && Caps.MaxHeight == 96, "other display %u: the pointer stays %ux%u", Other,
                   (unsigned)Caps.MaxWidth, (unsigned)Caps.MaxHeight);
    HOST_CHECK(Queries == Asked + 1);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 128 && Caps.MaxHeight == 96 && Queries == Asked + 1);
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
    TestSupportChange();
    TestChangeInQuery(FALSE);
    TestChangeInQuery(TRUE);
    return HOST_CHECK_DONE();
}
