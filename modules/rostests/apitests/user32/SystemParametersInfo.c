/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for SystemParametersInfo function family
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include "precomp.h"
#include <winreg.h>
#include <winnls.h>

static HWND hWnd1, hWnd2;

static BOOL g_bReadyForDisplayChange = FALSE;
static HANDLE g_hSemDisplayChange;

/* FIXME: test for HWND_TOP, etc...*/
static int get_iwnd(HWND hWnd)
{
    if(hWnd == hWnd1) return 1;
    else if(hWnd == hWnd2) return 2;
    else return 0;
}

LRESULT CALLBACK SysParamsTestProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    int iwnd = get_iwnd(hWnd);

    if(message > WM_USER || !iwnd || IsDWmMsg(message) || IseKeyMsg(message))
        return DefWindowProc(hWnd, message, wParam, lParam);

    switch(message)
    {
    case WM_GETICON :
    case WM_SETICON:
        break;
    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
        {
            WINDOWPOS* pwp = (WINDOWPOS*)lParam;
            ok(wParam==0,"expected wParam=0\n");
            RECORD_MESSAGE(iwnd, message, SENT, get_iwnd(pwp->hwndInsertAfter), pwp->flags);
            break;
        }
    case WM_DISPLAYCHANGE:
        if (g_bReadyForDisplayChange)
        {
            g_bReadyForDisplayChange = FALSE;
            ReleaseSemaphore(g_hSemDisplayChange, 1, 0);
        }
        break;
    default:
        RECORD_MESSAGE(iwnd, message, SENT, 0,0);
    }
    return DefWindowProc(hWnd, message, wParam, lParam);
}

