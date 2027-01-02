/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The user32.dll exports that Windows publishes by number or without documentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "user_private.h"
#include "winternl.h"
#include "resources.h"

BOOL WINAPI TransformPoint(POINT *Point, DPI_AWARENESS_CONTEXT To, DPI_AWARENESS_CONTEXT From);

#define IME_HOTKEY_ACTION_ADD 1
#define IME_HOTKEY_ACTION_REMOVE 2
#define MB_STRING_COUNT (IDS_STRING_CONTINUE - IDS_STRING_OK + 1)
#define DRAW_FRAME_INVERT 4
#define DRAW_FRAME_COLOR_SHIFT 3

DWORD WINAPI GetPrefixCount(const WCHAR *Text, INT Length, WCHAR *Output, INT OutputLength)
{
    WORD Position = 0xffff, Removed = 0;
    INT Read = 0, Written = 0;

    while (Read < Length && Text[Read])
    {
        if (Output && Written >= OutputLength)
            break;
        if (Text[Read] == '&')
        {
            Read++;
            Removed++;
            if (Read >= Length || !Text[Read])
                break;
            if (Text[Read] != '&')
                Position = (WORD)Written;
        }
        if (Output)
            Output[Written] = Text[Read];
        Written++;
        Read++;
    }
    if (Output)
        Output[Written] = 0;
    return MAKELONG(Position, Removed);
}

BOOL WINAPI TransformRect(RECT *Rect, DPI_AWARENESS_CONTEXT To, DPI_AWARENESS_CONTEXT From)
{
    POINT *Points = (POINT *)Rect;

    return TransformPoint(Points, To, From) && TransformPoint(Points ? Points + 1 : NULL, To, From);
}

static void *AllocateString(void **Target, INT *TargetLength, INT DefaultLength, SIZE_T CharacterSize, BOOL Allocate)
{
    if (*TargetLength == -1)
    {
        if (!Allocate)
            return NULL;
        *TargetLength = DefaultLength;
    }
    if (Allocate)
        *Target = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)*TargetLength * CharacterSize);
    return *Target;
}

