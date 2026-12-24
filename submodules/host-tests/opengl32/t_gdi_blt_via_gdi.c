/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A framed window told to blit through GDI is presented by the ICD without a redirection surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/opengl/opengl32/icdload.c"

#include <stdio.h>

#define WINDOW ((HWND)(ULONG_PTR)0x1234)
#define DC ((HDC)(ULONG_PTR)0x5678)
#define SHARE ((HANDLE)(ULONG_PTR)77)

static HRESULT SurfaceResult;
static struct ICD_Data Icd;
static struct wgl_dc_data DcData;
static ULONG GetCalls, UpdateCalls, PresentCalls, KmtPresentCalls;
static DWORD LastGetFlags, LastUpdateFlags;
static WGL_PRESENTBUFFERS LastPresent;
static D3DKMT_PRESENT LastKmtPresent;
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
HWND WINAPI WindowFromDC(HDC hdc) { return hdc == DC ? WINDOW : NULL; }
BOOL WINAPI GetWindowRect(HWND hWnd, LPRECT Rect) { SetRect(Rect, 100, 100, 420, 340); return TRUE; }
BOOL WINAPI ClientToScreen(HWND hWnd, LPPOINT Point) { Point->x += 108; Point->y += 131; return TRUE; }
BOOL WINAPI GetClientRect(HWND hWnd, LPRECT Rect) { SetRect(Rect, 0, 0, 304, 201); return TRUE; }
BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom) { Rect->left = Left; Rect->top = Top; Rect->right = Right; Rect->bottom = Bottom; return TRUE; }
BOOL WINAPI OffsetRect(LPRECT Rect, int Dx, int Dy) { Rect->left += Dx; Rect->right += Dx; Rect->top += Dy; Rect->bottom += Dy; return TRUE; }
BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->left >= Rect->right || Rect->top >= Rect->bottom; }
BOOL WINAPI IsIconic(HWND hWnd) { return FALSE; }
BOOL WINAPI IsWindowVisible(HWND hWnd) { return TRUE; }
HANDLE WINAPI GetPropW(HWND hWnd, LPCWSTR String) { return NULL; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE InitOnce, PINIT_ONCE_FN InitFn, PVOID Parameter, PVOID *Context) { return TRUE; }
struct wgl_dc_data *IntGetDcData(HDC hdc) { return hdc == DC ? &DcData : NULL; }

static HRESULT WINAPI
GetSurface(HWND Window, LUID Luid, HMONITOR Monitor, DWORD Flags, UINT *Format, HANDLE *Surface, ULONGLONG *UpdateId)
{
    ++GetCalls;
    LastGetFlags = Flags;
    *Format = 0;
    *Surface = NULL;
    *UpdateId = 0;
    if (SurfaceResult == DWM_S_GDI_REDIRECTION_SURFACE)
    {
        *Format = D3DDDIFMT_A8R8G8B8;
        *Surface = SHARE;
        *UpdateId = 9;
    }
    return SurfaceResult;
}

static HRESULT WINAPI
UpdateSurface(HWND Window, ULONGLONG UpdateId, DWORD Flags, HMONITOR Monitor, const RECT *UpdateRect)
{
    ++UpdateCalls;
    LastUpdateFlags = Flags;
    return S_OK;
}

static BOOL WINAPI
Present(HDC hdc, PWGL_PRESENTBUFFERS Data)
{
    ++PresentCalls;
    LastPresent = *Data;
    return TRUE;
}

NTSTATUS APIENTRY
D3DKMTPresent(D3DKMT_PRESENT *Data)
{
    ++KmtPresentCalls;
    LastKmtPresent = *Data;
    return STATUS_SUCCESS;
}