static void FlushMessages()
{
    MSG msg;

    while (PeekMessage( &msg, 0, 0, 0, PM_REMOVE ))
    {
        int iwnd = get_iwnd(msg.hwnd);
        if(!(msg.message > WM_USER || !iwnd || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(iwnd, msg.message, POST,0,0);
        DispatchMessageA( &msg );
    }
}

static MSG_ENTRY NcMetricsChange_chain[]={
    {2,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {2,WM_GETMINMAXINFO},
    {2,WM_NCCALCSIZE},
    {2,WM_WINDOWPOSCHANGED, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_NOSIZE},
    {1,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {1,WM_GETMINMAXINFO},
    {1,WM_NCCALCSIZE},
    {1,WM_WINDOWPOSCHANGED, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_NOSIZE},
    {0,0}};

static MSG_ENTRY NcMetricsChange1_chain[]={
    {2,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {2,WM_GETMINMAXINFO},
    {2,WM_NCCALCSIZE},
    {2,WM_WINDOWPOSCHANGED, SENT, 0,  SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_NOSIZE},
    {1,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {1,WM_GETMINMAXINFO},
    {1,WM_NCCALCSIZE},
    {1,WM_WINDOWPOSCHANGED, SENT, 0,  SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE | SWP_NOCLIENTMOVE | SWP_NOSIZE},
    {2,WM_SETTINGCHANGE},
    {1,WM_SETTINGCHANGE},
    {0,0}};

static MSG_ENTRY CaptionHeight_chain[]={
    {2,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {2,WM_GETMINMAXINFO},
    {2,WM_NCCALCSIZE},
    {2,WM_WINDOWPOSCHANGED, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE},
    {2,WM_MOVE},
    {1,WM_WINDOWPOSCHANGING, SENT, 0, SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW},
    {1,WM_GETMINMAXINFO},
    {1,WM_NCCALCSIZE},
    {1,WM_WINDOWPOSCHANGED, SENT, 0,  SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOMOVE|SWP_NOZORDER|SWP_NOREDRAW | SWP_NOCLIENTSIZE},
    {1,WM_MOVE},
    {0,0}};

static void Test_NonClientMetrics()
{
    NONCLIENTMETRICS NonClientMetrics;
    HRESULT (WINAPI *pDwmIsCompositionEnabled)(BOOL *);
    BOOL Composition = FALSE;

    /* WARNING: this test requires themes and dwm to be disabled */
    pDwmIsCompositionEnabled = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmIsCompositionEnabled");
    if (pDwmIsCompositionEnabled && SUCCEEDED(pDwmIsCompositionEnabled(&Composition)) && Composition)
    {
        skip("Non-client metrics message chains require DWM composition to be disabled\n");
        return;
    }

    SetCursorPos(0,0);

    /* Retrieve th non client metrics */
    NonClientMetrics.cbSize = sizeof(NONCLIENTMETRICS);
    SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), &NonClientMetrics, 0);
    FlushMessages();
    COMPARE_CACHE(empty_chain);

    /* Set the non client metric without making any change */
    SystemParametersInfo(SPI_SETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), &NonClientMetrics, 0);
    FlushMessages();
    COMPARE_CACHE(NcMetricsChange_chain);

    /* Set the same metrics again with the SPIF_SENDCHANGE param */
    SystemParametersInfo(SPI_SETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), &NonClientMetrics, SPIF_SENDCHANGE|SPIF_UPDATEINIFILE );
    FlushMessages();
    COMPARE_CACHE(NcMetricsChange1_chain);

    /* Slightly change the caption height */
    NonClientMetrics.iCaptionHeight += 1;
    SystemParametersInfo(SPI_SETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), &NonClientMetrics, 0);
    FlushMessages();
    COMPARE_CACHE(CaptionHeight_chain);

    /* Restore the original caption height */
    NonClientMetrics.iCaptionHeight -= 1;
    SystemParametersInfo(SPI_SETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICS), &NonClientMetrics, 0);
    FlushMessages();
    COMPARE_CACHE(CaptionHeight_chain);
}

static void Test_MouseSpeed()
{
    ULONG ulMouseSpeed, temp;
    BOOL ret;

    ret = SystemParametersInfo(SPI_GETMOUSESPEED, 0, &ulMouseSpeed, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(ulMouseSpeed >= 1 && ulMouseSpeed <=20, "Wrong mouse speed (%d)\n", (int)ulMouseSpeed);

    temp = 1;
    ret = SystemParametersInfo(SPI_SETMOUSESPEED, 0, UlongToPtr(temp), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    ok(ret, "SystemParametersInfo failed\n");
    ret = SystemParametersInfo(SPI_GETMOUSESPEED, 0, &temp, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(temp == 1, "SPI_GETMOUSESPEED did not get value set by SPI_SETMOUSESPEED (%d instead of 1)\n", (int)temp);

    temp = 20;
    ret = SystemParametersInfo(SPI_SETMOUSESPEED, 0, UlongToPtr(temp), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    ok(ret, "SystemParametersInfo failed\n");
    ret = SystemParametersInfo(SPI_GETMOUSESPEED, 0, &temp, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(temp == 20, "SPI_GETMOUSESPEED did not get value set by SPI_SETMOUSESPEED (%d instead of 20)\n", (int)temp);

    temp = 21;
    ret = SystemParametersInfo(SPI_SETMOUSESPEED, 0, UlongToPtr(temp), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    ok(!ret, "expected SystemParametersInfo to fail\n");
    ret = SystemParametersInfo(SPI_GETMOUSESPEED, 0, &temp, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(temp == 20, "SPI_GETMOUSESPEED got unexpected value (%d instead of 20)\n", (int)temp);

    temp = 0;
    ret = SystemParametersInfo(SPI_SETMOUSESPEED, 0, UlongToPtr(temp), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    ok(!ret, "expected SystemParametersInfo to fail\n");
    ret = SystemParametersInfo(SPI_GETMOUSESPEED, 0, &temp, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(temp == 20, "SPI_GETMOUSESPEED got unexpected value (%d instead of 20)\n", (int)temp);

    ret = SystemParametersInfo(SPI_SETMOUSESPEED, 0, UlongToPtr(ulMouseSpeed), SPIF_SENDCHANGE | SPIF_UPDATEINIFILE);
    ok(ret, "SystemParametersInfo failed\n");
}

static void Test_GradientCaptions(void)
{
    BOOL ret;
    LONG lResult;
    DWORD dwResult;
    BOOL bGradientCaptions, bModeFound;
    DEVMODEW OldDevMode, NewDevMode;
    INT iMode;

    ret = SystemParametersInfo(SPI_GETGRADIENTCAPTIONS, 0, &bGradientCaptions, 0);
    ok(ret, "SystemParametersInfo failed\n");
    if (bGradientCaptions == FALSE)
    {
        skip("GRADIENTCAPTIONS value has changed from its original state\n");
        return;
    }

    /* Try to find a graphics mode with 16 or 256 colors */
    iMode = 0;
    bModeFound = FALSE;
    while (EnumDisplaySettingsW(NULL, iMode, &NewDevMode))
    {
        if ((NewDevMode.dmBitsPerPel == 4) ||
            (NewDevMode.dmBitsPerPel == 8))
        {
            bModeFound = TRUE;
            break;
        }

        ++iMode;
    }
    if (!bModeFound)
    {
        skip("4bpp/8bpp graphics mode is not supported\n");
        return;
    }

    /* Save the current graphics mode */
    ret = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &OldDevMode);
    ok(ret, "EnumDisplaySettingsW failed\n");

    g_hSemDisplayChange = CreateSemaphoreW(NULL, 0, 1, NULL);

    /* Switch to the new graphics mode */
    g_bReadyForDisplayChange = TRUE;
    lResult = ChangeDisplaySettingsExW(NULL, &NewDevMode, NULL, 0, NULL);
    if (lResult == DISP_CHANGE_SUCCESSFUL)
    {
        dwResult = WaitForSingleObject(g_hSemDisplayChange, 10000);
        ok(dwResult == WAIT_OBJECT_0, "Waiting for the WM_DISPLAYCHANGE message timed out\n");
    }
    g_bReadyForDisplayChange = FALSE;
    ok(lResult == DISP_CHANGE_SUCCESSFUL, "ChangeDisplaySettingsExW returned %ld\n", lResult);

    /* SPI_GETGRADIENTCAPTIONS will now always return FALSE */
    ret = SystemParametersInfo(SPI_GETGRADIENTCAPTIONS, 0, &bGradientCaptions, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(bGradientCaptions == FALSE, "SPI_GETGRADIENTCAPTIONS got unexpected value (%d instead of 0)\n", bGradientCaptions);

    /* Enable gradient captions */
    bGradientCaptions = TRUE;
    SystemParametersInfo(SPI_SETGRADIENTCAPTIONS, 0, UlongToPtr(bGradientCaptions), 0);

    /* Still FALSE */
    ret = SystemParametersInfo(SPI_GETGRADIENTCAPTIONS, 0, &bGradientCaptions, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(bGradientCaptions == FALSE, "SPI_GETGRADIENTCAPTIONS got unexpected value (%d instead of 0)\n", bGradientCaptions);

    /* Restore the previous graphics mode */
    g_bReadyForDisplayChange = TRUE;
    lResult = ChangeDisplaySettingsExW(NULL, &OldDevMode, NULL, 0, NULL);
    if (lResult == DISP_CHANGE_SUCCESSFUL)
    {
        dwResult = WaitForSingleObject(g_hSemDisplayChange, 10000);
        ok(dwResult == WAIT_OBJECT_0, "Waiting for the WM_DISPLAYCHANGE message timed out\n");
    }
    g_bReadyForDisplayChange = FALSE;
    ok(lResult == DISP_CHANGE_SUCCESSFUL, "ChangeDisplaySettingsExW returned %ld\n", lResult);

    /* The original value should be restored */
    ret = SystemParametersInfo(SPI_GETGRADIENTCAPTIONS, 0, &bGradientCaptions, 0);
    ok(ret, "SystemParametersInfo failed\n");
    ok(bGradientCaptions == TRUE, "SPI_GETGRADIENTCAPTIONS got unexpected value (%d instead of 1)\n", bGradientCaptions);

    CloseHandle(g_hSemDisplayChange);
}

static void test_modern_queries(void)
{
    DWORD timeout = 0xdeadbeef, original, size = 0;
    BOOL ret;
    ret = SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, &original, 0);
    ok(ret, "SPI_GETCARETTIMEOUT failed: %lu\n", GetLastError());
    if (ret)
    {
        ret = SystemParametersInfoW(SPI_SETCARETTIMEOUT, 0, (void *)(ULONG_PTR)7500, 0);
        ok(ret, "SPI_SETCARETTIMEOUT failed: %lu\n", GetLastError());
        if (ret)
        {
            ret = SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, &timeout, 0);
            ok(ret && timeout == 7500, "caret timeout: %lu (success %d)\n", timeout, ret);
            ret = SystemParametersInfoW(SPI_SETCARETTIMEOUT, 0, (void *)(ULONG_PTR)original, 0);
            ok(ret, "failed to restore caret timeout\n");
        }
    }
    ret = SystemParametersInfoW(0x2028, 0, &size, 0);
    ok(ret && size > 0 && size <= 1024, "cursor size: %lu (success %d)\n", size, ret);
    ret = SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0, NULL, 0);
    ok(!ret, "NULL timeout output accepted\n");
    ret = SystemParametersInfoW(0x2028, 0, NULL, 0);
    ok(!ret, "NULL cursor-size output accepted\n");
}

static void Test_NonClientMetricsSize(void)
{
    NONCLIENTMETRICSA Full, Legacy;
    BOOL ret;

    ZeroMemory(&Full, sizeof(Full));
    Full.cbSize = sizeof(Full);
    ret = SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, 0, &Full, 0);
    ok(ret, "SPI_GETNONCLIENTMETRICS (%u) failed, error %lu\n", Full.cbSize, GetLastError());

    FillMemory(&Legacy, sizeof(Legacy), 0xcc);
    Legacy.cbSize = FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth);
    ret = SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, 0, &Legacy, 0);
    ok(ret, "SPI_GETNONCLIENTMETRICS (%u) failed, error %lu\n", Legacy.cbSize, GetLastError());
    ok(Legacy.cbSize == FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth), "cbSize %u\n", Legacy.cbSize);
    ok(Legacy.iPaddedBorderWidth == (int)0xcccccccc, "iPaddedBorderWidth written: %d\n", Legacy.iPaddedBorderWidth);
    ok(Legacy.iBorderWidth == Full.iBorderWidth, "iBorderWidth %d, expected %d\n", Legacy.iBorderWidth, Full.iBorderWidth);
    ok(Legacy.iCaptionHeight == Full.iCaptionHeight, "iCaptionHeight %d, expected %d\n", Legacy.iCaptionHeight, Full.iCaptionHeight);
    ok(Legacy.iMenuHeight == Full.iMenuHeight, "iMenuHeight %d, expected %d\n", Legacy.iMenuHeight, Full.iMenuHeight);
    ok(Legacy.lfMessageFont.lfHeight == Full.lfMessageFont.lfHeight, "lfMessageFont.lfHeight %ld, expected %ld\n",
       Legacy.lfMessageFont.lfHeight, Full.lfMessageFont.lfHeight);
    ok(!lstrcmpA(Legacy.lfMessageFont.lfFaceName, Full.lfMessageFont.lfFaceName), "lfMessageFont face '%s', expected '%s'\n",
       Legacy.lfMessageFont.lfFaceName, Full.lfMessageFont.lfFaceName);
    ok(!lstrcmpA(Legacy.lfStatusFont.lfFaceName, Full.lfStatusFont.lfFaceName), "lfStatusFont face '%s', expected '%s'\n",
       Legacy.lfStatusFont.lfFaceName, Full.lfStatusFont.lfFaceName);

    Legacy.cbSize = FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth) - 1;
    ret = SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, 0, &Legacy, 0);
    ok(!ret, "SPI_GETNONCLIENTMETRICS (%u) succeeded\n", Legacy.cbSize);

    Legacy.cbSize = FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth) + 1;
    ret = SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, 0, &Legacy, 0);
    ok(!ret, "SPI_GETNONCLIENTMETRICS (%u) succeeded\n", Legacy.cbSize);
}

