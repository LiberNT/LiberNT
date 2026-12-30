/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor never draws into the buffer the display reads, and each buffer it presents is complete
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d11_4.h>
#undef __null
extern "C" {
#include "base/system/dwm/gpucomp.h"
}
#include "base/system/dwm/gpud3d.cpp"
typedef struct _IRP *PIRP;
typedef struct _KDPC *PRKDPC;
typedef struct _KTIMER *PKTIMER;
#include <hostrt.h>

extern "C" BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

extern "C" BOOL WINAPI OffsetRect(LPRECT Rect, int X, int Y)
{
    return SetRect(Rect, Rect->left + X, Rect->top + Y, Rect->right + X, Rect->bottom + Y);
}

extern "C" BOOL WINAPI IntersectRect(LPRECT Rect, const RECT *First, const RECT *Second)
{
    SetRect(Rect, max(First->left, Second->left), max(First->top, Second->top), min(First->right, Second->right),
            min(First->bottom, Second->bottom));
    if (Rect->left < Rect->right && Rect->top < Rect->bottom)
        return TRUE;
    SetRect(Rect, 0, 0, 0, 0);
    return FALSE;
}

/* A tile stands for one 64-pixel block of the output. */
enum { Tile = 64, Columns = 6, Rows = 4, MethodCount = 160, MaxBuffers = 16 };
typedef ULONG PICTURE[Rows][Columns];

struct FakeTexture { void **Methods; PICTURE Tiles; };
static void *TextureMethods[MethodCount], *ContextMethods[MethodCount], *DeviceMethods[MethodCount];
static void *AdapterMethods[MethodCount], *FactoryMethods[MethodCount], *ChainMethods[MethodCount];
static struct { void **Methods; } TheContext = {ContextMethods}, TheDevice = {DeviceMethods}, TheAdapter = {AdapterMethods},
                                  TheFactory = {FactoryMethods}, TheChain = {ChainMethods};
static FakeTexture Canvas = {TextureMethods}, BackBuffer = {TextureMethods};
static PICTURE Buffers[MaxBuffers];
static UINT BufferCount, Drawn;
static ULONG DrawnWhileShown, Incomplete;

/* The display shows Shown; at most DWM_OUTPUT_LATENCY presented buffers wait behind it. */
static UINT Shown, Queued[MaxBuffers], QueuedCount;

template<class Method> static void SetMethod(void **Methods, Method Slot, void *Function)
{
    size_t Offset;

    memcpy(&Offset, &Slot, sizeof(Offset));
    /* The C++ ABI marks a virtual method in this word, except on ARM, which marks it in the next one */
#if defined(__aarch64__)
    Offset /= sizeof(void *);
#else
    Offset = (Offset - 1) / sizeof(void *);
#endif
    HOST_CHECK(Offset < MethodCount);
    Methods[Offset] = Function;
}

static HRESULT Nothing(void) { return S_OK; }

static HRESULT AdapterParent(void *, REFIID, void **Object)
{
    *Object = &TheFactory;
    return S_OK;
}

static HRESULT CreateFakeChain(void *, IUnknown *, HWND, const DXGI_SWAP_CHAIN_DESC1 *Desc, const void *, IDXGIOutput *, void **Chain)
{
    BufferCount = Desc->BufferCount;
    *Chain = &TheChain;
    return S_OK;
}

static void CopyRegion(void *, FakeTexture *Target, UINT, UINT X, UINT Y, UINT, FakeTexture *Source, UINT, const D3D11_BOX *Box)
{
    HOST_CHECK(Target == &BackBuffer && Source == &Canvas);
    HOST_CHECK(Box->left % Tile == 0 && Box->top % Tile == 0 && Box->right % Tile == 0 && Box->bottom % Tile == 0);
    if (Drawn == Shown)
        ++DrawnWhileShown;
    for (UINT Index = 0; Index < QueuedCount; ++Index)
        HOST_CHECK_MSG(Drawn != Queued[Index], "buffer %u is drawn while it waits for the display", Drawn);
    for (UINT Row = Box->top / Tile; Row < Box->bottom / Tile; ++Row)
        for (UINT Column = Box->left / Tile; Column < Box->right / Tile; ++Column)
            Buffers[Drawn][Y / Tile + Row - Box->top / Tile][X / Tile + Column - Box->left / Tile] = Canvas.Tiles[Row][Column];
}

