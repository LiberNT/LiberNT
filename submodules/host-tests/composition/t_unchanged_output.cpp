/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A further monitor gets a frame only when its part of the desktop changed, and that frame is complete
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
#include <hostcheck.h>

extern "C" BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

extern "C" BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
extern "C" BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->left >= Rect->right || Rect->top >= Rect->bottom; }
extern "C" BOOL WINAPI EqualRect(const RECT *First, const RECT *Second) { return !memcmp(First, Second, sizeof(*First)); }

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

extern "C" DPT_BANK g_DwmPresentTrace;
DPT_BANK g_DwmPresentTrace = {};

extern "C" void DwmPresentTraceGpuWait(DPT_SCOPE, DWM_GPU_WAIT_TIMING *, BOOL)
{
}

extern "C" DWORD WINAPI GetTickCount(void) { return 0; }

extern "C" BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Value)
{
    Value->QuadPart = 0;
    return TRUE;
}

extern "C" BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Value)
{
    Value->QuadPart = 1;
    return TRUE;
}

/* A tile stands for one 64-pixel block. Both monitors are Columns wide and lie side by side on the canvas. */
enum { Tile = 64, Columns = 4, Rows = 3, Outputs = 2, MethodCount = 160 };

static void *TextureMethods[MethodCount], *ContextMethods[MethodCount], *DeviceMethods[MethodCount], *ChainMethods[MethodCount];
static struct { void **Methods; } TheContext = {ContextMethods}, TheDevice = {DeviceMethods}, TheCanvas = {TextureMethods};
static ULONG Canvas[Rows][Outputs * Columns];
struct FakeOutput
{
    void **Texture, **Chain;
    ULONG Buffers[DWM_OUTPUT_BUFFERS][Rows][Columns];
    ULONG Drawn, Presents, Incomplete;
    HRESULT Status;
};
static FakeOutput Output[Outputs];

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

static HRESULT QueryDone(void *, void *, BOOL *Complete, UINT, UINT)
{
    *Complete = TRUE;
    return S_OK;
}

static void CopyRegion(void *, void *Target, UINT, UINT X, UINT Y, UINT, void *Source, UINT, const D3D11_BOX *Box)
{
    FakeOutput *To = Target == &Output[0].Texture ? &Output[0] : &Output[1];

    HOST_CHECK(Target == &To->Texture && Source == &TheCanvas);
    for (UINT Row = Box->top / Tile; Row < Box->bottom / Tile; ++Row)
        for (UINT Column = Box->left / Tile; Column < Box->right / Tile; ++Column)
            To->Buffers[To->Drawn][Y / Tile + Row - Box->top / Tile][X / Tile + Column - Box->left / Tile] = Canvas[Row][Column];
}

static HRESULT Present(void *Chain, UINT, UINT, const DXGI_PRESENT_PARAMETERS *)
{
    ULONG Index = Chain == &Output[0].Chain ? 0 : 1;
    FakeOutput *To = &Output[Index];

    HOST_CHECK(Chain == &To->Chain);
    ++To->Presents;
    for (ULONG Row = 0; Row < Rows; ++Row)
        To->Incomplete += memcmp(To->Buffers[To->Drawn][Row], &Canvas[Row][Index * Columns], sizeof(To->Buffers[0][Row])) != 0;
    if (To->Status == S_OK)
        To->Drawn = (To->Drawn + 1) % DWM_OUTPUT_BUFFERS;
    return To->Status;
}

static void Change(ULONG Value, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Rect = {Left * Tile, Top * Tile, Right * Tile, Bottom * Tile};

    DwmRepairAdd(&State.Repair, Rect);
    for (LONG Row = Top; Row < Bottom; ++Row)
        for (LONG Column = Left; Column < Right; ++Column)
            Canvas[Row][Column] = Value;
}

static ULONG Frame(void)
{
    ULONG Before = Output[1].Presents;

    HOST_CHECK(DwmD3dEnd() == DWM_GPU_COMPLETE);
    State.Repair.Count = 0;
    return Output[1].Presents - Before;
}

