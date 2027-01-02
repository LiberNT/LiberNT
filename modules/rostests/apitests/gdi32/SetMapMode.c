/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for SetMapMode
 * PROGRAMMERS:     Timo Kreuzer
 *                  Katayama Hirofumi MZ
 */

#include "precomp.h"

void Test_SetMapMode()
{
    HDC hDC;
    SIZE WindowExt, ViewportExt;
    ULONG ulMapMode;
    POINT pt;

    hDC = CreateCompatibleDC(NULL);
    ok(hDC != 0, "CreateCompatibleDC failed, skipping tests.\n");
    if (!hDC) return;

    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);

    ulMapMode = SetMapMode(hDC, MM_ISOTROPIC);
    ok_long(ulMapMode, MM_TEXT);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);

    SetLastError(0);
    ulMapMode = SetMapMode(hDC, 0);
    ok_err(0);
    ok_long(ulMapMode, 0);

    /* Go through all valid values */
    ulMapMode = SetMapMode(hDC, 1);
    ok_long(ulMapMode, MM_ISOTROPIC);
    ulMapMode = SetMapMode(hDC, 2);
    ok_long(ulMapMode, 1);
    ulMapMode = SetMapMode(hDC, 3);
    ok_long(ulMapMode, 2);
    ulMapMode = SetMapMode(hDC, 4);
    ok_long(ulMapMode, 3);
    ulMapMode = SetMapMode(hDC, 5);
    ok_long(ulMapMode, 4);
    ulMapMode = SetMapMode(hDC, 6);
    ok_long(ulMapMode, 5);
    ulMapMode = SetMapMode(hDC, 7);
    ok_long(ulMapMode, 6);
    ulMapMode = SetMapMode(hDC, 8);
    ok_long(ulMapMode, 7);

    /* Test invalid value */
    ulMapMode = SetMapMode(hDC, 9);
    ok_long(ulMapMode, 0);
    ulMapMode = SetMapMode(hDC, 10);
    ok_long(ulMapMode, 0);

    ok_err(0);

    /* Test NULL DC */
    ulMapMode = SetMapMode((HDC)0, 2);
    ok_long(ulMapMode, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    /* Test NULL DC and invalid mode */
    ulMapMode = SetMapMode((HDC)0, 10);
    ok_long(ulMapMode, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    /* Test invalid DC */
    ulMapMode = SetMapMode((HDC)0x12345, 2);
    ok_long(ulMapMode, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    /* Test invalid DC and invalid mode */
    ulMapMode = SetMapMode((HDC)0x12345, 10);
    ok_long(ulMapMode, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    DeleteDC(hDC);

    /* Test a deleted DC */
    ulMapMode = SetMapMode(hDC, 2);
    ok_long(ulMapMode, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    /* Test MM_TEXT */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_TEXT);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);
    DeleteDC(hDC);

    /* Test MM_ISOTROPIC */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_ISOTROPIC);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 3600);
    //ok_long(WindowExt.cy, 2700);
    //ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES) - 4);
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_ANISOTROPIC */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_ANISOTROPIC);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);

    /* set MM_ISOTROPIC first, the values will be kept */
    SetMapMode(hDC, MM_ISOTROPIC);
    SetMapMode(hDC, MM_ANISOTROPIC);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 3600);
    //ok_long(WindowExt.cy, 2700);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_LOMETRIC */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_LOMETRIC);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 3600);
    //ok_long(WindowExt.cy, 2700);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_HIMETRIC */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_HIMETRIC);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 36000);
    //ok_long(WindowExt.cy, 27000);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_LOENGLISH */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_LOENGLISH);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 1417);
    //ok_long(WindowExt.cy, 1063);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_HIENGLISH */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_HIENGLISH);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 14173);
    //ok_long(WindowExt.cy, 10630);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    /* Test MM_TWIPS */
    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_TWIPS);
    GetWindowExtEx(hDC, &WindowExt);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(WindowExt.cx, 20409);
    //ok_long(WindowExt.cy, 15307);
    ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES));
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    DeleteDC(hDC);

    //
    // Test mode and extents
    //
    hDC = CreateCompatibleDC(NULL);
    GetViewportExtEx(hDC, &ViewportExt);
    GetWindowExtEx(hDC, &WindowExt);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);

    SetMapMode(hDC, MM_ANISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    GetWindowExtEx(hDC, &WindowExt);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);
    SetWindowExtEx(hDC, 200, 200, NULL);
    SetViewportExtEx(hDC, 100, 100, NULL);

    SetMapMode(hDC, MM_ANISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    GetWindowExtEx(hDC, &WindowExt);
    ok_long(ViewportExt.cx, 100);
    ok_long(ViewportExt.cy, 100);
    ok_long(WindowExt.cx, 200);
    ok_long(WindowExt.cy, 200);

    SetMapMode(hDC, MM_ANISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(ViewportExt.cx, 100);
    ok_long(ViewportExt.cy, 100);
    ok_long(WindowExt.cx, 200);
    ok_long(WindowExt.cy, 200);

    SetMapMode(hDC, MM_ISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES) - 4);
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));
    SetWindowExtEx(hDC, 100, 100, NULL);
    SetViewportExtEx(hDC, 100, 100, NULL);

    SetMapMode(hDC, MM_ISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(ViewportExt.cx, 100);
    ok_long(ViewportExt.cy, 100);

    SetMapMode(hDC, MM_ANISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(ViewportExt.cx, 100);
    ok_long(ViewportExt.cy, 100);

    SetMapMode(hDC, MM_TEXT);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);

    SetMapMode(hDC, MM_ANISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);

    SetMapMode(hDC, MM_ISOTROPIC);
    GetViewportExtEx(hDC, &ViewportExt);
    //ok_long(ViewportExt.cx, GetDeviceCaps(GetDC(0), HORZRES) - 4);
    ok_long(ViewportExt.cy, -GetDeviceCaps(GetDC(0), VERTRES));

    SetMapMode(hDC, MM_TEXT);
    GetViewportExtEx(hDC, &ViewportExt);
    GetWindowExtEx(hDC, &WindowExt);
    ok_long(ViewportExt.cx, 1);
    ok_long(ViewportExt.cy, 1);
    ok_long(WindowExt.cx, 1);
    ok_long(WindowExt.cy, 1);
    DeleteDC(hDC);

    //
    // Test mode and GetCurrentPositionEx
    //
    hDC = CreateCompatibleDC(NULL);
    MoveToEx(hDC, 100, 100, NULL);
    SetMapMode(hDC, MM_ANISOTROPIC);
    GetCurrentPositionEx(hDC, &pt);
    ok_long(pt.x, 100);
    ok_long(pt.y, 100);
    SetMapMode(hDC, MM_TEXT);
    GetCurrentPositionEx(hDC, &pt);
    ok_long(pt.x, 100);
    ok_long(pt.y, 100);
    SetMapMode(hDC, MM_ISOTROPIC);
    GetCurrentPositionEx(hDC, &pt);
    ok_long(pt.x, 100);
    ok_long(pt.y, 100);
    DeleteDC(hDC);
}

