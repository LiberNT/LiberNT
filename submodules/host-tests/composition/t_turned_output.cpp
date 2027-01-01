/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rotated monitor shows its part of the desktop turned, and every change of it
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

extern "C" BOOL WINAPI InflateRect(LPRECT Rect, int X, int Y)
{
    return SetRect(Rect, Rect->left - X, Rect->top - Y, Rect->right + X, Rect->bottom + Y);
}

enum { Long = 200, Short = 130, CanvasWidth = 2 * Long, CanvasHeight = Long, MethodCount = 160, Untouched = 0xCCCCCCCC };

/* One object stands for a texture, its view and its target */
struct FakeTexture
{
    void **Methods;
    LONG Width, Height;
    ULONG Pixels[CanvasWidth * CanvasHeight];
};

struct FakeOutput
{
    void **Chain;
    FakeTexture Buffers[DWM_OUTPUT_BUFFERS], Part, Shown, Staging;
    ULONG Drawn, Turn;
    RECT Rect;
    ULONG Screen[Long * Long];
};

static void *TextureMethods[MethodCount], *ContextMethods[MethodCount], *DeviceMethods[MethodCount], *ChainMethods[MethodCount];
static struct { void **Methods; } TheContext = {ContextMethods}, TheDevice = {DeviceMethods}, TheConstants = {TextureMethods};
static FakeTexture TheCanvas, *Target, *Source;
static FakeOutput Output[2];
static DwmGpuConstants Drawn;
static RECT Scissor;
static ConstantBuffer Upload;

template<class Method> static void SetMethod(void **Methods, Method Slot, void *Function)
{
    size_t Offset;

    memcpy(&Offset, &Slot, sizeof(Offset));
    Offset = (Offset - 1) / sizeof(void *);
    HOST_CHECK(Offset < MethodCount);
    Methods[Offset] = Function;
}

static ULONG MoveQueries;

static HRESULT QueryChain(void *, REFIID Id, void **Object)
{
    if (IsEqualIID(Id, IID_IDwmMoveSwapChain))
        ++MoveQueries;
    *Object = NULL;
    return E_NOINTERFACE;
}

static HRESULT Nothing(void) { return S_OK; }

static HRESULT QueryDone(void *, void *, BOOL *Complete, UINT, UINT)
{
    *Complete = TRUE;
    return S_OK;
}

/* The buffer drawn into stands behind the first one, as in a flip chain */
static FakeTexture *Real(void *Object)
{
    for (FakeOutput &To : Output)
        if (Object == &To.Buffers[0])
            return &To.Buffers[To.Drawn];
    return (FakeTexture *)Object;
}

static BOOL Inside(const FakeTexture *Image, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Left >= 0 && Top >= 0 && Left < Right && Top < Bottom && Right <= Image->Width && Bottom <= Image->Height;
}

static void CopyRegion(void *, void *To, UINT, UINT X, UINT Y, UINT, void *From, UINT, const D3D11_BOX *Box)
{
    FakeTexture *Into = Real(To), *Out = Real(From);
    const LONG Width = Box->right - Box->left, Height = Box->bottom - Box->top;
    const BOOL Fits = Inside(Into, X, Y, X + Width, Y + Height) && Inside(Out, Box->left, Box->top, Box->right, Box->bottom);

    HOST_CHECK(Fits);
    for (LONG Row = 0; Fits && Row < Height; ++Row)
        memcpy(&Into->Pixels[(Y + Row) * Into->Width + X], &Out->Pixels[(Box->top + Row) * Out->Width + Box->left], Width * sizeof(ULONG));
}

static void Update(void *, void *To, UINT, const D3D11_BOX *Box, const void *Data, UINT Pitch, UINT)
{
    if (To == &TheConstants)
    {
        Drawn = *(const DwmGpuConstants *)Data;
        return;
    }
    FakeTexture *Into = Real(To);
    const BOOL Fits = Inside(Into, Box->left, Box->top, Box->right, Box->bottom);

    HOST_CHECK(Fits);
    for (UINT Row = Box->top; Fits && Row < Box->bottom; ++Row)
        memcpy(&Into->Pixels[Row * Into->Width + Box->left], (const BYTE *)Data + (Row - Box->top) * (SIZE_T)Pitch,
               (Box->right - Box->left) * sizeof(ULONG));
}