int main(void)
{
    ULONG Value = 1, Needless = 0, Missing = 0;

    for (UINT Index = 0; Index < MethodCount; ++Index)
        TextureMethods[Index] = ContextMethods[Index] = DeviceMethods[Index] = ChainMethods[Index] = (void *)Nothing;
    SetMethod(ContextMethods, &ID3D11DeviceContext::CopySubresourceRegion, (void *)CopyRegion);
    SetMethod(ContextMethods, &ID3D11DeviceContext::GetData, (void *)QueryDone);
    SetMethod(ChainMethods, &IDXGISwapChain1::Present1, (void *)Present);
    for (ULONG Index = 0; Index < Outputs; ++Index)
    {
        Output[Index].Texture = TextureMethods;
        Output[Index].Chain = ChainMethods;
    }
    State.Active = TRUE;
    State.Device = (decltype(State.Device))&TheDevice;
    State.Context = (decltype(State.Context))&TheContext;
    State.Canvas.Resource = (ID3D11Texture2D *)&TheCanvas;
    State.BackBuffer = (ID3D11Texture2D *)&Output[0].Texture;
    State.SwapChain = (decltype(State.SwapChain))&Output[0].Chain;
    SetRect(&State.OutputRect, 0, 0, Columns * Tile, Rows * Tile);
    State.ExtraCount = 1;
    State.Extras[0].BackBuffer = (ID3D11Texture2D *)&Output[1].Texture;
    State.Extras[0].SwapChain = (IDXGISwapChain1 *)&Output[1].Chain;
    State.Extras[0].Width = Columns * Tile;
    State.Extras[0].Height = Rows * Tile;
    SetRect(&State.Extras[0].Rect, Columns * Tile, 0, 2 * Columns * Tile, Rows * Tile);

    Change(Value++, 0, 0, 2 * Columns, Rows);
    HOST_CHECK(Frame() == 1);

    /* Every gap between two changes of the further monitor, from none to more frames than its chain has buffers. */
    for (ULONG Round = 0; Round < 12 * (DWM_OUTPUT_BUFFERS + 3); ++Round)
    {
        LONG Column = Columns + Round * 5 % Columns, Row = Round * 7 % Rows;

        for (ULONG Gap = Round % (DWM_OUTPUT_BUFFERS + 3); Gap != 0; --Gap)
        {
            Change(Value++, 0, 0, Columns, Rows);
            Needless += Frame();
        }
        Change(Value++, Column, Row, Column + 1, Row + 1);
        Missing += Frame() != 1;
    }
    HOST_CHECK_MSG(Needless == 0, "%lu presents of a monitor on which nothing changed", (unsigned long)Needless);
    HOST_CHECK_MSG(Missing == 0, "%lu changes were not presented once", (unsigned long)Missing);

    /* A refused frame is offered again until the monitor takes it, whatever else changes. */
    Output[1].Status = DXGI_STATUS_OCCLUDED;
    Change(Value++, Columns, 0, Columns + 1, 1);
    HOST_CHECK(Frame() == 1);
    Change(Value++, 0, 0, 1, 1);
    HOST_CHECK(Frame() == 1);
    Output[1].Status = S_OK;
    Change(Value++, 0, 0, 1, 1);
    HOST_CHECK(Frame() == 1);
    Change(Value++, 0, 0, 1, 1);
    HOST_CHECK(Frame() == 0);

    /* A window shown on one monitor without the canvas: only the other one is presented, and the first comes back whole. */
    for (ULONG Shown = 0; Shown < Outputs; ++Shown)
    {
        const ULONG Other = !Shown;
        const LONG Own = Shown * Columns, Beside = Other * Columns;
        RECT Monitor = {Own * Tile, 0, (Own + Columns) * Tile, Rows * Tile};

        for (ULONG Frames = 1; Frames < DWM_OUTPUT_BUFFERS + 3; ++Frames)
        {
            ULONG Before = Output[Shown].Presents, BesideBefore = Output[Other].Presents;

            DwmD3dDirectOutput(&Monitor);
            for (ULONG Index = 0; Index < Frames; ++Index)
            {
                Change(Value++, Beside, 0, Beside + 1, 1);
                Change(Value++, Own + Index % Columns, 1, Own + Index % Columns + 1, 2);
                Frame();
            }
            HOST_CHECK_MSG(Output[Shown].Presents == Before, "%lu presents over the window on monitor %lu",
                           (unsigned long)(Output[Shown].Presents - Before), (unsigned long)Shown);
            HOST_CHECK(Output[Other].Presents == BesideBefore + Frames);
            DwmD3dDirectOutput(NULL);
            for (ULONG Index = 0; Index < DWM_OUTPUT_BUFFERS + 1; ++Index)
            {
                Change(Value++, Own, 0, Own + 1, 1);
                Frame();
                HOST_CHECK(Output[Shown].Presents == Before + Index + 1);
            }
        }
    }

    /* A scene skipped for direct scanout cannot be the source of a desktop move on return. */
    State.SceneCurrent = TRUE;
    State.Scene.Count = 1;
    State.PresentedWindowCount = 1;
    DwmD3dDirectOutput(&State.OutputRect);
    Change(Value++, 0, 0, 1, 1);
    Frame();
    DwmD3dDirectOutput(NULL);
    HOST_CHECK(State.PresentedWindowCount == 0);

    HOST_CHECK_MSG(Output[0].Incomplete == 0, "%lu wrong rows on the first monitor", (unsigned long)Output[0].Incomplete);
    HOST_CHECK_MSG(Output[1].Incomplete == 0, "%lu wrong rows on the further monitor", (unsigned long)Output[1].Incomplete);
    return HOST_CHECK_DONE();
}