static BOOL ReadUserPreferencesMask(BYTE *Mask, DWORD *Size)
{
    HKEY Key;
    DWORD Type = 0;
    LONG Error;

    *Size = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    *Size = 16;
    Error = RegQueryValueExW(Key, L"UserPreferencesMask", NULL, &Type, Mask, Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && Type == REG_BINARY;
}

static void Test_MenuAnimationDefault(void)
{
    BOOL Animation = 7, Fade = 7;

    ok(SystemParametersInfoW(SPI_GETMENUANIMATION, 0, &Animation, 0), "SPI_GETMENUANIMATION failed: %lu\n",
       GetLastError());
    ok(SystemParametersInfoW(SPI_GETMENUFADE, 0, &Fade, 0), "SPI_GETMENUFADE failed: %lu\n", GetLastError());
    ok(Animation == TRUE, "menu animation is %d by default\n", Animation);
    ok(Fade == TRUE, "menu fade is %d by default\n", Fade);
}

static void Test_ClientAreaAnimation(void)
{
    BYTE Mask[16] = { 0 }, Previous[16] = { 0 };
    BOOL Value, Saved, Effects, MenuAnimation;
    DWORD Size, PreviousSize;
    BOOL ret;

    Value = 7;
    ret = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Value, 0);
    ok(ret, "SPI_GETCLIENTAREAANIMATION failed: %lu\n", GetLastError());
    ok(Value == TRUE, "client area animation is %d by default\n", Value);
    Saved = Value;
    SystemParametersInfoW(SPI_GETMENUANIMATION, 0, &MenuAnimation, 0);
    SystemParametersInfoW(SPI_GETUIEFFECTS, 0, &Effects, 0);

    ret = SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)FALSE, SPIF_UPDATEINIFILE);
    ok(ret, "SPI_SETCLIENTAREAANIMATION(FALSE) failed: %lu\n", GetLastError());
    Value = 7;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Value, 0);
    ok(Value == FALSE, "client area animation is %d after clearing it\n", Value);
    ret = ReadUserPreferencesMask(Previous, &PreviousSize);
    ok(ret, "UserPreferencesMask not stored\n");
    ok(PreviousSize == 8, "UserPreferencesMask is %lu bytes\n", PreviousSize);
    ok(ret && PreviousSize == 8 && !(Previous[4] & 0x02), "stored client area animation bit is set: %02x\n", Previous[4]);
    ok(ret && !!(Previous[0] & 0x02) == !!MenuAnimation, "stored menu animation bit %02x, expected %d\n", Previous[0], MenuAnimation);
    ok(ret && !!(Previous[3] & 0x80) == !!Effects, "stored UI effects bit %02x, expected %d\n", Previous[3], Effects);

    ret = SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)TRUE, SPIF_UPDATEINIFILE);
    ok(ret, "SPI_SETCLIENTAREAANIMATION(TRUE) failed: %lu\n", GetLastError());
    Value = 7;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Value, 0);
    ok(Value == TRUE, "client area animation is %d after setting it\n", Value);
    ret = ReadUserPreferencesMask(Mask, &Size);
    ok(ret && Size == 8, "UserPreferencesMask read %d, %lu bytes\n", ret, Size);
    ok(ret && Size == 8 && (Mask[4] & 0x02), "stored client area animation bit is clear: %02x\n", Mask[4]);
    ok(ret && Size == PreviousSize && Mask[4] == (Previous[4] | 0x02) && !memcmp(Mask, Previous, 4) &&
       !memcmp(Mask + 5, Previous + 5, 3), "other stored preferences changed\n");

    ret = SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)FALSE, 0);
    ok(ret, "SPI_SETCLIENTAREAANIMATION(FALSE) failed: %lu\n", GetLastError());
    ret = SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)5, 0);
    ok(ret, "SPI_SETCLIENTAREAANIMATION(5) failed: %lu\n", GetLastError());
    Value = 7;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Value, 0);
    ok(Value == TRUE, "client area animation is %d after setting 5\n", Value);
    ret = ReadUserPreferencesMask(Mask, &Size);
    ok(ret && Size == 8 && (Mask[4] & 0x02), "a change without SPIF_UPDATEINIFILE reached the registry: %02x\n", Mask[4]);

    ret = SystemParametersInfoW(SPI_SETUIEFFECTS, 0, (PVOID)FALSE, 0);
    ok(ret, "SPI_SETUIEFFECTS(FALSE) failed: %lu\n", GetLastError());
    Value = 7;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Value, 0);
    ok(Value == TRUE, "client area animation is %d with UI effects off\n", Value);
    SystemParametersInfoW(SPI_SETUIEFFECTS, 0, (PVOID)(ULONG_PTR)Effects, 0);

    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Saved, SPIF_UPDATEINIFILE);
}