INT WINAPI MBToWCSEx(WORD CodePage, const char *Source, INT SourceLength, WCHAR **Target, INT TargetLength, BOOL Allocate)
{
    DWORD Size = 0;
    INT Length;

    if (!Source || !SourceLength || !TargetLength)
        return 0;
    if (SourceLength == -1)
        SourceLength = strlen(Source) + 1;
    if (!AllocateString((void **)Target, &TargetLength, SourceLength, sizeof(WCHAR), Allocate))
        return 0;
    if (CodePage == CP_ACP)
    {
        RtlMultiByteToUnicodeN(*Target, TargetLength * sizeof(WCHAR), &Size, Source, SourceLength);
        return Size / sizeof(WCHAR);
    }
    Length = MultiByteToWideChar(CodePage, 0, Source, SourceLength, *Target, TargetLength);
    if (!Length && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
        Length = TargetLength;
    return Length;
}

INT WINAPI WCSToMBEx(WORD CodePage, const WCHAR *Source, INT SourceLength, char **Target, INT TargetLength, BOOL Allocate)
{
    DWORD Size = 0;
    INT Length;

    if (!Source || !SourceLength || !TargetLength)
        return 0;
    if (SourceLength == -1)
        SourceLength = wcslen(Source) + 1;
    if (!AllocateString((void **)Target, &TargetLength, SourceLength * 2, sizeof(char), Allocate))
        return 0;
    if (CodePage == CP_ACP)
    {
        RtlUnicodeToMultiByteN(*Target, TargetLength, &Size, Source, SourceLength * sizeof(WCHAR));
        return Size;
    }
    Length = WideCharToMultiByte(CodePage, 0, Source, SourceLength, *Target, TargetLength, NULL, NULL);
    if (!Length && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
        Length = TargetLength;
    return Length;
}

const WCHAR *WINAPI MB_GetString(UINT Index)
{
    static WCHAR Strings[MB_STRING_COUNT][32];
    WCHAR Buffer[ARRAY_SIZE(Strings[0])];

    if (Index >= MB_STRING_COUNT)
        return NULL;
    if (!LoadStringW(user32_module, IDS_STRING_OK + Index, Buffer, ARRAY_SIZE(Buffer)))
        return NULL;
    memcpy(Strings[Index], Buffer, sizeof(Buffer));
    return Strings[Index];
}

BOOL WINAPI DrawFrame(HDC Dc, const RECT *Rect, INT Size, DWORD Type)
{
    DWORD Rop = (Type & DRAW_FRAME_INVERT) ? PATINVERT : PATCOPY;
    HBRUSH Brush = GetSysColorBrush(Type >> DRAW_FRAME_COLOR_SHIFT);
    INT Width = Rect->right - Rect->left, Height = Rect->bottom - Rect->top;
    HGDIOBJ Previous;

    if (!Brush)
        return TRUE;
    Previous = SelectObject(Dc, Brush);
    PatBlt(Dc, Rect->left, Rect->top, Width, Size, Rop);
    PatBlt(Dc, Rect->left, Rect->bottom - Size, Width, Size, Rop);
    PatBlt(Dc, Rect->left, Rect->top + Size, Size, Height - 2 * Size, Rop);
    PatBlt(Dc, Rect->right - Size, Rect->top + Size, Size, Height - 2 * Size, Rop);
    SelectObject(Dc, Previous);
    return TRUE;
}

UINT WINAPI GetInternalWindowPos(HWND Window, RECT *NormalRect, POINT *MinimizedPoint)
{
    WINDOWPLACEMENT Placement = { sizeof(Placement) };

    if (!NtUserGetWindowPlacement(Window, &Placement))
        return 0;
    if (NormalRect)
        *NormalRect = Placement.rcNormalPosition;
    if (MinimizedPoint)
        *MinimizedPoint = Placement.ptMinPosition;
    return Placement.showCmd;
}

BOOL WINAPI DdeGetQualityOfService(HWND Client, HWND Server, SECURITY_QUALITY_OF_SERVICE *Quality)
{
    return TRUE;
}

BOOL WINAPI CliImmSetHotKey(DWORD Id, UINT Modifiers, UINT VirtualKey, HKL Layout)
{
    DWORD Action = VirtualKey ? IME_HOTKEY_ACTION_ADD : IME_HOTKEY_ACTION_REMOVE;

    return NtUserSetImeHotKey(Id, Modifiers, VirtualKey, Layout, Action);
}

HANDLE WINAPI InitThreadCoreMessagingIocp(HWND Window)
{
    DWORD Flags;

    return NtUserInitThreadCoreMessagingIocp2(Window, &Flags);
}

BOOL WINAPI IsCurrentProcessGdiScaledX(void)
{
    return AreDpiAwarenessContextsEqual(GetDpiAwarenessContextForProcess(GetCurrentProcess()),
                                        DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
}

BOOL WINAPI IsWindowGdiScaledX(HWND Window)
{
    if (!IsWindow(Window))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(Window), DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
}

UINT WINAPI GetWindowDPI(HWND Window)
{
    if (!IsWindow(Window))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return GetDpiForWindow(Window);
}

DWORD WINAPI GetRealWindowOwner(HWND Window)
{
    DWORD ProcessId = 0;
    HWND Hung;

    if (!IsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    Hung = NtUserHungWindowFromGhostWindow(Window);
    GetWindowThreadProcessId(Hung ? Hung : Window, &ProcessId);
    return ProcessId;
}

UINT WINAPI GetDpiForSession(void)
{
    return NtUserGetSystemDpiForProcess(NULL);
}

DWORD WINAPI GetDialogBaseUnits96(void)
{
    LONG Units = GetDialogBaseUnits();
    UINT Dpi = GetDpiForSystem();

    return MAKELONG(MulDiv(LOWORD(Units), USER_DEFAULT_SCREEN_DPI, Dpi), MulDiv(HIWORD(Units), USER_DEFAULT_SCREEN_DPI, Dpi));
}

SIZE WINAPI GetOemCheckboxSize(void)
{
    LONG Edge = 12 * GetDpiForSystem() / USER_DEFAULT_SCREEN_DPI + 1;
    SIZE Size = { Edge, Edge };

    return Size;
}

BOOL WINAPI IsCoreWindow(HWND Window)
{
    if (!IsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* TODO: the windows of the core window class */
    return FALSE;
}

BOOL WINAPI HasDeferredKeyboardInput(void)
{
    /* TODO: keyboard input deferred for the thread */
    return FALSE;
}

BOOL WINAPI ForceEnableNumpadTranslation(BOOL Enable)
{
    static LONG Forced;

    /* TODO: translate the numeric keypad while it is forced */
    return InterlockedExchange(&Forced, Enable != FALSE);
}

BOOL WINAPI SetOCTBannedApiExemption(BOOL Exempt)
{
    /* TODO: the check of the banned transform functions */
    return Exempt;
}