typedef BOOL (WINAPI *PFN_SET_VIRTUAL_RESOLUTION)(HDC, DWORD, DWORD, DWORD, DWORD);

#define GUARD_TIME 60000

typedef struct _EXTENT_READER
{
    HANDLE Started;
    volatile LONG Stop;
    SIZE Modes[2];
    SIZE Wrong;
    ULONG ReadCount;
    ULONG FailedCount;
    ULONG WrongCount;
} EXTENT_READER;

static void Check_Extents(HDC hDC, const char *When, const char *Name)
{
    SIZE Extent = { 0, 0 };

    ok(SetMapMode(hDC, MM_LOMETRIC) != 0, "%s: SetMapMode failed on %s\n", When, Name);
    ok(GetViewportExtEx(hDC, &Extent), "%s: GetViewportExtEx failed on %s\n", When, Name);
    ok(Extent.cx == GetDeviceCaps(hDC, HORZRES) && Extent.cy == -GetDeviceCaps(hDC, VERTRES),
       "%s: %s maps millimetres to %ldx%ld pixels, the screen has %dx%d\n", When, Name, Extent.cx, -Extent.cy,
       GetDeviceCaps(hDC, HORZRES), GetDeviceCaps(hDC, VERTRES));
    ok(SetMapMode(hDC, MM_TEXT) == MM_LOMETRIC, "%s: the map mode of %s is not the one set\n", When, Name);
}