START_TEST(SystemParametersInfo)
{
    test_modern_queries();
    Test_NonClientMetricsSize();
    Test_MenuAnimationDefault();
    Test_ClientAreaAnimation();

    RegisterSimpleClass(SysParamsTestProc, L"sysparamstest");
    hWnd1 = CreateWindowW(L"sysparamstest", L"sysparamstest", WS_OVERLAPPEDWINDOW,
                        20, 20, 300, 300, NULL, NULL, 0, NULL);

    hWnd2 = CreateWindowW(L"sysparamstest", L"sysparamstest", WS_OVERLAPPEDWINDOW,
                         200, 200, 300, 300, NULL, NULL, 0, NULL);

    Test_NonClientMetrics();
    Test_MouseSpeed();
    Test_GradientCaptions();

    DestroyWindow(hWnd1);
    DestroyWindow(hWnd2);
    UnregisterClassW(L"sysparamstest", 0);
}

typedef struct
{
    HIGHCONTRASTW Wide;
    HIGHCONTRASTA Ansi;
} CONTRAST_SCHEMES;

static DWORD WINAPI
QueryContrastSchemes(void *Parameter)
{
    CONTRAST_SCHEMES *Schemes = Parameter;

    Schemes->Wide.cbSize = sizeof(Schemes->Wide);
    Schemes->Ansi.cbSize = sizeof(Schemes->Ansi);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Schemes->Wide), &Schemes->Wide, 0) &&
           SystemParametersInfoA(SPI_GETHIGHCONTRAST, sizeof(Schemes->Ansi), &Schemes->Ansi, 0);
}