/* The display takes a buffer as late as it may: only when the queue has no room for the next one. */
static void Present(void)
{
    if (memcmp(Buffers[Drawn], Canvas.Tiles, sizeof(PICTURE)) != 0)
        ++Incomplete;
    if (QueuedCount == DWM_OUTPUT_LATENCY)
    {
        Shown = Queued[0];
        memmove(Queued, Queued + 1, --QueuedCount * sizeof(Queued[0]));
    }
    Queued[QueuedCount++] = Drawn;
    Drawn = (Drawn + 1) % BufferCount;
}

static void Repaint(ULONG Value, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Rect = {Left * Tile + 3, Top * Tile + 3, Right * Tile - 3, Bottom * Tile - 3};

    DwmRepairAdd(&State.Repair, Rect);
    for (LONG Row = Top; Row < Bottom; ++Row)
        for (LONG Column = Left; Column < Right; ++Column)
            Canvas.Tiles[Row][Column] = Value;
}

static void Frame(void)
{
    CopyOutput(State.BackBuffer, State.OutputRect, State.PresentedBuffers);
    Present();
    DwmOutputPresented(&State.History, &State.Repair);
    State.PresentedBuffers = DwmOutputCount(State.PresentedBuffers);
    State.Repair.Count = 0;
}

int main(void)
{
    IDXGISwapChain1 *Chain = NULL;

    for (UINT Index = 0; Index < MethodCount; ++Index)
        TextureMethods[Index] = ContextMethods[Index] = DeviceMethods[Index] = AdapterMethods[Index] = FactoryMethods[Index] =
            ChainMethods[Index] = (void *)Nothing;
    SetMethod(AdapterMethods, &IDXGIAdapter1::GetParent, (void *)AdapterParent);
    SetMethod(FactoryMethods, &IDXGIFactory2::CreateSwapChainForHwnd, (void *)CreateFakeChain);
    SetMethod(ContextMethods, &ID3D11DeviceContext::CopySubresourceRegion, (void *)CopyRegion);

    HOST_CHECK(CreateOutputSwapChain((IDXGIAdapter1 *)&TheAdapter, (ID3D11Device *)&TheDevice, NULL, Columns * Tile, Rows * Tile, &Chain));
    HOST_CHECK(Chain == (IDXGISwapChain1 *)&TheChain && BufferCount >= 2 && BufferCount <= MaxBuffers);
    HOST_CHECK_MSG(BufferCount == DWM_OUTPUT_BUFFERS, "%u buffers", BufferCount);
    State.Context = (decltype(State.Context))&TheContext;
    State.Canvas.Resource = (ID3D11Texture2D *)&Canvas;
    State.BackBuffer = (ID3D11Texture2D *)&BackBuffer;
    SetRect(&State.OutputRect, 0, 0, Columns * Tile, Rows * Tile);
    Shown = MaxBuffers;

    Repaint(1, 0, 0, Columns, Rows);
    Frame();
    for (ULONG Value = 2; Value < 60; ++Value)
    {
        LONG Column = Value * 5 % Columns, Row = Value * 3 % Rows;

        if (Value % 7 != 0)
            Repaint(Value, Column, Row, Column + 1, Row + 1);
        if (Value % 3 == 0)
            Repaint(Value + 100, 0, Rows - 1, 2, Rows);
        Frame();
    }
    HOST_CHECK_MSG(DrawnWhileShown == 0, "%lu copies into the buffer on the display", (unsigned long)DrawnWhileShown);
    HOST_CHECK_MSG(Incomplete == 0, "%lu presented buffers lack a repair", (unsigned long)Incomplete);
    return HOST_CHECK_DONE();
}
