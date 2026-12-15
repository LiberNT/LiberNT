/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for GetSystemMetrics
 * PROGRAMMERS:     Timo Kreuzer
 */

#include "precomp.h"

void Test_GetSystemMetrics()
{
    INT ret;
    HDC hDC;
    BOOL BoolVal;
    UINT UintVal;
    RECT rect;

    SetLastError(0);
    hDC = GetDC(0);

    ret = GetSystemMetrics(0);
    ok(ret > 0, "ret = %d\n", ret);

    ret = GetSystemMetrics(64);
    ok(ret == 0, "ret = %d\n", ret);
    ret = GetSystemMetrics(65);
    ok(ret == 0, "ret = %d\n", ret);
    ret = GetSystemMetrics(66);
    ok(ret == 0, "ret = %d\n", ret);


    ret = GetSystemMetrics(SM_CXSCREEN);
    ok(ret == GetDeviceCaps(hDC, HORZRES), "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYSCREEN);
    ok(ret == GetDeviceCaps(hDC, VERTRES), "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXVSCROLL);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYHSCROLL);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYCAPTION);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXBORDER);
    SystemParametersInfoW(SPI_GETFOCUSBORDERWIDTH, 0, &UintVal, 0);
    ok(ret == UintVal, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYBORDER);
    SystemParametersInfoW(SPI_GETFOCUSBORDERHEIGHT, 0, &UintVal, 0);
    ok(ret == UintVal, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXDLGFRAME);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYDLGFRAME);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYVTHUMB);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXHTHUMB);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXICON);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYICON);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXCURSOR);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYCURSOR);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMENU);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &rect, 0);
    ret = GetSystemMetrics(SM_CXFULLSCREEN);
    ok(ret == rect.right, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYFULLSCREEN);
    ok(ret == rect.bottom - rect.top - GetSystemMetrics(SM_CYCAPTION), "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYKANJIWINDOW);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_MOUSEPRESENT);
    ok(ret == 1, "ret = %d", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYVSCROLL);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXHSCROLL);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_DEBUG);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_SWAPBUTTON);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_RESERVED1);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_RESERVED2);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_RESERVED3);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_RESERVED4);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMIN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMIN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXFRAME);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYFRAME);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMINTRACK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMINTRACK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXDOUBLECLK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYDOUBLECLK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXICONSPACING);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYICONSPACING);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_MENUDROPALIGNMENT);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_PENWINDOWS);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_DBCSENABLED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CMOUSEBUTTONS);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

#if(WINVER >= 0x0400)
    ret = GetSystemMetrics(SM_SECURE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXEDGE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYEDGE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMINSPACING);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMINSPACING);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXSMICON);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYSMICON);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYSMCAPTION);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXSMSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYSMSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMENUSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMENUSIZE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_ARRANGE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMINIMIZED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMINIMIZED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMAXTRACK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMAXTRACK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMAXIMIZED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMAXIMIZED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_NETWORK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CLEANBOOT);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXDRAG);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYDRAG);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_SHOWSOUNDS);
    SystemParametersInfoW(SPI_GETSHOWSOUNDS, 0, &BoolVal, 0);
    ok(ret == BoolVal, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXMENUCHECK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYMENUCHECK);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_SLOWMACHINE);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_MIDEASTENABLED);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

#if (WINVER >= 0x0500) || (_WIN32_WINNT >= 0x0400)
    ret = GetSystemMetrics(SM_MOUSEWHEELPRESENT);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

#if(WINVER >= 0x0500)
    ret = GetSystemMetrics(SM_XVIRTUALSCREEN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_YVIRTUALSCREEN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXVIRTUALSCREEN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYVIRTUALSCREEN);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CMONITORS);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_SAMEDISPLAYFORMAT);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

#if(_WIN32_WINNT >= 0x0500)
    ret = GetSystemMetrics(SM_IMMENABLED);
    ok(ret == 0 || ret == 1, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

#if(_WIN32_WINNT >= 0x0501)
    ret = GetSystemMetrics(SM_CXFOCUSBORDER);
    SystemParametersInfoW(SPI_GETFOCUSBORDERWIDTH, 0, &UintVal, 0);
    ok(ret == UintVal, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CYFOCUSBORDER);
    SystemParametersInfoW(SPI_GETFOCUSBORDERHEIGHT, 0, &UintVal, 0);
    ok(ret == UintVal, "ret = %d\n", ret);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_TABLETPC);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_MEDIACENTER);
//    TEST(ret == 0);
    /* Windows 11 leaves ERROR_FILE_NOT_FOUND here, and the documentation gives the last error no meaning */
    SetLastError(0);

    ret = GetSystemMetrics(SM_STARTER);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_SERVERR2);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

#if(_WIN32_WINNT >= 0x0600)
    ret = GetSystemMetrics(SM_MOUSEHORIZONTALWHEELPRESENT);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());

    ret = GetSystemMetrics(SM_CXPADDEDBORDER);
//    TEST(ret == 0);
    ok(GetLastError() == 0, "GetLastError() = %ld\n", GetLastError());
#endif

}

static
VOID
CheckFullScreenMetrics(
    _In_ PCSTR Tag)
{
    RECT Work = { 0 };
    BOOL Known = SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);

    ok(Known, "%s: the work area is unknown, error %lu\n", Tag, GetLastError());
    if (!Known)
        return;
    ok(GetSystemMetrics(SM_CXFULLSCREEN) == Work.right - Work.left, "%s: SM_CXFULLSCREEN is %d in a work area %ld wide\n",
       Tag, GetSystemMetrics(SM_CXFULLSCREEN), Work.right - Work.left);
}

static
VOID
TestModeChange(VOID)
{
    DEVMODEW Current = { 0 }, Mode = { 0 };
    LONG Result;
    BOOL Known;
    DWORD i;

    Current.dmSize = Mode.dmSize = sizeof(DEVMODEW);
    Known = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current);
    ok(Known, "The current mode is unknown\n");
    if (!Known)
        return;
    for (i = 0; EnumDisplaySettingsW(NULL, i, &Mode); i++)
    {
        if (Mode.dmBitsPerPel == Current.dmBitsPerPel && Mode.dmPelsWidth < Current.dmPelsWidth &&
            Mode.dmPelsHeight <= Current.dmPelsHeight)
            break;
        Mode.dmPelsWidth = 0;
    }
    if (!Mode.dmPelsWidth)
    {
        skip("The display has no narrower mode\n");
        return;
    }
    Result = ChangeDisplaySettingsW(&Mode, CDS_FULLSCREEN);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Changing to %lux%lu returned %ld\n", Mode.dmPelsWidth, Mode.dmPelsHeight, Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return;
    CheckFullScreenMetrics("Narrower mode");
    Result = ChangeDisplaySettingsW(&Current, 0);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Restoring the mode returned %ld\n", Result);
    CheckFullScreenMetrics("Restored mode");
}

START_TEST(GetSystemMetrics)
{
    Test_GetSystemMetrics();

    TestModeChange();
}
