/*
 * PROJECT:     ReactOS Kernel - Vista+ APIs
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <cbialo2@outlook.com>
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <shtypes.h>

HDC APIENTRY
NtUserGetDC(HWND hWnd);

NTSYSAPI LONG WINAPI
RtlQueryActivationContextApplicationSettings(
    DWORD Flags,
    HANDLE ActivationContext,
    const WCHAR *Namespace,
    const WCHAR *SettingName,
    WCHAR *Buffer,
    SIZE_T BufferSize,
    SIZE_T *Written);

ULONG APIENTRY
NtUserGetProcessDpiAwarenessContext(HANDLE hProcess);

UINT WINAPI
GetDpiForSystem(VOID);

INT WINAPI
User32GetFoldedPaddedBorder(VOID);

ULONG APIENTRY
NtUserGetThreadDpiAwarenessContext(VOID);

ULONG APIENTRY
NtUserGetWindowDpiAwarenessContext(HWND hWnd);

ULONG APIENTRY
NtUserSetProcessDpiAwarenessContext(ULONG DpiContext, ULONG Flags);

ULONG APIENTRY
NtUserSetThreadDpiAwarenessContext(ULONG DpiContext);

LONG APIENTRY
NtUserGetThreadDpiHostingBehavior(VOID);

LONG APIENTRY
NtUserSetThreadDpiHostingBehavior(LONG Behavior);

LONG APIENTRY
NtUserGetWindowDpiHostingBehavior(HWND hWnd);

BOOL WINAPI User32IsDpiVirtualizationActive(VOID);
BOOL WINAPI User32IsClassicMode(VOID);
BOOL WINAPI User32IsDpiVirtualThread(VOID);
UINT WINAPI User32GetSystemDpi(VOID);

DWORD_PTR APIENTRY
NtUserCallHwnd(HWND hWnd, DWORD Routine);

DWORD_PTR APIENTRY
NtUserCallTwoParam(DWORD_PTR Param1, DWORD_PTR Param2, DWORD Routine);

#define HWND_ROUTINE_ROS_ENABLENCDPISCALING 0x1010
#define TWOPARAM_ROUTINE_ROS_GETMONITORDPI 0x1011
#define TWOPARAM_ROUTINE_ROS_SETMONITORDPI 0x1012
#define HWND_ROUTINE_ROS_GETWINDOWDPI 0x1013

static volatile LONG DpiCacheContextSlot = TLS_OUT_OF_INDEXES;
static volatile LONG DpiCacheGenerationSlot = TLS_OUT_OF_INDEXES;
static volatile LONG DpiCacheGeneration = 1;

static VOID
DpiCacheAllocSlot(volatile LONG *Slot)
{
    DWORD Index = TlsAlloc();

    if (Index == TLS_OUT_OF_INDEXES)
        Index = TLS_OUT_OF_INDEXES - 1;
    if (InterlockedCompareExchange(Slot, (LONG)Index, (LONG)TLS_OUT_OF_INDEXES) != (LONG)TLS_OUT_OF_INDEXES &&
        Index != TLS_OUT_OF_INDEXES - 1)
    {
        TlsFree(Index);
    }
}

static BOOL
DpiCacheReady(VOID)
{
    if (DpiCacheContextSlot == (LONG)TLS_OUT_OF_INDEXES)
        DpiCacheAllocSlot(&DpiCacheContextSlot);
    if (DpiCacheGenerationSlot == (LONG)TLS_OUT_OF_INDEXES)
        DpiCacheAllocSlot(&DpiCacheGenerationSlot);
    return DpiCacheContextSlot != (LONG)(TLS_OUT_OF_INDEXES - 1) &&
           DpiCacheGenerationSlot != (LONG)(TLS_OUT_OF_INDEXES - 1);
}

ULONG
WINAPI
IntGetThreadDpiContext(VOID)
{
    LONG Generation = DpiCacheGeneration;
    DWORD Error = GetLastError();
    ULONG_PTR Cached;
    ULONG Context;

    if (!DpiCacheReady())
        return NtUserGetThreadDpiAwarenessContext();

    Cached = (ULONG_PTR)TlsGetValue(DpiCacheContextSlot);
    if (Cached != 0 &&
        (LONG)(ULONG_PTR)TlsGetValue(DpiCacheGenerationSlot) == Generation)
    {
        SetLastError(Error);
        return (ULONG)(Cached - 1);
    }

    Context = NtUserGetThreadDpiAwarenessContext();
    TlsSetValue(DpiCacheGenerationSlot, (PVOID)(ULONG_PTR)(ULONG)Generation);
    TlsSetValue(DpiCacheContextSlot, (PVOID)((ULONG_PTR)Context + 1));
    SetLastError(Error);
    return Context;
}

ULONG
WINAPI
IntSetThreadDpiContext(ULONG Context)
{
    ULONG Previous = NtUserSetThreadDpiAwarenessContext(Context);
    DWORD Error = GetLastError();

    if (DpiCacheContextSlot != (LONG)TLS_OUT_OF_INDEXES &&
        DpiCacheContextSlot != (LONG)(TLS_OUT_OF_INDEXES - 1))
    {
        TlsSetValue(DpiCacheContextSlot, NULL);
    }
    SetLastError(Error);
    return Previous;
}

BOOL WINAPI
SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT DpiContext);

#define NDEBUG
#include <debug.h>

/* NTUSER DPI context encoding, shared with the Wine win32u pair:
   bits 0-3 awareness, 4-7 version, 8-16 DPI, high bits flags. */