static HRESULT Map(void *, void *Image, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE *Mapped)
{
    Mapped->pData = ((FakeTexture *)Image)->Pixels;
    Mapped->RowPitch = ((FakeTexture *)Image)->Width * sizeof(ULONG);
    return S_OK;
}

static void SetTarget(void *, UINT, void *const *Views, void *) { Target = Views ? (FakeTexture *)Views[0] : NULL; }
static void SetScissor(void *, UINT, const RECT *Rects) { Scissor = Rects[0]; }

static void SetSource(void *, UINT, UINT, void *const *Views)
{
    if (Views && Views[0])
        Source = (FakeTexture *)Views[0];
}

/* BlurCopyPS on the quad, one texel for each pixel */
static void DrawQuad(void *, UINT, UINT)
{
    const float *Quad = Drawn.Rectangle;
    const BOOL Fits = Target && Source && Target->Methods && Inside(Target, Scissor.left, Scissor.top, Scissor.right, Scissor.bottom);

    HOST_CHECK(Fits);
    if (!Fits)
        return;
    HOST_CHECK(Drawn.TargetSize[0] == Target->Width && Drawn.TargetSize[1] == Target->Height);
    for (LONG y = Scissor.top; y < Scissor.bottom; ++y)
    {
        for (LONG x = Scissor.left; x < Scissor.right; ++x)
        {
            const float u = (x + 0.5f - Quad[0]) / (Quad[2] - Quad[0]), v = (y + 0.5f - Quad[1]) / (Quad[3] - Quad[1]);
            const float Turned[4][2] = {{u, v}, {1 - v, u}, {1 - u, 1 - v}, {v, 1 - u}};
            const float *At = Turned[(int)Drawn.Presentation[0]];
            const LONG Column = (LONG)(min(At[0] * Drawn.SampleExtent[0], Drawn.SampleExtent[2]) * Source->Width);
            const LONG Row = (LONG)(min(At[1] * Drawn.SampleExtent[1], Drawn.SampleExtent[3]) * Source->Height);

            Target->Pixels[y * Target->Width + x] = Source->Pixels[Row * Source->Width + Column];
        }
    }
}

/* The monitor takes over only what the present names as changed */
static HRESULT Present(void *Chain, UINT, UINT, const DXGI_PRESENT_PARAMETERS *Parameters)
{
    FakeOutput *To = Chain == &Output[0].Chain ? &Output[0] : &Output[1];
    const FakeTexture *Buffer = &To->Buffers[To->Drawn];
    const RECT Whole = {0, 0, Buffer->Width, Buffer->Height};
    const UINT Count = Parameters->DirtyRectsCount ? Parameters->DirtyRectsCount : 1;

    for (UINT Index = 0; Index < Count; ++Index)
    {
        const RECT &Rect = Parameters->DirtyRectsCount ? Parameters->pDirtyRects[Index] : Whole;

        HOST_CHECK(Inside(Buffer, Rect.left, Rect.top, Rect.right, Rect.bottom));
        for (LONG y = max(Rect.top, 0); y < min(Rect.bottom, Buffer->Height); ++y)
            for (LONG x = max(Rect.left, 0); x < min(Rect.right, Buffer->Width); ++x)
                To->Screen[y * Buffer->Width + x] = Buffer->Pixels[y * Buffer->Width + x];
    }
    To->Drawn = (To->Drawn + 1) % DWM_OUTPUT_BUFFERS;
    return S_OK;
}

static void Size(FakeTexture &Image, LONG Width, LONG Height)
{
    Image.Methods = TextureMethods;
    Image.Width = Width;
    Image.Height = Height;
    memset(Image.Pixels, 0xCC, sizeof(Image.Pixels));
}