static void Check_ScreenExtents(const char *When, HDC hHeldDC)
{
    int Round;

    /* The second round gets the DC the first one gave back */
    for (Round = 0; Round < 2; Round++)
    {
        HDC hDC = GetDC(NULL);

        ok(hDC != NULL, "%s: GetDC failed\n", When);
        if (!hDC)
            return;
        Check_Extents(hDC, When, Round ? "a reused screen DC" : "a new screen DC");
        ReleaseDC(NULL, hDC);
    }
    Check_Extents(hHeldDC, When, "the held screen DC");
}

static void Test_VirtualResolution(void)
{
    PFN_SET_VIRTUAL_RESOLUTION pSetVirtualResolution =
        (PFN_SET_VIRTUAL_RESOLUTION)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SetVirtualResolution");
    SIZE Window = { 0, 0 }, Viewport = { 0, 0 };
    HDC hDC;

    if (!pSetVirtualResolution)
    {
        skip("No SetVirtualResolution\n");
        return;
    }
    hDC = GetDC(NULL);
    ok(hDC != NULL, "GetDC failed\n");
    if (!hDC)
        return;
    ok(pSetVirtualResolution(hDC, 4000, 1000, 400, 200), "A virtual resolution could not be set\n");
    ok(!pSetVirtualResolution(hDC, 4000, 0, 400, 200), "A virtual resolution without a height was accepted\n");
    ok(SetMapMode(hDC, MM_LOMETRIC) == MM_TEXT, "The screen DC does not start in MM_TEXT\n");
    GetWindowExtEx(hDC, &Window);
    GetViewportExtEx(hDC, &Viewport);
    ok(Window.cx == 4000 && Window.cy == 2000 && Viewport.cx == 4000 && Viewport.cy == -1000,
       "The virtual resolution gives the window %ldx%ld and the viewport %ldx%ld\n", Window.cx, Window.cy, Viewport.cx,
       Viewport.cy);
    SetMapMode(hDC, MM_TEXT);
    ok(pSetVirtualResolution(hDC, 0, 0, 0, 0), "The virtual resolution could not be cleared\n");
    Check_Extents(hDC, "Without the virtual resolution", "the screen DC");
    ReleaseDC(NULL, hDC);
}

static BOOL ReadScreenExtent(SIZE *Extent)
{
    HDC hDC = GetDC(NULL);
    BOOL Read;

    if (!hDC)
        return FALSE;
    Read = SetMapMode(hDC, MM_LOMETRIC) != 0 && GetViewportExtEx(hDC, Extent);
    return ReleaseDC(NULL, hDC) && Read;
}

static DWORD WINAPI ExtentReader(LPVOID Parameter)
{
    EXTENT_READER *Reader = Parameter;
    SIZE Extent;

    do
    {
        if (!ReadScreenExtent(&Extent))
        {
            Reader->FailedCount++;
        }
        else
        {
            Reader->ReadCount++;
            if ((Extent.cx != Reader->Modes[0].cx || Extent.cy != -Reader->Modes[0].cy) &&
                (Extent.cx != Reader->Modes[1].cx || Extent.cy != -Reader->Modes[1].cy))
            {
                Reader->Wrong = Extent;
                Reader->WrongCount++;
            }
        }
        SetEvent(Reader->Started);
    } while (!InterlockedCompareExchange(&Reader->Stop, 0, 0));
    return 0;
}