#define NTUSER_DPI_CONTEXT_GET_AWARENESS(ctx)  ((ctx) & 0x0f)
#define NTUSER_DPI_CONTEXT_GET_VERSION(ctx)    (((ctx) & 0xf0) >> 4)
#define NTUSER_DPI_CONTEXT_GET_DPI(ctx)        (((ctx) & 0x1ff00) >> 8)
#define NTUSER_DPI_CONTEXT_GET_FLAGS(ctx)      ((ctx) & 0xfffe0000)
#define NTUSER_DPI_CONTEXT_FLAG_GDISCALED      0x40000000
#define NTUSER_DPI_CONTEXT_FLAG_PROCESS        0x80000000
#define NTUSER_DPI_CONTEXT_FLAG_VALID_MASK \
    (NTUSER_DPI_CONTEXT_FLAG_PROCESS | NTUSER_DPI_CONTEXT_FLAG_GDISCALED)

#define NTUSER_DPI_UNAWARE              0x00006010
#define NTUSER_DPI_UNAWARE_GDISCALED    0x40006010
#define NTUSER_DPI_PER_MONITOR_AWARE    0x00000012
#define NTUSER_DPI_PER_MONITOR_AWARE_V2 0x00000022

static BOOL
IsDpiManifestSpace(_In_ WCHAR Character)
{
    return Character == L' ' || Character == L'\t' || Character == L'\r' || Character == L'\n';
}

static DPI_AWARENESS_CONTEXT
GetManifestDpiContext(_In_reads_(Length) const WCHAR *Value, _In_ SIZE_T Length)
{
    WCHAR Name[32];

    while (Length && IsDpiManifestSpace(*Value))
    {
        ++Value;
        --Length;
    }
    while (Length && IsDpiManifestSpace(Value[Length - 1]))
        --Length;

    if (!Length || Length >= ARRAYSIZE(Name))
        return NULL;

    RtlCopyMemory(Name, Value, Length * sizeof(*Name));
    Name[Length] = UNICODE_NULL;

    if (!lstrcmpiW(Name, L"unaware"))
        return DPI_AWARENESS_CONTEXT_UNAWARE;
    if (!lstrcmpiW(Name, L"system"))
        return DPI_AWARENESS_CONTEXT_SYSTEM_AWARE;
    if (!lstrcmpiW(Name, L"permonitor"))
        return DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE;
    if (!lstrcmpiW(Name, L"permonitorv2"))
        return DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;

    return NULL;
}

VOID
WINAPI
User32InitializeDpiAwareness(VOID)
{
    static const WCHAR Namespace2005[] = L"http://schemas.microsoft.com/SMI/2005/WindowsSettings";
    static const WCHAR Namespace2016[] = L"http://schemas.microsoft.com/SMI/2016/WindowsSettings";
    WCHAR Buffer[256];
    WCHAR *Start, *End;
    DPI_AWARENESS_CONTEXT Context;

    if (RtlQueryActivationContextApplicationSettings(
            0,
            NULL,
            Namespace2016,
            L"dpiAwareness",
            Buffer,
            ARRAYSIZE(Buffer),
            NULL) >= 0)
    {
        for (Start = Buffer; *Start; Start = *End ? End + 1 : End)
        {
            End = Start;
            while (*End && *End != L',')
                ++End;

            Context = GetManifestDpiContext(Start, End - Start);
            if (Context)
            {
                SetProcessDpiAwarenessContext(Context);
                return;
            }

            if (!*End)
                break;
        }
        return;
    }

    if (RtlQueryActivationContextApplicationSettings(
            0,
            NULL,
            Namespace2005,
            L"dpiAware",
            Buffer,
            ARRAYSIZE(Buffer),
            NULL) < 0)
    {
        return;
    }

    if (!lstrcmpiW(Buffer, L"true"))
        Context = DPI_AWARENESS_CONTEXT_SYSTEM_AWARE;
    else if (!lstrcmpiW(Buffer, L"true/pm") || !lstrcmpiW(Buffer, L"per monitor"))
        Context = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE;
    else
        Context = DPI_AWARENESS_CONTEXT_UNAWARE;

    SetProcessDpiAwarenessContext(Context);
}

static UINT
GetRawSystemDpi(VOID)
{
    UINT Dpi = User32GetSystemDpi();

    return Dpi ? Dpi : USER_DEFAULT_SCREEN_DPI;
}