static void Wrap(Texture &Image, FakeTexture &Fake)
{
    Image.Resource = (ID3D11Texture2D *)&Fake;
    Image.View = (ID3D11ShaderResourceView *)&Fake;
    Image.Target = (ID3D11RenderTargetView *)&Fake;
    Image.Width = Fake.Width;
    Image.Height = Fake.Height;
}

/* Where a monitor that stands turned needs a point of its desktop in the picture it scans out */
static ULONG Shown(const FakeOutput &From, LONG x, LONG y)
{
    const LONG Width = From.Rect.right - From.Rect.left, Height = From.Rect.bottom - From.Rect.top;

    switch (From.Turn)
    {
        case 1: return From.Screen[(Width - 1 - x) * Height + y];
        case 2: return From.Screen[(Height - 1 - y) * Width + Width - 1 - x];
        case 3: return From.Screen[x * Height + Height - 1 - y];
        default: return From.Screen[y * Width + x];
    }
}

static void Change(ULONG Value, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Rect = {Left, Top, Right, Bottom};

    DwmRepairAdd(&State.Repair, Rect);
    for (LONG y = Top; y < Bottom; ++y)
        for (LONG x = Left; x < Right; ++x)
            TheCanvas.Pixels[y * CanvasWidth + x] = Value << 20 | y << 10 | x;
}

static void Frame(void)
{
    ULONG Wrong[2] = {};

    HOST_CHECK(DwmD3dEnd() == DWM_GPU_COMPLETE);
    State.Repair.Count = 0;
    for (ULONG Index = 0; Index < 2; ++Index)
    {
        const RECT &Rect = Output[Index].Rect;

        for (LONG y = Rect.top; y < Rect.bottom; ++y)
            for (LONG x = Rect.left; x < Rect.right; ++x)
                Wrong[Index] += Shown(Output[Index], x - Rect.left, y - Rect.top) != TheCanvas.Pixels[y * CanvasWidth + x];
        HOST_CHECK_MSG(Wrong[Index] == 0, "monitors turned to %u and %u: %u wrong pixels on monitor %u", Output[0].Turn, Output[1].Turn,
                       Wrong[Index], Index);
    }
}

static void Start(ULONG Main, ULONG Further, BOOL Foreign)
{
    const ULONG Turns[2] = {Main, Further};

    memset((void *)&State, 0, sizeof(State));
    memset(State.Drawn, 1, sizeof(State.Drawn));
    Size(TheCanvas, CanvasWidth, CanvasHeight);
    Wrap(State.Canvas, TheCanvas);
    for (ULONG Index = 0; Index < 2; ++Index)
    {
        FakeOutput &To = Output[Index];
        const LONG Width = Turns[Index] % 2 ? Short : Long, Height = Turns[Index] % 2 ? Long : Short;

        To.Chain = ChainMethods;
        To.Turn = Turns[Index];
        To.Drawn = 0;
        SetRect(&To.Rect, Index ? Output[0].Rect.right : 0, 0, (Index ? Output[0].Rect.right : 0) + Width, Height);
        for (FakeTexture &Buffer : To.Buffers)
            Size(Buffer, Long, Short);
        Size(To.Part, Width, Height);
        Size(To.Shown, Long, Short);
        Size(To.Staging, Long, Short);
        memset(To.Screen, 0xCC, sizeof(To.Screen));
    }
    Upload.Resource = (ID3D11Buffer *)&TheConstants;
    Upload.Next = &Upload;
    State.NextConstants = &Upload;
    State.Active = TRUE;
    State.Width = CanvasWidth;
    State.Height = CanvasHeight;
    State.Device = (decltype(State.Device))&TheDevice;
    State.Context = (decltype(State.Context))&TheContext;
    State.BackBuffer = (ID3D11Texture2D *)&Output[0].Buffers[0];
    State.SwapChain = (decltype(State.SwapChain))&Output[0].Chain;
    State.OutputRect = Output[0].Rect;
    State.OutputTurn = Main;
    Wrap(State.OutputPart, Output[0].Part);
    Wrap(State.OutputTurned, Output[0].Shown);
    State.ExtraCount = 1;
    ExtraOutput &Extra = State.Extras[0];
    Extra.BackBuffer = (ID3D11Texture2D *)&Output[1].Buffers[0];
    Extra.SwapChain = (IDXGISwapChain1 *)&Output[1].Chain;
    Extra.Width = Long;
    Extra.Height = Short;
    Extra.Rect = Output[1].Rect;
    Extra.Turn = Further;
    Extra.Picture = {0, 0, Long, Short};
    Wrap(Extra.Part, Output[1].Part);
    Wrap(Extra.Scaled, Output[1].Shown);
    if (Foreign)
    {
        State.ScanoutDevice = Extra.Device = (decltype(Extra.Device))&TheDevice;
        State.ScanoutContext = Extra.Context = (decltype(Extra.Context))&TheContext;
        State.ScanoutStaging = (ID3D11Texture2D *)&Output[0].Staging;
        Extra.Staging = (ID3D11Texture2D *)&Output[1].Staging;
    }
}