START_TEST(HighContrastScheme)
{
    static CONTRAST_SCHEMES Other;
    CONTRAST_SCHEMES First = {0}, Again = {0};
    CHAR Name[MAX_PATH * 4];
    DWORD Result = 0;
    HANDLE Thread;

    ok(QueryContrastSchemes(&First), "Initial contrast queries failed\n");
    ok(First.Wide.lpszDefaultScheme && First.Ansi.lpszDefaultScheme, "Missing scheme name\n");
    if (!First.Wide.lpszDefaultScheme || !First.Ansi.lpszDefaultScheme)
        return;
    ok(WideCharToMultiByte(CP_ACP, 0, First.Wide.lpszDefaultScheme, -1, Name, sizeof(Name), NULL, NULL) &&
       !strcmp(Name, First.Ansi.lpszDefaultScheme), "ANSI and Unicode scheme names differ\n");
    ok(First.Wide.dwFlags == First.Ansi.dwFlags, "ANSI and Unicode flags differ\n");

    ok(QueryContrastSchemes(&Again), "Repeated contrast queries failed\n");
    ok(First.Wide.lpszDefaultScheme == Again.Wide.lpszDefaultScheme, "New Unicode buffer on repeat\n");
    ok(First.Ansi.lpszDefaultScheme == Again.Ansi.lpszDefaultScheme, "New ANSI buffer on repeat\n");

    Thread = CreateThread(NULL, 0, QueryContrastSchemes, &Other, 0, NULL);
    ok(Thread != NULL, "Cannot start contrast query thread\n");
    if (!Thread)
        return;
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    ok(Result == TRUE, "Worker contrast queries failed\n");
    if (Result != TRUE)
        return;
    ok(First.Wide.lpszDefaultScheme == Other.Wide.lpszDefaultScheme, "Unicode buffer is thread-local\n");
    ok(First.Ansi.lpszDefaultScheme == Other.Ansi.lpszDefaultScheme, "ANSI buffer is thread-local\n");
}