/* Map the public abstract handles onto concrete NTUSER context values */
static UINT
GetNtUserDpiContext(
    _In_ DPI_AWARENESS_CONTEXT dpiContext,
    _In_ UINT SystemDpi)
{
    switch ((ULONG_PTR)dpiContext)
    {
        case (ULONG_PTR)DPI_AWARENESS_CONTEXT_UNAWARE:
            return NTUSER_DPI_UNAWARE;
        case (ULONG_PTR)DPI_AWARENESS_CONTEXT_SYSTEM_AWARE:
            return 0x11 | (SystemDpi << 8);
        case (ULONG_PTR)DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE:
            return NTUSER_DPI_PER_MONITOR_AWARE;
        case (ULONG_PTR)DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2:
            return NTUSER_DPI_PER_MONITOR_AWARE_V2;
        case (ULONG_PTR)DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED:
            return NTUSER_DPI_UNAWARE_GDISCALED;
    }
    return (UINT)(ULONG_PTR)dpiContext;
}

static BOOL
IsValidNtUserDpiContext(
    _In_ UINT Context,
    _In_ UINT SystemDpi)
{
    switch (NTUSER_DPI_CONTEXT_GET_AWARENESS(Context))
    {
        case DPI_AWARENESS_UNAWARE:
            if (NTUSER_DPI_CONTEXT_GET_FLAGS(Context) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
            if (NTUSER_DPI_CONTEXT_GET_VERSION(Context) != 1) return FALSE;
            return NTUSER_DPI_CONTEXT_GET_DPI(Context) == 96;

        case DPI_AWARENESS_SYSTEM_AWARE:
            if (NTUSER_DPI_CONTEXT_GET_FLAGS(Context) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
            if (NTUSER_DPI_CONTEXT_GET_FLAGS(Context) & NTUSER_DPI_CONTEXT_FLAG_GDISCALED) return FALSE;
            if (NTUSER_DPI_CONTEXT_GET_VERSION(Context) != 1) return FALSE;
            return !SystemDpi || NTUSER_DPI_CONTEXT_GET_DPI(Context) == SystemDpi;

        case DPI_AWARENESS_PER_MONITOR_AWARE:
            if (NTUSER_DPI_CONTEXT_GET_FLAGS(Context) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
            if (NTUSER_DPI_CONTEXT_GET_FLAGS(Context) & NTUSER_DPI_CONTEXT_FLAG_GDISCALED) return FALSE;
            if (NTUSER_DPI_CONTEXT_GET_VERSION(Context) != 1 &&
                NTUSER_DPI_CONTEXT_GET_VERSION(Context) != 2) return FALSE;
            return NTUSER_DPI_CONTEXT_GET_DPI(Context) == 0;
    }
    return FALSE;
}

static UINT
GetThreadNtUserDpiContext(VOID)
{
    return NtUserGetThreadDpiAwarenessContext();
}

DPI_AWARENESS_CONTEXT
WINAPI
GetThreadDpiAwarenessContext(VOID)
{
    return (DPI_AWARENESS_CONTEXT)(ULONG_PTR)GetThreadNtUserDpiContext();
}

DPI_AWARENESS_CONTEXT
WINAPI
SetThreadDpiAwarenessContext(
    _In_ DPI_AWARENESS_CONTEXT dpiContext)
{
    UINT SystemDpi = GetRawSystemDpi();
    UINT Context = GetNtUserDpiContext(dpiContext, SystemDpi);

    if (!IsValidNtUserDpiContext(Context, SystemDpi))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    return (DPI_AWARENESS_CONTEXT)(ULONG_PTR)IntSetThreadDpiContext(Context);
}

BOOL
WINAPI
AreDpiAwarenessContextsEqual(_In_ DPI_AWARENESS_CONTEXT Context1, _In_ DPI_AWARENESS_CONTEXT Context2)
{
    UINT Value1 = GetNtUserDpiContext(Context1, GetRawSystemDpi());
    UINT Value2 = GetNtUserDpiContext(Context2, GetRawSystemDpi());

    if (!IsValidNtUserDpiContext(Value1, 0) || !IsValidNtUserDpiContext(Value2, 0))
    {
        return FALSE;
    }

    return (Value1 & ~NTUSER_DPI_CONTEXT_FLAG_PROCESS) == (Value2 & ~NTUSER_DPI_CONTEXT_FLAG_PROCESS);
}

DPI_AWARENESS
WINAPI
GetAwarenessFromDpiAwarenessContext(_In_ DPI_AWARENESS_CONTEXT Context)
{
    UINT Value = GetNtUserDpiContext(Context, GetRawSystemDpi());

    if (!IsValidNtUserDpiContext(Value, 0))
        return DPI_AWARENESS_INVALID;

    return (DPI_AWARENESS)NTUSER_DPI_CONTEXT_GET_AWARENESS(Value);
}

UINT
WINAPI
GetDpiFromDpiAwarenessContext(_In_ DPI_AWARENESS_CONTEXT Context)
{
    UINT Value = GetNtUserDpiContext(Context, GetRawSystemDpi());
    return NTUSER_DPI_CONTEXT_GET_DPI(Value);
}

static BOOL
IsScaleFactorDpi(_In_ UINT Dpi)
{
    static const DEVICE_SCALE_FACTOR ScaleFactors[] =
    {
        SCALE_100_PERCENT, SCALE_125_PERCENT, SCALE_150_PERCENT, SCALE_175_PERCENT,
        SCALE_200_PERCENT, SCALE_225_PERCENT, SCALE_250_PERCENT, SCALE_300_PERCENT,
        SCALE_350_PERCENT, SCALE_400_PERCENT, SCALE_450_PERCENT, SCALE_500_PERCENT
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(ScaleFactors); i++)
    {
        if (Dpi * 100 == (UINT)ScaleFactors[i] * USER_DEFAULT_SCREEN_DPI)
            return TRUE;
    }
    return FALSE;
}

BOOL
WINAPI
IsValidDpiAwarenessContext(_In_ DPI_AWARENESS_CONTEXT Context)
{
    UINT SystemDpi = GetRawSystemDpi();
    UINT Value = GetNtUserDpiContext(Context, SystemDpi);

    if (IsValidNtUserDpiContext(Value, SystemDpi))
        return TRUE;
    return NTUSER_DPI_CONTEXT_GET_AWARENESS(Value) == DPI_AWARENESS_SYSTEM_AWARE &&
           IsValidNtUserDpiContext(Value, 0) &&
           IsScaleFactorDpi(NTUSER_DPI_CONTEXT_GET_DPI(Value));
}

BOOL
WINAPI
IsProcessDPIAware(VOID)
{
    UINT Context = GetThreadNtUserDpiContext();

    return NTUSER_DPI_CONTEXT_GET_AWARENESS(Context) != DPI_AWARENESS_UNAWARE;
}

UINT
WINAPI
GetDpiForSystem(VOID)
{
    if (User32IsDpiVirtualThread())
        return USER_DEFAULT_SCREEN_DPI;

    return GetRawSystemDpi();
}

DPI_AWARENESS_CONTEXT
WINAPI
GetDpiAwarenessContextForProcess(_In_opt_ HANDLE Process)
{
    ULONG Context;

    if (!Process)
        Process = GetCurrentProcess();

    Context = NtUserGetProcessDpiAwarenessContext(Process);
    return Context ? (DPI_AWARENESS_CONTEXT)(ULONG_PTR)Context : NULL;
}

DPI_AWARENESS_CONTEXT
WINAPI
GetWindowDpiAwarenessContext(_In_ HWND hWnd)
{
    ULONG Context = NtUserGetWindowDpiAwarenessContext(hWnd);
    return Context ? (DPI_AWARENESS_CONTEXT)(ULONG_PTR)Context : NULL;
}

DPI_HOSTING_BEHAVIOR
WINAPI
GetThreadDpiHostingBehavior(VOID)
{
    return (DPI_HOSTING_BEHAVIOR)NtUserGetThreadDpiHostingBehavior();
}

DPI_HOSTING_BEHAVIOR
WINAPI
SetThreadDpiHostingBehavior(_In_ DPI_HOSTING_BEHAVIOR Value)
{
    return (DPI_HOSTING_BEHAVIOR)NtUserSetThreadDpiHostingBehavior((LONG)Value);
}

DPI_HOSTING_BEHAVIOR
WINAPI
GetWindowDpiHostingBehavior(_In_ HWND hWnd)
{
    return (DPI_HOSTING_BEHAVIOR)NtUserGetWindowDpiHostingBehavior(hWnd);
}

UINT
WINAPI
GetDpiForWindow(
    _In_ HWND hWnd)
{
    DPI_AWARENESS_CONTEXT Context = GetWindowDpiAwarenessContext(hWnd);

    if (!Context)
        return 0;

    if (User32IsDpiVirtualizationActive() &&
        GetAwarenessFromDpiAwarenessContext(Context) == DPI_AWARENESS_UNAWARE)
    {
        return USER_DEFAULT_SCREEN_DPI;
    }

    if (GetAwarenessFromDpiAwarenessContext(Context) == DPI_AWARENESS_PER_MONITOR_AWARE)
        return (UINT)NtUserCallHwnd(hWnd, HWND_ROUTINE_ROS_GETWINDOWDPI);

    return GetRawSystemDpi();
}

BOOL
WINAPI
SetProcessDpiAwarenessContext(_In_ DPI_AWARENESS_CONTEXT Context)
{
    UINT SystemDpi = GetRawSystemDpi();
    UINT Value = GetNtUserDpiContext(Context, SystemDpi);

    if (!IsValidNtUserDpiContext(Value, SystemDpi))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Value = NtUserSetProcessDpiAwarenessContext(Value, 0);
    InterlockedIncrement(&DpiCacheGeneration);
    return !!Value;
}

BOOL
WINAPI
SetProcessDPIAware(VOID)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    return TRUE;
}

BOOL
WINAPI
GetProcessDpiAwarenessInternal(_In_opt_ HANDLE Process, _Out_ DPI_AWARENESS *Awareness)
{
    ULONG Context;

    if (!Awareness)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!Process)
        Process = GetCurrentProcess();

    *Awareness = DPI_AWARENESS_INVALID;
    Context = NtUserGetProcessDpiAwarenessContext(Process);
    if (!Context)
    {
        if (GetLastError() == ERROR_INVALID_HANDLE)
            SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *Awareness = (DPI_AWARENESS)NTUSER_DPI_CONTEXT_GET_AWARENESS(Context);
    return TRUE;
}

BOOL
WINAPI
SetProcessDpiAwarenessInternal(_In_ DPI_AWARENESS Awareness)
{
    static const DPI_AWARENESS_CONTEXT Contexts[] =
    {
        DPI_AWARENESS_CONTEXT_UNAWARE,
        DPI_AWARENESS_CONTEXT_SYSTEM_AWARE,
        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE
    };

    if (Awareness < DPI_AWARENESS_UNAWARE || Awareness > DPI_AWARENESS_PER_MONITOR_AWARE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return SetProcessDpiAwarenessContext(Contexts[Awareness]);
}

BOOL
WINAPI
GetDpiForMonitorInternal(_In_ HMONITOR Monitor, _In_ UINT Type, _Out_ UINT *DpiX, _Out_ UINT *DpiY)
{
    MONITORINFO MonitorInfo = { sizeof(MonitorInfo) };
    UINT Dpi;

    if (Type > 2)
    {
        SetLastError(ERROR_BAD_ARGUMENTS);
        return FALSE;
    }

    if (!DpiX || !DpiY)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    if (!GetMonitorInfoW(Monitor, &MonitorInfo))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /* TODO: raw and angular DPI from the monitor's EDID size; they report the scaled DPI meanwhile */
    switch (GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext()))
    {
        case DPI_AWARENESS_UNAWARE:
            Dpi = User32IsDpiVirtualThread() ? USER_DEFAULT_SCREEN_DPI : GetRawSystemDpi();
            break;
        case DPI_AWARENESS_PER_MONITOR_AWARE:
            Dpi = (UINT)NtUserCallTwoParam((DWORD_PTR)Monitor, 0, TWOPARAM_ROUTINE_ROS_GETMONITORDPI);
            if (Dpi == 0)
                Dpi = GetRawSystemDpi();
            break;
        default:
            Dpi = GetRawSystemDpi();
            break;
    }
    *DpiX = Dpi;
    *DpiY = Dpi;
    return TRUE;
}

BOOL
WINAPI
LiberSetDpiForMonitor(_In_ HMONITOR Monitor, _In_ UINT Dpi)
{
    return (BOOL)NtUserCallTwoParam((DWORD_PTR)Monitor, Dpi, TWOPARAM_ROUTINE_ROS_SETMONITORDPI);
}

static INT
ScaleDpiValue(INT Value, UINT SourceDpi, UINT TargetDpi)
{
    LONGLONG Magnitude;

    if (!SourceDpi)
        SourceDpi = USER_DEFAULT_SCREEN_DPI;

    if (Value >= 0)
        return (INT)(((LONGLONG)Value * TargetDpi + SourceDpi / 2) / SourceDpi);

    Magnitude = -(LONGLONG)Value;
    return -(INT)((Magnitude * TargetDpi + SourceDpi / 2) / SourceDpi);
}

static VOID
ScaleLogFontForDpi(_Inout_ PLOGFONTW LogFont, UINT SourceDpi, UINT TargetDpi)
{
    LogFont->lfHeight = ScaleDpiValue(LogFont->lfHeight, SourceDpi, TargetDpi);
    LogFont->lfWidth = ScaleDpiValue(LogFont->lfWidth, SourceDpi, TargetDpi);
}

BOOL
WINAPI
SystemParametersInfoForDpi(_In_ UINT Action, _In_ UINT Param, _Inout_opt_ PVOID Data, _In_ UINT Flags, _In_ UINT Dpi)
{
    UINT SystemDpi = User32IsDpiVirtualThread() ? USER_DEFAULT_SCREEN_DPI : GetRawSystemDpi();
    INT Padded;

    if (!Data)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Dpi)
        Dpi = SystemDpi;

    switch (Action)
    {
        case SPI_GETICONTITLELOGFONT:
        {
            PLOGFONTW LogFont = Data;

            if (!SystemParametersInfoW(Action, Param, Data, Flags))
                return FALSE;
            ScaleLogFontForDpi(LogFont, SystemDpi, Dpi);
            return TRUE;
        }

        case SPI_GETNONCLIENTMETRICS:
        {
            PNONCLIENTMETRICSW Metrics = Data;
            NONCLIENTMETRICSW LocalMetrics;
            UINT Size = Metrics->cbSize;

            if (Size != sizeof(*Metrics) && Size != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth))
            {
                SetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }

            LocalMetrics.cbSize = sizeof(LocalMetrics);
            if (!SystemParametersInfoW(Action, sizeof(LocalMetrics), &LocalMetrics, Flags))
            {
                return FALSE;
            }
            Padded = User32IsClassicMode() ? 0 : User32GetFoldedPaddedBorder();
            if (Padded)
            {
                LocalMetrics.iBorderWidth -= Padded;
                LocalMetrics.iPaddedBorderWidth = Padded;
            }

            LocalMetrics.iBorderWidth = ScaleDpiValue(LocalMetrics.iBorderWidth, SystemDpi, Dpi);
            LocalMetrics.iScrollWidth = ScaleDpiValue(LocalMetrics.iScrollWidth, SystemDpi, Dpi);
            LocalMetrics.iScrollHeight = ScaleDpiValue(LocalMetrics.iScrollHeight, SystemDpi, Dpi);
            LocalMetrics.iCaptionWidth = ScaleDpiValue(LocalMetrics.iCaptionWidth, SystemDpi, Dpi);
            LocalMetrics.iCaptionHeight = ScaleDpiValue(LocalMetrics.iCaptionHeight, SystemDpi, Dpi);
            LocalMetrics.iSmCaptionWidth = ScaleDpiValue(LocalMetrics.iSmCaptionWidth, SystemDpi, Dpi);
            LocalMetrics.iSmCaptionHeight = ScaleDpiValue(LocalMetrics.iSmCaptionHeight, SystemDpi, Dpi);
            LocalMetrics.iMenuWidth = ScaleDpiValue(LocalMetrics.iMenuWidth, SystemDpi, Dpi);
            LocalMetrics.iMenuHeight = ScaleDpiValue(LocalMetrics.iMenuHeight, SystemDpi, Dpi);
            LocalMetrics.iPaddedBorderWidth = User32IsClassicMode() ? 0 :
                                              ScaleDpiValue(LocalMetrics.iPaddedBorderWidth, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfCaptionFont, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfSmCaptionFont, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfMenuFont, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfStatusFont, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfMessageFont, SystemDpi, Dpi);
            LocalMetrics.cbSize = Size;
            CopyMemory(Metrics, &LocalMetrics, Size);
            return TRUE;
        }

        case SPI_GETICONMETRICS:
        {
            PICONMETRICSW Metrics = Data;
            ICONMETRICSW LocalMetrics;

            if (Metrics->cbSize != sizeof(*Metrics))
            {
                SetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }

            LocalMetrics.cbSize = sizeof(LocalMetrics);
            if (!SystemParametersInfoW(Action, sizeof(LocalMetrics), &LocalMetrics, Flags))
            {
                return FALSE;
            }

            LocalMetrics.iHorzSpacing = ScaleDpiValue(LocalMetrics.iHorzSpacing, SystemDpi, Dpi);
            LocalMetrics.iVertSpacing = ScaleDpiValue(LocalMetrics.iVertSpacing, SystemDpi, Dpi);
            ScaleLogFontForDpi(&LocalMetrics.lfFont, SystemDpi, Dpi);
            *Metrics = LocalMetrics;
            return TRUE;
        }
    }

    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

static INT
GetCaptionAverageWidth(_In_ const LOGFONTW *LogFont)
{
    TEXTMETRICW TextMetrics;
    HFONT Font, OldFont;
    LONG Width = 0;
    HDC hDC;

    hDC = NtUserGetDC(NULL);
    Font = CreateFontIndirectW(LogFont);
    if (hDC && Font)
    {
        OldFont = SelectObject(hDC, Font);
        if (OldFont)
        {
            Width = GdiGetCharDimensions(hDC, &TextMetrics, NULL);
            SelectObject(hDC, OldFont);
        }
    }
    if (Font)
        DeleteObject(Font);
    if (hDC)
        ReleaseDC(NULL, hDC);
    return Width;
}

INT
WINAPI
GetSystemMetricsForDpi(_In_ INT Index, _In_ UINT Dpi)
{
    NONCLIENTMETRICSW Metrics;
    ICONMETRICSW IconMetrics;
    UINT Value;
    BOOL Classic;
    INT BorderUnit;

    if (!Dpi)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Classic = User32IsClassicMode();
    BorderUnit = Classic ? max(1, ScaleDpiValue(1, USER_DEFAULT_SCREEN_DPI, Dpi)) : 1;

    switch (Index)
    {
        case SM_CXBORDER:
        case SM_CYBORDER:
            return BorderUnit;

        case SM_CXEDGE:
        case SM_CYEDGE:
            return 2 * BorderUnit;

        case SM_CXDLGFRAME:
        case SM_CYDLGFRAME:
            return 3 * BorderUnit;
        case SM_CXVSCROLL:
        case SM_CYHSCROLL:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return max(Metrics.iScrollWidth, 8);

        case SM_CYCAPTION:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iCaptionHeight + 1;

        case SM_CYVTHUMB:
        case SM_CXHTHUMB:
        case SM_CYVSCROLL:
        case SM_CXHSCROLL:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return max(Metrics.iScrollHeight, 8);

        case SM_CXICON:
        case SM_CYICON:
            return ScaleDpiValue(32, USER_DEFAULT_SCREEN_DPI, Dpi);

        case SM_CXCURSOR:
        case SM_CYCURSOR:
            Value = ScaleDpiValue(32, USER_DEFAULT_SCREEN_DPI, Dpi);
            if (Value >= 96)
                return 96;
            if (Value >= 64)
                return 64;
            if (Value >= 48)
                return 48;
            return 32;

        case SM_CYMENU:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iMenuHeight + 1;

        case SM_CXSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return max(Metrics.iCaptionWidth, 8);

        case SM_CYSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iCaptionHeight;

        case SM_CXFRAME:
        case SM_CYFRAME:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return max(Metrics.iBorderWidth, 1) + 3 * BorderUnit;

        case SM_CXPADDEDBORDER:
            if (Classic)
                return 0;
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iPaddedBorderWidth;

        case SM_CXMIN:
        case SM_CXMINTRACK:
        case SM_CYMIN:
        case SM_CYMINTRACK:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            Value = 2 * (max(Metrics.iBorderWidth, 1) + 3 * BorderUnit +
                         (Classic ? 0 : Metrics.iPaddedBorderWidth));
            if (Index == SM_CYMIN || Index == SM_CYMINTRACK)
                return Metrics.iCaptionHeight + 1 + Value;
            return 4 * Metrics.iCaptionHeight + 4 +
                   4 * GetCaptionAverageWidth(&Metrics.lfCaptionFont) + Value;

        case SM_CXICONSPACING:
        case SM_CYICONSPACING:
            IconMetrics.cbSize = sizeof(IconMetrics);
            if (!SystemParametersInfoForDpi(SPI_GETICONMETRICS, sizeof(IconMetrics), &IconMetrics, 0, Dpi))
            {
                return 0;
            }
            return (Index == SM_CXICONSPACING) ? IconMetrics.iHorzSpacing : IconMetrics.iVertSpacing;

        case SM_CXSMICON:
        case SM_CYSMICON:
            return ScaleDpiValue(16, USER_DEFAULT_SCREEN_DPI, Dpi) & ~1;

        case SM_CYSMCAPTION:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iSmCaptionHeight + 1;

        case SM_CXSMSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iSmCaptionWidth;

        case SM_CYSMSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iSmCaptionHeight;

        case SM_CXMENUSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iMenuWidth;

        case SM_CYMENUSIZE:
            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }
            return Metrics.iMenuHeight;

        case SM_CXMENUCHECK:
        case SM_CYMENUCHECK:
        {
            HDC hDC;
            HFONT Font, OldFont;
            TEXTMETRICW TextMetrics;

            Metrics.cbSize = sizeof(Metrics);
            if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
            {
                return 0;
            }

            hDC = NtUserGetDC(NULL);
            Font = CreateFontIndirectW(&Metrics.lfMenuFont);
            if (!hDC || !Font)
            {
                if (Font)
                    DeleteObject(Font);
                if (hDC)
                    ReleaseDC(NULL, hDC);
                return 13;
            }

            OldFont = SelectObject(hDC, Font);
            if (!OldFont || !GetTextMetricsW(hDC, &TextMetrics))
                Value = 13;
            else
                Value = (TextMetrics.tmHeight + TextMetrics.tmExternalLeading - 1) | 1;
            if (OldFont)
                SelectObject(hDC, OldFont);
            DeleteObject(Font);
            ReleaseDC(NULL, hDC);
            return Value;
        }
    }

    return GetSystemMetrics(Index);
}