int main(void)
{
    for (UINT Index = 0; Index < MethodCount; ++Index)
        TextureMethods[Index] = ContextMethods[Index] = DeviceMethods[Index] = ChainMethods[Index] = (void *)Nothing;
    SetMethod(ContextMethods, &ID3D11DeviceContext::CopySubresourceRegion, (void *)CopyRegion);
    SetMethod(ContextMethods, &ID3D11DeviceContext::UpdateSubresource, (void *)Update);
    SetMethod(ContextMethods, &ID3D11DeviceContext::GetData, (void *)QueryDone);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Map, (void *)Map);
    SetMethod(ContextMethods, &ID3D11DeviceContext::OMSetRenderTargets, (void *)SetTarget);
    SetMethod(ContextMethods, &ID3D11DeviceContext::PSSetShaderResources, (void *)SetSource);
    SetMethod(ContextMethods, &ID3D11DeviceContext::RSSetScissorRects, (void *)SetScissor);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Draw, (void *)DrawQuad);
    SetMethod(ChainMethods, static_cast<HRESULT (STDMETHODCALLTYPE IUnknown::*)(REFIID, void **)>(&IUnknown::QueryInterface),
              (void *)QueryChain);
    SetMethod(ChainMethods, &IDXGISwapChain1::Present1, (void *)Present);

    for (ULONG Case = 0; Case < 4 * 4 * 2; ++Case)
    {
        ULONG Value = 1;

        Start(Case % 4, Case / 4 % 4, Case >= 16);
        Change(Value++, 0, 0, CanvasWidth, CanvasHeight);
        Frame();
        State.SceneCurrent = TRUE;
        MoveQueries = 0;
        /* The four corners of each monitor, then parts across the seam */
        for (const FakeOutput &On : Output)
        {
            Change(Value++, On.Rect.left, On.Rect.top, On.Rect.left + 1, On.Rect.top + 1);
            Frame();
            Change(Value++, On.Rect.right - 1, On.Rect.top, On.Rect.right, On.Rect.top + 1);
            Frame();
            Change(Value++, On.Rect.left, On.Rect.bottom - 1, On.Rect.left + 1, On.Rect.bottom);
            Frame();
            Change(Value++, On.Rect.right - 1, On.Rect.bottom - 1, On.Rect.right, On.Rect.bottom);
            Frame();
        }
        for (LONG Round = 0; Round < 24; ++Round)
        {
            const LONG Left = Round * 37 % (CanvasWidth - 80), Top = Round * 53 % (CanvasHeight - 40);

            Change(Value++, Left, Top, Left + 3 + Round * 3, Top + 1 + Round);
            if (Round % 3 != 1)
                Frame();
        }
        HOST_CHECK((MoveQueries != 0) == (State.OutputTurn == 0));
    }
    return HOST_CHECK_DONE();
}
