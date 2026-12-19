/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the page shows through the transparent track of the Settings content scrollbar
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

static DWORD
ChooseSettingsTheme(PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL CALLBACK
FindScrollBar(HWND Window, LPARAM Param)
{
    WCHAR Class[16];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpiW(Class, L"ScrollBar"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

START_TEST(ContentScrollBar)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    SCROLLBARINFO Geometry = { sizeof(Geometry) };
    HWND Window, Bar = NULL;
    HDC Dc;
    COLORREF Page, Track;
    UINT Dpi;
    RECT Client;
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };

    ok(ChooseSettingsTheme(L"Earzu") == 0, "The Earzu theme could not be chosen\n");
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
        ChooseSettingsTheme(L"LiberNT");
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
    {
        EnumChildWindows(Window, FindScrollBar, (LPARAM)&Bar);
        ok(Bar != NULL, "The Settings page has no content scrollbar\n");
    }
    if (Window && Bar)
    {
        Dpi = GetDpiForWindow(Window);
        RedrawWindow(Bar, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        GetScrollBarInfo(Bar, OBJID_CLIENT, &Geometry);
        GetClientRect(Bar, &Client);
        Dc = GetDC(Window);
        Page = GetPixel(Dc, MulDiv(248 + 4, Dpi, 96), MulDiv(6, Dpi, 96));
        ReleaseDC(Window, Dc);
        Dc = GetDC(Bar);
        Track = GetPixel(Dc, Client.right / 2, Geometry.xyThumbBottom + MulDiv(10, Dpi, 96));
        ReleaseDC(Bar, Dc);
        ok(Geometry.xyThumbBottom + MulDiv(10, Dpi, 96) < Client.bottom, "The thumb leaves no track below it\n");
        ok(Track == Page, "The transparent Earzu track shows 0x%06lx instead of the page 0x%06lx\n", Track, Page);
        {
            typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
            PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
            RECT Box;
            HDC Screen;
            LONG Y, First = -1, Last = -1, X, Want;
            COLORREF Back, Ink = CLR_INVALID, InkBack = CLR_INVALID;

            if (pFlush)
                pFlush();
            GetWindowRect(Bar, &Box);
            X = (Box.left + Box.right) / 2;
            Screen = GetDC(NULL);
            for (Y = Box.top; Y < Box.bottom; Y++)
            {
                COLORREF Pixel = GetPixel(Screen, X, Y);

                Back = GetPixel(Screen, Box.left - MulDiv(3, Dpi, 96), Y);
                LONG Distance = labs((LONG)GetRValue(Pixel) - GetRValue(Back)) + labs((LONG)GetGValue(Pixel) - GetGValue(Back)) +
                                labs((LONG)GetBValue(Pixel) - GetBValue(Back));

                if (Distance > 60 && (First < 0 || Last == Y - Box.top - 1))
                {
                    if (First < 0)
                        First = Y - Box.top;
                    Last = Y - Box.top;
                    if (Last - First == MulDiv(12, Dpi, 96))
                    {
                        Ink = Pixel;
                        InkBack = Back;
                    }
                }
                else if (First >= 0 && Last != Y - Box.top)
                    break;
            }
            ReleaseDC(NULL, Screen);
            ok(First >= 0 && First <= MulDiv(7, Dpi, 96) && Last - First + 1 >= MulDiv(36 - 11, Dpi, 96),
               "At the top of the page the Earzu thumb is drawn from %ld to %ld instead of the spec's pill inside a 5.5 "
               "pixel clear border from the top of the bar, no arrow above it and at least 36 pixels with its border\n",
               First, Last);
            Want = GetGValue(InkBack) * (255 - 0x73) / 255;
            ok(Ink != CLR_INVALID && labs((LONG)GetGValue(Ink) - Want) <= 12,
               "The Earzu thumb is 0x%06lx over the page 0x%06lx instead of one coat of the spec's #00000073\n", Ink,
               InkBack);
        }
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    ok(ChooseSettingsTheme(L"LiberNT") == 0, "The LiberNT theme could not be chosen back\n");
}