BOOL
WINAPI
AdjustWindowRectExForDpi(_Inout_ LPRECT Rect, _In_ DWORD Style, _In_ BOOL Menu, _In_ DWORD ExStyle, _In_ UINT Dpi)
{
    NONCLIENTMETRICSW Metrics;
    INT Adjust = 0;
    BOOL Classic;
    INT BorderUnit;

    if (!Rect || !Dpi)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Classic = User32IsClassicMode();
    BorderUnit = Classic ? max(1, ScaleDpiValue(1, USER_DEFAULT_SCREEN_DPI, Dpi)) : 1;

    Metrics.cbSize = sizeof(Metrics);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0, Dpi))
    {
        return FALSE;
    }

    if ((ExStyle & (WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
    {
        Adjust = BorderUnit;
    }
    else if ((ExStyle & WS_EX_DLGMODALFRAME) || (Style & (WS_THICKFRAME | WS_DLGFRAME)))
    {
        Adjust = 2 * BorderUnit;
    }

    if ((Style & WS_THICKFRAME) || ((Style & WS_CAPTION) == WS_CAPTION && !Classic && GetSystemMetrics(SM_CXPADDEDBORDER)))
        Adjust += Metrics.iBorderWidth + (Classic ? 0 : Metrics.iPaddedBorderWidth);

    if ((Style & (WS_BORDER | WS_DLGFRAME)) || (ExStyle & WS_EX_DLGMODALFRAME))
    {
        Adjust += BorderUnit;
    }

    InflateRect(Rect, Adjust, Adjust);

    if ((Style & WS_CAPTION) == WS_CAPTION)
    {
        Rect->top -= (ExStyle & WS_EX_TOOLWINDOW) ? Metrics.iSmCaptionHeight + 1 : Metrics.iCaptionHeight + 1;
    }
    if (Menu)
        Rect->top -= Metrics.iMenuHeight + 1;

    if (ExStyle & WS_EX_CLIENTEDGE)
    {
        InflateRect(Rect, 2 * BorderUnit, 2 * BorderUnit);
    }

    return TRUE;
}

BOOL
WINAPI
EnableNonClientDpiScaling(
    _In_ HWND hWnd)
{
    return (BOOL)NtUserCallHwnd(hWnd, HWND_ROUTINE_ROS_ENABLENCDPISCALING);
}

BOOL
WINAPI
GetPhysicalCursorPos(
    _Out_ LPPOINT lpPoint)
{
    return GetCursorPos(lpPoint);
}

HWND
WINAPI
WindowFromPhysicalPoint(
    _In_ POINT Point)
{
    return WindowFromPoint(Point);
}

static BOOL
IntValidatePerMonitorDpiPoint(
    _In_ HWND hwnd,
    _In_ const POINT *point)
{
    RECT Rect;

    if (!point)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetWindowRect(hwnd, &Rect)) return FALSE;
    return point->x >= Rect.left && point->y >= Rect.top && point->x <= Rect.right && point->y <= Rect.bottom;
}

BOOL
WINAPI
LogicalToPhysicalPoint(
    _In_ HWND hWnd,
    _Inout_ POINT *Point)
{
    return IntValidatePerMonitorDpiPoint(hWnd, Point);
}

static BOOL
IntConvertPerMonitorDpiPoint(
    _In_ HWND hwnd,
    _Inout_ POINT *point,
    _In_ BOOL ToPhysical)
{
    RECT Rect;
    UINT Dpi = User32GetSystemDpi();
    BOOL Virtual;

    if (!point)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetWindowRect(hwnd, &Rect))
        return FALSE;
    Virtual = User32IsDpiVirtualizationActive() &&
              NTUSER_DPI_CONTEXT_GET_AWARENESS(NtUserGetWindowDpiAwarenessContext(hwnd)) == DPI_AWARENESS_UNAWARE;
    if (User32IsDpiVirtualThread())
    {
        Rect.left = MulDiv(Rect.left, Dpi, USER_DEFAULT_SCREEN_DPI);
        Rect.top = MulDiv(Rect.top, Dpi, USER_DEFAULT_SCREEN_DPI);
        Rect.right = MulDiv(Rect.right, Dpi, USER_DEFAULT_SCREEN_DPI);
        Rect.bottom = MulDiv(Rect.bottom, Dpi, USER_DEFAULT_SCREEN_DPI);
    }
    if (Virtual && ToPhysical)
    {
        Rect.left = MulDiv(Rect.left, USER_DEFAULT_SCREEN_DPI, Dpi);
        Rect.top = MulDiv(Rect.top, USER_DEFAULT_SCREEN_DPI, Dpi);
        Rect.right = MulDiv(Rect.right, USER_DEFAULT_SCREEN_DPI, Dpi);
        Rect.bottom = MulDiv(Rect.bottom, USER_DEFAULT_SCREEN_DPI, Dpi);
    }
    if (point->x < Rect.left || point->y < Rect.top || point->x > Rect.right || point->y > Rect.bottom)
        return FALSE;
    if (Virtual)
    {
        point->x = ToPhysical ? MulDiv(point->x, Dpi, USER_DEFAULT_SCREEN_DPI) : MulDiv(point->x, USER_DEFAULT_SCREEN_DPI, Dpi);
        point->y = ToPhysical ? MulDiv(point->y, Dpi, USER_DEFAULT_SCREEN_DPI) : MulDiv(point->y, USER_DEFAULT_SCREEN_DPI, Dpi);
    }
    return TRUE;
}