/* Returns whether the mode was changed */
static BOOL Change_Mode(DEVMODEW *From, DEVMODEW *To, const char *When)
{
    EXTENT_READER *Reader = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Reader));
    HANDLE Waits[2] = { NULL, NULL };
    DWORD Wait = WAIT_FAILED;
    LONG Result;

    ok(Reader != NULL, "%s: no memory for the reader\n", When);
    if (!Reader)
        return FALSE;
    Reader->Modes[0].cx = From->dmPelsWidth;
    Reader->Modes[0].cy = From->dmPelsHeight;
    Reader->Modes[1].cx = To->dmPelsWidth;
    Reader->Modes[1].cy = To->dmPelsHeight;
    Reader->Started = Waits[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Waits[0])
        Waits[1] = CreateThread(NULL, 0, ExtentReader, Reader, 0, NULL);
    ok(Waits[1] != NULL, "%s: the reader could not be started, error %lu\n", When, GetLastError());
    if (Waits[1])
    {
        Wait = WaitForMultipleObjects(2, Waits, FALSE, GUARD_TIME);
        ok(Wait == WAIT_OBJECT_0, "%s: the reader read nothing, wait %lu\n", When, Wait);
    }
    Result = ChangeDisplaySettingsW(To, CDS_FULLSCREEN);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: the mode change gave %ld\n", When, Result);
    if (Waits[1])
    {
        InterlockedExchange(&Reader->Stop, TRUE);
        Wait = WaitForSingleObject(Waits[1], GUARD_TIME);
        ok(Wait == WAIT_OBJECT_0, "%s: the reader did not end, wait %lu\n", When, Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            ok(Reader->FailedCount == 0 && Reader->ReadCount != 0, "%s: %lu of %lu reads failed\n", When,
               Reader->FailedCount, Reader->FailedCount + Reader->ReadCount);
            ok(Reader->WrongCount == 0, "%s: %lu reads during the change gave the size of neither mode, the last one %ldx%ld\n",
               When, Reader->WrongCount, Reader->Wrong.cx, -Reader->Wrong.cy);
        }
        CloseHandle(Waits[1]);
    }
    /* A reader that did not end still uses its event and its data */
    if (!Waits[1] || Wait == WAIT_OBJECT_0)
    {
        if (Waits[0])
            CloseHandle(Waits[0]);
        HeapFree(GetProcessHeap(), 0, Reader);
    }
    return Result == DISP_CHANGE_SUCCESSFUL;
}

static void Check_ScreenSize(const DEVMODEW *Mode)
{
    ok_int(GetSystemMetrics(SM_CXSCREEN), Mode->dmPelsWidth);
    ok_int(GetSystemMetrics(SM_CYSCREEN), Mode->dmPelsHeight);
}

static void Test_ScreenExtentsFollowMode(void)
{
    DEVMODEW Current = { .dmSize = sizeof(Current) }, Mode = { .dmSize = sizeof(Mode) };
    BOOL HaveCurrent = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current);
    HDC hHeldDC;
    DWORD Index;

    ok(HaveCurrent, "The current mode could not be read\n");
    if (!HaveCurrent)
        return;
    hHeldDC = GetDC(NULL);
    ok(hHeldDC != NULL, "GetDC failed\n");
    if (!hHeldDC)
        return;
    Check_ScreenExtents("Before the mode change", hHeldDC);
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++)
    {
        if (Mode.dmBitsPerPel == Current.dmBitsPerPel && Mode.dmPelsWidth != Current.dmPelsWidth &&
            Mode.dmPelsHeight != Current.dmPelsHeight && ChangeDisplaySettingsW(&Mode, CDS_TEST) == DISP_CHANGE_SUCCESSFUL)
            break;
        Mode.dmPelsWidth = 0;
    }
    if (Mode.dmPelsWidth == 0)
        skip("The display has no second mode\n");
    else if (Change_Mode(&Current, &Mode, "To the other mode"))
    {
        Check_ScreenSize(&Mode);
        Check_ScreenExtents("In the other mode", hHeldDC);
        if (Change_Mode(&Mode, &Current, "To the first mode"))
        {
            Check_ScreenSize(&Current);
            Check_ScreenExtents("Back in the first mode", hHeldDC);
        }
    }
    ReleaseDC(NULL, hHeldDC);
}

