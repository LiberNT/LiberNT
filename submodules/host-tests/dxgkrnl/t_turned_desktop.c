/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop GDI draws reaches the scanout of a rotated display turned
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

#define SCANOUT_WIDTH 7
#define SCANOUT_HEIGHT 4
#define UNTOUCHED 0xCCCCCCCC

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static ULONG Turn, Presents, Released;
static ULONG64 Generation;
static ULONG Desktop[SCANOUT_WIDTH * SCANOUT_HEIGHT + 64];
static ULONG Screen[SCANOUT_HEIGHT][SCANOUT_WIDTH];
static ULONG DesktopPitch;

ULONG64
DxgkVidPnGetCompositorGeneration(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source)
{
    return Generation;
}

NTSTATUS
DxgkpAcquireSharedSurfaceSnapshot(PDXGKRNL_ADAPTER a, PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    Snapshot->Adapter = a;
    Snapshot->VidPnCommitted = TRUE;
    Snapshot->CommittedWidth = SCANOUT_WIDTH;
    Snapshot->CommittedHeight = SCANOUT_HEIGHT;
    Snapshot->Orientation = Turn;
    Snapshot->DesktopSize.cx = Turn % 2 ? SCANOUT_HEIGHT : SCANOUT_WIDTH;
    Snapshot->DesktopSize.cy = Turn % 2 ? SCANOUT_WIDTH : SCANOUT_HEIGHT;
    Snapshot->ShadowFb = Desktop;
    Snapshot->ShadowFbPitch = DesktopPitch;
    Snapshot->ShadowFbSize = DesktopPitch * Snapshot->DesktopSize.cy;
    return STATUS_SUCCESS;
}

VOID
DxgkpReleaseSharedSurfaceSnapshot(PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    Released++;
}

BOOLEAN
DxgkpBootLogHoldsDisplay(VOID)
{
    return FALSE;
}

LONG
DxgkPresentGetSourceEpoch(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source)
{
    return 0;
}

VOID
DxgkPresentAccountFrame(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, LONG Epoch)
{
    HOST_CHECK(Source == 0 && Epoch == 0);
}

BOOLEAN
DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a)
{
    return TRUE;
}

VOID
DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER a)
{
}

/* A driver that copies, and never turns unless the flag asks for it */
static NTSTATUS APIENTRY
DriverPresent(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_PRESENT_DISPLAYONLY Args)
{
    ULONG i;
    LONG x, y;

    Presents++;
    HOST_CHECK(Args->Flags.Value == 0);
    HOST_CHECK(Args->BytesPerPixel == 4);
    HOST_CHECK(Args->Pitch >= SCANOUT_WIDTH * 4);
    for (i = 0; i < Args->NumDirtyRects; i++)
    {
        const RECT *Rect = &Args->pDirtyRect[i];

        HOST_CHECK_MSG(Rect->left >= 0 && Rect->top >= 0 && Rect->right <= SCANOUT_WIDTH && Rect->bottom <= SCANOUT_HEIGHT,
                       "turn %u: rectangle (%d,%d)-(%d,%d) leaves the screen", Turn, Rect->left, Rect->top, Rect->right, Rect->bottom);
        for (y = max(Rect->top, 0); y < min(Rect->bottom, SCANOUT_HEIGHT); y++)
            for (x = max(Rect->left, 0); x < min(Rect->right, SCANOUT_WIDTH); x++)
                Screen[y][x] = *(const ULONG *)((const UCHAR *)Args->pSource + y * Args->Pitch + x * 4);
    }
    return STATUS_SUCCESS;
}

/* The place on the screen of a desktop point, as the turned monitor shows it upright */
static ULONG *
Place(LONG x, LONG y)
{
    switch (Turn)
    {
        case 1: return &Screen[SCANOUT_HEIGHT - 1 - x][y];
        case 2: return &Screen[SCANOUT_HEIGHT - 1 - y][SCANOUT_WIDTH - 1 - x];
        case 3: return &Screen[x][SCANOUT_WIDTH - 1 - y];
        default: return &Screen[y][x];
    }
}

static VOID
Show(const RECTL *Rects, ULONG Count, const DWM_MOVE_RECT *Moves, ULONG MoveCount, const RECTL *Shown)
{
    const LONG Width = Turn % 2 ? SCANOUT_HEIGHT : SCANOUT_WIDTH, Height = Turn % 2 ? SCANOUT_WIDTH : SCANOUT_HEIGHT;
    ULONG Before = Presents;
    NTSTATUS Status;
    LONG x, y;

    DesktopPitch = (Width + 2) * 4;
    memset(Desktop, 0xEE, sizeof(Desktop));
    memset(Screen, 0xCC, sizeof(Screen));
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
            Desktop[y * (Width + 2) + x] = 0xFF000000 | y << 8 | x;
    Status = DxgkpPresentSourceRects(&Adapter, 0, NULL, 0, 0, Rects, Count, Moves, MoveCount, 0, "test");
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Presents == Before + 1, "turn %u: 0x%08X, %u presents", Turn, Status, Presents - Before);
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            const ULONG Expected = x >= Shown->left && x < Shown->right && y >= Shown->top && y < Shown->bottom ?
                                   0xFF000000 | y << 8 | x : UNTOUCHED;

            HOST_CHECK_MSG(*Place(x, y) == Expected, "turn %u: the desktop point %d,%d shows 0x%08X, expected 0x%08X", Turn, x, y,
                           *Place(x, y), Expected);
        }
    }
    HOST_CHECK(Released == Presents);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "turn %u: %u allocations, %u frees", Turn, HostPoolAllocations, HostPoolFrees);
}