BOOL
WINAPI
LogicalToPhysicalPointForPerMonitorDPI(
    _In_ HWND hwnd,
    _Inout_ POINT *point)
{
    return IntConvertPerMonitorDpiPoint(hwnd, point, TRUE);
}

BOOL
WINAPI
PhysicalToLogicalPointForPerMonitorDPI(
    _In_ HWND hwnd,
    _Inout_ POINT *point)
{
    return IntConvertPerMonitorDpiPoint(hwnd, point, FALSE);
}

BOOL
WINAPI
PhysicalToLogicalPoint(
    _In_ HWND hWnd,
    _Inout_ POINT *Point)
{
    return IntValidatePerMonitorDpiPoint(hWnd, Point);
}

BOOL
WINAPI
TransformPoint(
    _Inout_opt_ POINT *Point,
    _In_ DPI_AWARENESS_CONTEXT FromContext,
    _In_ DPI_AWARENESS_CONTEXT ToContext,
    _In_opt_ HMONITOR hMonitor)
{
    UINT Dpi = User32GetSystemDpi();
    BOOL FromVirtual, ToVirtual;

    UNREFERENCED_PARAMETER(hMonitor);

    if (!IsValidDpiAwarenessContext(FromContext) || !IsValidDpiAwarenessContext(ToContext))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    FromVirtual = GetAwarenessFromDpiAwarenessContext(FromContext) == DPI_AWARENESS_UNAWARE;
    ToVirtual = GetAwarenessFromDpiAwarenessContext(ToContext) == DPI_AWARENESS_UNAWARE;
    if (Point && FromVirtual != ToVirtual && User32IsDpiVirtualizationActive())
    {
        Point->x = MulDiv(Point->x, ToVirtual ? USER_DEFAULT_SCREEN_DPI : Dpi, ToVirtual ? Dpi : USER_DEFAULT_SCREEN_DPI);
        Point->y = MulDiv(Point->y, ToVirtual ? USER_DEFAULT_SCREEN_DPI : Dpi, ToVirtual ? Dpi : USER_DEFAULT_SCREEN_DPI);
    }
    return TRUE;
}