static BOOL
PresentToWindow(UINT PrivateDriverDataSize, PVOID PrivateDriverData)
{
    WGL_PRESENTTOREDIRECTIONSURFACE_CB Arguments;

    RtlZeroMemory(&Arguments, sizeof(Arguments));
    Arguments.Version = 3;
    Arguments.hContext = 0x40000200;
    Arguments.PrivateDriverDataSize = PrivateDriverDataSize;
    Arguments.PrivateDriverData = PrivateDriverData;
    Arguments.hSource = 0x40000300;
    SetRect(&Arguments.UpdateRect, 0, 0, 240, 180);
    KmtPresentCalls = 0;
    RtlZeroMemory(&LastKmtPresent, sizeof(LastKmtPresent));
    return wglPresentToRedirectionSurface(DC, &Arguments);
}

static BOOL
Swap(HRESULT Result)
{
    WGL_PRESENTBUFFERS_CB Callback;

    RtlZeroMemory(&Callback, sizeof(Callback));
    Callback.Version = 2;
    Callback.AdapterLuid.LowPart = 0x100;
    Callback.PrivateData = &Callback;
    SetRect(&Callback.UpdateRect, 0, 0, 304, 201);
    SurfaceResult = Result;
    GetCalls = UpdateCalls = PresentCalls = 0;
    RtlZeroMemory(&LastPresent, sizeof(LastPresent));
    return wglPresentBuffers(DC, &Callback);
}

int main(void)
{
    BYTE PrivateData[16] = { 0 };
    BOOL Presented;

    Icd.DrvPresentBuffers = Present;
    DcData.icd_data = &Icd;
    DwmDxGetWindowSharedSurface = GetSurface;
    DwmDxUpdateWindowSharedSurface = UpdateSurface;

    Presented = Swap(DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI);
    CHECK(Presented);
    CHECK(GetCalls == 1);
    CHECK((LastGetFlags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0);
    CHECK(PresentCalls == 1);
    CHECK(LastPresent.hSurface == NULL);
    CHECK(LastPresent.PresentToken == 0);
    CHECK(LastPresent.AdapterLuid.LowPart == 0x100);
    CHECK(LastPresent.PrivateData != NULL);
    CHECK(UpdateCalls == 0);
    CHECK(Icd.PreferGpuSurface == 0);

    Presented = PresentToWindow(0, NULL);
    CHECK(Presented);
    CHECK(KmtPresentCalls == 1);
    CHECK(LastKmtPresent.hWindow == WINDOW);
    CHECK(LastKmtPresent.hContext == 0x40000200);
    CHECK(LastKmtPresent.hSource == 0x40000300);
    CHECK(LastKmtPresent.hDestination == 0);
    CHECK(LastKmtPresent.Flags.Blt == 1);
    CHECK(LastKmtPresent.Flags.SrcRectValid == 1);
    CHECK(LastKmtPresent.Flags.DstRectValid == 1);
    CHECK(LastKmtPresent.DstRect.right == 240 && LastKmtPresent.DstRect.bottom == 180);
    CHECK(LastKmtPresent.PresentHistoryToken.Model == D3DKMT_PM_UNINITIALIZED);

    Presented = PresentToWindow(sizeof(PrivateData), PrivateData);
    CHECK(Presented);
    CHECK(KmtPresentCalls == 1);
    CHECK(LastKmtPresent.hDestination == 0);
    CHECK(LastKmtPresent.PrivateDriverDataSize == sizeof(PrivateData));
    CHECK(LastKmtPresent.pPrivateDriverData == PrivateData);
    Presented = PresentToWindow(sizeof(PrivateData), NULL);
    CHECK(!Presented);
    CHECK(KmtPresentCalls == 0);

    Presented = Swap(DWM_S_GDI_REDIRECTION_SURFACE);
    CHECK(Presented);
    CHECK(PresentCalls == 1);
    CHECK(LastPresent.hSurface == SHARE);
    CHECK(LastPresent.PresentToken == 9);
    CHECK(UpdateCalls == 1);
    CHECK((LastUpdateFlags & DWM_DX_UPDATE_CANCEL) == 0);

    printf("%s: %d checks, %d failures\n", __FILE__, Checks, Failures);
    return Failures != 0;
}