/* The compositor has turned its frame itself */
static VOID
ShowComposed(VOID)
{
    ULONG Frame[SCANOUT_HEIGHT][SCANOUT_WIDTH], i;

    for (i = 0; i < SCANOUT_WIDTH * SCANOUT_HEIGHT; i++)
        Frame[0][i] = i;
    memset(Screen, 0xCC, sizeof(Screen));
    Generation = 5;
    HOST_CHECK(DxgkDisplayPresentCrossAdapter(&Adapter, 0, Frame, sizeof(Frame[0]), sizeof(Frame), NULL, 0, NULL, 0, 5) == STATUS_SUCCESS);
    HOST_CHECK_MSG(memcmp(Frame, Screen, sizeof(Frame)) == 0, "turn %u: the frame of the compositor is turned again", Turn);
    Generation = 0;
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

static ULONG PointerCalls;
static BOOLEAN PointerShown;

BOOLEAN
DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a)
{
    return TRUE;
}

VOID
DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a)
{
}

ULONG
DxgkVidPnGetSourceOrientation(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source)
{
    return Turn;
}

static NTSTATUS APIENTRY
DriverPointer(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETPOINTERPOSITION Args)
{
    PointerCalls++;
    PointerShown = Args->Flags.Visible;
    return STATUS_SUCCESS;
}

static NTSTATUS
Pointer(ULONG Code, PVOID Buffer, ULONG Length)
{
    ULONG_PTR Returned;

    return DxgkpPointerControl(&Adapter, 0, Code, Buffer, Length, Length, &Returned);
}

/* The pointer of the graphics card is hidden when the desktop turns, and serves again when it turns back */
static VOID
TestPointer(VOID)
{
    VIDEO_POINTER_CAPABILITIES Caps;
    VIDEO_POINTER_ATTRIBUTES Shape = { 0 };
    ULONG Code;

    Adapter.PointerCapsQueried = Adapter.PointerCaps.Supported = TRUE;
    Adapter.PointerCaps.MaxWidth = Adapter.PointerCaps.MaxHeight = 64;
    Miniport.InitData.dod.DxgkDdiSetPointerPosition = DriverPointer;
    for (Turn = 0; Turn < 4; Turn++)
    {
        HOST_CHECK_MSG(Pointer(IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES, &Caps, sizeof(Caps)) == STATUS_SUCCESS,
                       "turn %u: the next mode gets no hardware pointer", Turn);
        if (Turn == 0)
            continue;
        for (Code = 0; Code < 3; Code++)
        {
            Adapter.Pointers[0].ShapeValid = Adapter.Pointers[0].Visible = PointerShown = TRUE;
            PointerCalls = 0;
            if (Code == 0)
                HOST_CHECK(Pointer(IOCTL_VIDEO_SET_POINTER_ATTR, &Shape, sizeof(Shape)) == STATUS_NOT_SUPPORTED);
            else
                HOST_CHECK(Pointer(Code == 1 ? IOCTL_VIDEO_ENABLE_POINTER : IOCTL_VIDEO_DISABLE_POINTER, NULL, 0) == STATUS_SUCCESS);
            HOST_CHECK_MSG(PointerCalls == 1 && !PointerShown && !Adapter.Pointers[0].Visible,
                           "turn %u, request %u: the pointer of the graphics card stays, %u calls", Turn, Code, PointerCalls);
        }
    }
    Turn = 0;
    Adapter.Pointers[0].ShapeValid = TRUE;
    HOST_CHECK(Pointer(IOCTL_VIDEO_ENABLE_POINTER, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK(PointerShown);
}

int
main(void)
{
    Adapter.MiniportContext = &Miniport;
    Adapter.VidPnCommitted = TRUE;
    Miniport.IsDisplayOnlyDriver = Miniport.UseDodLayout = TRUE;
    Miniport.InitDataSize = sizeof(KMDDOD_INITIALIZATION_DATA);
    Miniport.InitData.dod.DxgkDdiPresentDisplayOnly = DriverPresent;

    for (Turn = 0; Turn < 4; Turn++)
    {
        const LONG Width = Turn % 2 ? SCANOUT_HEIGHT : SCANOUT_WIDTH, Height = Turn % 2 ? SCANOUT_WIDTH : SCANOUT_HEIGHT;
        const RECTL All = { 0, 0, Width, Height }, Part = { 1, 0, 3, 2 }, Beyond = { Width - 1, Height - 2, Width + 5, Height + 5 };
        const RECTL Clipped = { Width - 1, Height - 2, Width, Height };
        const DWM_MOVE_RECT Move = { { 0, 0 }, { 1, 1, 2, 2 } };

        Show(NULL, 0, NULL, 0, &All);
        Show(&All, 1, NULL, 0, &All);
        Show(&Part, 1, NULL, 0, &Part);
        Show(&Beyond, 1, NULL, 0, &Clipped);
        if (Turn != 0)
            Show(&Part, 1, &Move, 1, &All);
        ShowComposed();
    }
    TestPointer();
    return HOST_CHECK_DONE();
}
