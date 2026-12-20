/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the return to the registry display mode after a dynamic mode change
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static BOOL
FindOtherMode(
    _In_ const DEVMODEW *Current,
    _Out_ DEVMODEW *Target)
{
    DEVMODEW Mode = { 0 };
    DWORD Index;

    Mode.dmSize = sizeof(Mode);
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++)
    {
        if (Mode.dmBitsPerPel == Current->dmBitsPerPel &&
            (Mode.dmPelsWidth != Current->dmPelsWidth || Mode.dmPelsHeight != Current->dmPelsHeight))
        {
            ZeroMemory(Target, sizeof(*Target));
            Target->dmSize = sizeof(*Target);
            Target->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
            Target->dmBitsPerPel = Mode.dmBitsPerPel;
            Target->dmPelsWidth = Mode.dmPelsWidth;
            Target->dmPelsHeight = Mode.dmPelsHeight;
            return TRUE;
        }
    }
    return FALSE;
}

static void
CheckScreen(
    _In_ DWORD Width,
    _In_ DWORD Height,
    _In_ PCSTR What)
{
    DEVMODEW Current = { 0 };

    Current.dmSize = sizeof(Current);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "%s: no current settings\n", What);
    ok(Current.dmPelsWidth == Width && Current.dmPelsHeight == Height,
       "%s: current mode %lux%lu, expected %lux%lu\n", What, Current.dmPelsWidth, Current.dmPelsHeight, Width, Height);
    ok(GetSystemMetrics(SM_CXSCREEN) == (int)Width && GetSystemMetrics(SM_CYSCREEN) == (int)Height,
       "%s: screen %dx%d, expected %lux%lu\n", What, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
       Width, Height);
}

static void
ObservePrimaryDisplayMode(PCWSTR Expected)
{
    const DWORD Sources[] = { ENUM_CURRENT_SETTINGS, ENUM_REGISTRY_SETTINGS };
    const PCSTR Names[] = { "active", "saved" };
    DEVMODEW Mode;
    WCHAR Dimensions[24];
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Sources); ++Index)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(NULL, Sources[Index], &Mode, 0))
        {
            ok(FALSE, "Could not read the %s default display mode\n", Names[Index]);
            continue;
        }
        wsprintfW(Dimensions, L"%lux%lu", Mode.dmPelsWidth, Mode.dmPelsHeight);
        trace("%s=%ls %lu bpp %lu Hz\n", Names[Index], Dimensions, Mode.dmBitsPerPel,
              Mode.dmDisplayFrequency);
        ok(Mode.dmPelsWidth != 0 && Mode.dmPelsHeight != 0, "Empty %s mode %ls\n", Names[Index], Dimensions);
        if (wcscmp(Expected, L"1"))
            ok(!wcscmp(Expected, Dimensions), "%s mode %ls, expected %ls\n", Names[Index], Dimensions, Expected);
    }
}

#define RESET_COLOR RGB(0x12, 0x34, 0x56)

static LRESULT CALLBACK
ResetPaintProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush(RESET_COLOR);

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static COLORREF
ReadClientPixel(_In_ HWND Window)
{
    HDC Dc = GetDC(Window);
    COLORREF Color = GetPixel(Dc, 4, 4);

    ReleaseDC(Window, Dc);
    return Color;
}

static void
TestSameModeReset(_In_ const DEVMODEW *Current)
{
    WNDCLASSW Class = { 0 };
    DEVMODEW Mode = *Current;
    HWND Window;
    COLORREF Color;
    LONG Result;

    Class.lpfnWndProc = ResetPaintProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SameModeReset";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                             16, 16, 64, 64, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;
    UpdateWindow(Window);
    Color = ReadClientPixel(Window);
    ok(Color == RESET_COLOR, "Painted window reads 0x%06lx\n", Color);

    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_RESET, NULL);
    if (Result != DISP_CHANGE_SUCCESSFUL)
    {
        skip("Resetting the current mode returned %ld\n", Result);
        DestroyWindow(Window);
        return;
    }
    Color = ReadClientPixel(Window);
    ok(Color == RESET_COLOR, "Resetting the current mode lost the window content: 0x%06lx\n", Color);
    CheckScreen(Current->dmPelsWidth, Current->dmPelsHeight, "Same mode reset");
    DestroyWindow(Window);
}