/* An isotropic extent shrinks to equal scales when the mapping is used, not when something else of the DC is read or set */
static void Test_IsotropicFit(void)
{
    typedef BOOL (WINAPI *SETVIRTUALRESOLUTION)(HDC, DWORD, DWORD, DWORD, DWORD);
    SETVIRTUALRESOLUTION pSetVirtualResolution;
    INT Width = GetDeviceCaps(GetDC(0), HORZRES), Height = GetDeviceCaps(GetDC(0), VERTRES);
    SIZE Extent;
    POINT Point;
    BOOL Fits;
    UINT Case;
    HDC hDC;

    pSetVirtualResolution = (SETVIRTUALRESOLUTION)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SetVirtualResolution");
    ok(pSetVirtualResolution != NULL, "SetVirtualResolution is not exported\n");
    if (pSetVirtualResolution == NULL)
        return;

    for (Case = 0; Case < 13; Case++)
    {
        hDC = CreateCompatibleDC(NULL);
        SetMapMode(hDC, MM_ISOTROPIC);
        /* Twice as tall as it is wide for the same number of pixels: the fitted height is half the height */
        ok(pSetVirtualResolution(hDC, 1000, 1000, 100, 200), "case %u: SetVirtualResolution failed\n", Case);
        Fits = FALSE;
        switch (Case)
        {
            case 0:
                GetViewportExtEx(hDC, &Extent);
                Fits = TRUE;
                break;
            case 1:
                Point.x = Point.y = 100;
                LPtoDP(hDC, &Point, 1);
                Fits = TRUE;
                break;
            case 2:
                SetMapMode(hDC, MM_ISOTROPIC);
                GetViewportExtEx(hDC, &Extent);
                Fits = TRUE;
                break;
            case 3:
                SaveDC(hDC);
                GetViewportExtEx(hDC, &Extent);
                RestoreDC(hDC, -1);
                GetViewportExtEx(hDC, &Extent);
                Fits = TRUE;
                break;
            case 4:
                break;
            case 5:
                GetMapMode(hDC);
                GetWindowExtEx(hDC, &Extent);
                break;
            case 6:
                SetBkColor(hDC, RGB(1, 2, 3));
                SetTextColor(hDC, RGB(1, 2, 3));
                SetBkMode(hDC, TRANSPARENT);
                break;
            case 7:
                SetViewportOrgEx(hDC, 5, 5, NULL);
                break;
            case 8:
                SaveDC(hDC);
                RestoreDC(hDC, -1);
                break;
            case 9:
                SetGraphicsMode(hDC, GM_ADVANCED);
                break;
            case 10:
                SelectObject(hDC, GetStockObject(SYSTEM_FONT));
                break;
            case 11:
                GetDeviceCaps(hDC, HORZRES);
                break;
            case 12:
                SetROP2(hDC, R2_NOT);
                SetTextAlign(hDC, TA_CENTER);
                break;
        }
        SetMapMode(hDC, MM_ANISOTROPIC);
        Extent.cx = Extent.cy = 0;
        ok(GetViewportExtEx(hDC, &Extent), "case %u: GetViewportExtEx failed\n", Case);
        ok(Extent.cx == Width, "case %u: the width is %ld, not %d\n", Case, Extent.cx, Width);
        if (Fits)
            ok(Extent.cy < -Height / 2 + 4 && Extent.cy > -Height / 2 - 4, "case %u: the height is %ld, not half of %d\n", Case, Extent.cy, -Height);
        else
            ok(Extent.cy == -Height, "case %u: the height is %ld, not %d\n", Case, Extent.cy, -Height);
        DeleteDC(hDC);
    }
}

START_TEST(SetMapMode)
{
    Test_SetMapMode();
    Test_VirtualResolution();
    Test_ScreenExtentsFollowMode();
    Test_IsotropicFit();
}