static void
TestPartialDevMode(
    _In_ const DEVMODEW *Current)
{
    DEVMODEW Mode;
    LONG Result;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_DISPLAYFREQUENCY;
    Mode.dmDisplayFrequency = Current->dmDisplayFrequency;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "DM_DISPLAYFREQUENCY alone returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_DISPLAYFREQUENCY;
    Mode.dmPelsWidth = 1;
    Mode.dmPelsHeight = 1;
    Mode.dmDisplayFrequency = Current->dmDisplayFrequency;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "DM_DISPLAYFREQUENCY with unflagged 1x1 returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_BITSPERPEL;
    Mode.dmBitsPerPel = Current->dmBitsPerPel;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "DM_BITSPERPEL alone returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH;
    Mode.dmPelsWidth = Current->dmPelsWidth;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "DM_PELSWIDTH alone returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSHEIGHT;
    Mode.dmPelsHeight = Current->dmPelsHeight;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "DM_PELSHEIGHT alone returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = 0;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "dmFields=0 returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_DISPLAYFREQUENCY;
    Mode.dmDisplayFrequency = 0;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_BADMODE || Result == DISP_CHANGE_FAILED, "DM_DISPLAYFREQUENCY=0 returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH;
    Mode.dmPelsWidth = 0;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_BADMODE || Result == DISP_CHANGE_FAILED, "DM_PELSWIDTH=0 returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSHEIGHT;
    Mode.dmPelsHeight = 0;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_BADMODE || Result == DISP_CHANGE_FAILED, "DM_PELSHEIGHT=0 returned %ld\n", Result);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_BITSPERPEL;
    Mode.dmBitsPerPel = 0;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_BADMODE || Result == DISP_CHANGE_FAILED, "DM_BITSPERPEL=0 returned %ld\n", Result);
}

START_TEST(ChangeDisplaySettingsReset)
{
    DEVMODEW Registry = { 0 }, After = { 0 }, Current = { 0 }, Target;
    WCHAR Expected[24];
    DWORD Length;
    LONG Result;

    Length = GetEnvironmentVariableW(L"LIBERNT_TEST_DISPLAY_RESTART", Expected, ARRAYSIZE(Expected));
    if (Length)
    {
        if (Length < ARRAYSIZE(Expected))
            ObservePrimaryDisplayMode(Expected);
        else
            ok(FALSE, "Expected display mode is too long\n");
        return;
    }

    Registry.dmSize = After.dmSize = Current.dmSize = sizeof(DEVMODEW);
    ok(EnumDisplaySettingsW(NULL, ENUM_REGISTRY_SETTINGS, &Registry), "No registry settings\n");
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "No current settings\n");
    ok((Registry.dmFields & (DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT)) ==
       (DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT), "Registry fields 0x%lx\n", Registry.dmFields);
    TestSameModeReset(&Current);
    TestPartialDevMode(&Current);
    if (Current.dmPelsWidth != Registry.dmPelsWidth || Current.dmPelsHeight != Registry.dmPelsHeight)
    {
        skip("The display already runs a dynamic mode %lux%lu instead of %lux%lu\n",
             Current.dmPelsWidth, Current.dmPelsHeight, Registry.dmPelsWidth, Registry.dmPelsHeight);
        return;
    }
    if (!FindOtherMode(&Current, &Target))
    {
        skip("The display has a single mode\n");
        return;
    }

    Result = ChangeDisplaySettingsExW(NULL, &Target, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Dynamic change to %lux%lu returned %ld\n",
       Target.dmPelsWidth, Target.dmPelsHeight, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return;
    CheckScreen(Target.dmPelsWidth, Target.dmPelsHeight, "Dynamic mode");
    ok(EnumDisplaySettingsW(NULL, ENUM_REGISTRY_SETTINGS, &After), "No registry settings after the change\n");
    ok(After.dmPelsWidth == Registry.dmPelsWidth && After.dmPelsHeight == Registry.dmPelsHeight,
       "The dynamic change wrote %lux%lu to the registry\n", After.dmPelsWidth, After.dmPelsHeight);

    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Returning to the registry mode returned %ld\n", Result);
    CheckScreen(Registry.dmPelsWidth, Registry.dmPelsHeight, "ChangeDisplaySettingsExW(NULL)");

    Result = ChangeDisplaySettingsW(&Target, 0);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Second dynamic change returned %ld\n", Result);
    Result = ChangeDisplaySettingsW(NULL, 0);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "ChangeDisplaySettingsW(NULL) returned %ld\n", Result);
    CheckScreen(Registry.dmPelsWidth, Registry.dmPelsHeight, "ChangeDisplaySettingsW(NULL)");

    if (Result != DISP_CHANGE_SUCCESSFUL)
        ChangeDisplaySettingsExW(NULL, &Registry, NULL, 0, NULL);
}
