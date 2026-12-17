/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          Window classes
 * FILE:             win32ss/user/ntuser/metric.c
 * PROGRAMER:        Casper S. Hornstrup (chorns@users.sourceforge.net)
 *                   Timo Kreuzer (timo.kreuzer@reactos.org)
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(UserSysparams);

#if DBG
static BOOL Setup = FALSE;
#endif

/* FUNCTIONS *****************************************************************/

BOOL FASTCALL UserIsDBCSEnabled(VOID)
{
    return NLS_MB_CODE_PAGE_TAG;
}

BOOL FASTCALL UserIsIMMEnabled(VOID)
{
    if (NLS_MB_CODE_PAGE_TAG)
        return TRUE;

    return !!RegGetSectionDWORD(L"IMM", L"LoadIMM", FALSE);
}

BOOL FASTCALL UserIsCTFIMEEnabled(VOID)
{
    if (RegGetSectionDWORD(L"IMM", L"DontLoadCTFIME", FALSE))
        return FALSE;

    return UserIsIMMEnabled();
}

static INT gaiSysMetVirtual[SM_CMETRICS];

static VOID
IntInitMetricValues(_Out_writes_(SM_CMETRICS) INT *piSysMet, _In_ ULONG Width, _In_ ULONG Height,
                    _In_ LONG VirtualX, _In_ LONG VirtualY, _In_ ULONG VirtualWidth, _In_ ULONG VirtualHeight,
                    _In_ ULONG Monitors, _In_ BOOL Virtual)
{
    PMONITOR pPrimary;
    UINT Dpi = Virtual ? USER_SYSTEM_DPI_DEFAULT : UserGetSystemDpi();
    INT ClassicBorder = gspv.bThemeActive ? 1 : max(1, UserScaleForDpi(1, Dpi));

#define V(Value) (Virtual ? UserDpiToLogical(Value) : (Value))
#define D(Value) UserScaleForDpi((Value), Dpi)
    /* Screen sizes */
    piSysMet[SM_CXSCREEN] = V(Width);
    piSysMet[SM_CYSCREEN] = V(Height);
    piSysMet[SM_XVIRTUALSCREEN] = Virtual ? UserDpiToLogical(VirtualX) : VirtualX;
    piSysMet[SM_YVIRTUALSCREEN] = Virtual ? UserDpiToLogical(VirtualY) : VirtualY;
    piSysMet[SM_CXVIRTUALSCREEN] = V(VirtualWidth);
    piSysMet[SM_CYVIRTUALSCREEN] = V(VirtualHeight);

    /* NC area sizes */
    piSysMet[SM_CYCAPTION] = V(gspv.ncm.iCaptionHeight) + 1;
    piSysMet[SM_CYSMCAPTION] = V(gspv.ncm.iSmCaptionHeight) + 1;
    piSysMet[SM_CYSIZE] = V(gspv.ncm.iCaptionHeight);              // 18;
    piSysMet[SM_CXSIZE] = max(SPI_CAPTION_BUTTON_WIDTH(piSysMet[SM_CYSIZE]), 8);
    piSysMet[SM_CXSMSIZE] = V(gspv.ncm.iSmCaptionWidth);   // 12; XP: piSysMet(SM_CYSMCAPTION) - 1
    piSysMet[SM_CYSMSIZE] = V(gspv.ncm.iSmCaptionHeight);  // 14;
    piSysMet[SM_CXBORDER] = ClassicBorder;
    piSysMet[SM_CYBORDER] = ClassicBorder;
    piSysMet[SM_CXFOCUSBORDER] = gspv.bThemeActive ? gspv.uiFocusBorderWidth : max(1, D((INT)gspv.uiFocusBorderWidth));
    piSysMet[SM_CYFOCUSBORDER] = gspv.bThemeActive ? gspv.uiFocusBorderHeight : max(1, D((INT)gspv.uiFocusBorderHeight));
    piSysMet[SM_CXDLGFRAME] = 3 * ClassicBorder;
    piSysMet[SM_CYDLGFRAME] = 3 * ClassicBorder;
    piSysMet[SM_CXEDGE] = 2 * ClassicBorder;
    piSysMet[SM_CYEDGE] = 2 * ClassicBorder;
    piSysMet[SM_CXFRAME] = piSysMet[SM_CXDLGFRAME] + V(gspv.ncm.iBorderWidth); // 4
    piSysMet[SM_CYFRAME] = piSysMet[SM_CYDLGFRAME] + V(gspv.ncm.iBorderWidth); // 4
    piSysMet[SM_CXPADDEDBORDER] = gspv.bThemeActive ? V(gspv.ncm.iPaddedBorderWidth) : 0;

    /* Window sizes */
    TRACE("ncm.iCaptionWidth=%d,GetSystemMetrics(SM_CYSIZE)=%d,GetSystemMetrics(SM_CXFRAME)=%d,avcwCaption=%d \n",
           V(gspv.ncm.iCaptionWidth), piSysMet[SM_CYSIZE],piSysMet[SM_CXFRAME], V(gspv.tmCaptionFont.tmAveCharWidth));

    piSysMet[SM_CXMIN] = 3 * max(V(gspv.ncm.iCaptionWidth), 8)
                         + piSysMet[SM_CYSIZE] + 4
                         + 4 * V(gspv.tmCaptionFont.tmAveCharWidth)
                         + 2 * (piSysMet[SM_CXFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    piSysMet[SM_CYMIN] = piSysMet[SM_CYCAPTION] + 2 * (piSysMet[SM_CYFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    pPrimary = UserGetPrimaryMonitor();
    if (pPrimary)
    {
        piSysMet[SM_CXMAXIMIZED] = V(pPrimary->rcWork.right) - V(pPrimary->rcWork.left)
                                   + 2 * (piSysMet[SM_CXFRAME] + piSysMet[SM_CXPADDEDBORDER]);
        piSysMet[SM_CYMAXIMIZED] = V(pPrimary->rcWork.bottom) - V(pPrimary->rcWork.top)
                                   + 2 * (piSysMet[SM_CYFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    }
    else
    {
        piSysMet[SM_CXMAXIMIZED] = piSysMet[SM_CXSCREEN] + 2 * (piSysMet[SM_CXFRAME] + piSysMet[SM_CXPADDEDBORDER]);
        piSysMet[SM_CYMAXIMIZED] = piSysMet[SM_CYSCREEN] + 2 * (piSysMet[SM_CYFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    }
    piSysMet[SM_CXFULLSCREEN] = piSysMet[SM_CXMAXIMIZED] - 2 * (piSysMet[SM_CXFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    piSysMet[SM_CYFULLSCREEN] = piSysMet[SM_CYMAXIMIZED] - piSysMet[SM_CYMIN];
    piSysMet[SM_CYKANJIWINDOW] = 0;
    piSysMet[SM_CXMINIMIZED] = V(gspv.mm.iWidth) + 6;
    piSysMet[SM_CYMINIMIZED] = piSysMet[SM_CYCAPTION] + 5;
    piSysMet[SM_CXMINSPACING] = piSysMet[SM_CXMINIMIZED] + V(gspv.mm.iHorzGap);
    piSysMet[SM_CYMINSPACING] = piSysMet[SM_CYMINIMIZED] + V(gspv.mm.iVertGap);
    piSysMet[SM_CXMAXTRACK] = piSysMet[SM_CXVIRTUALSCREEN] + 4
                              + 2 * (piSysMet[SM_CXFRAME] + piSysMet[SM_CXPADDEDBORDER]);
    piSysMet[SM_CYMAXTRACK] = piSysMet[SM_CYVIRTUALSCREEN] + 4
                              + 2 * (piSysMet[SM_CYFRAME] + piSysMet[SM_CXPADDEDBORDER]);

    /* Icon */
    piSysMet[SM_CXVSCROLL] = V(gspv.ncm.iScrollWidth);     // 16;
    piSysMet[SM_CYVTHUMB] = V(gspv.ncm.iScrollHeight);     // 16;
    piSysMet[SM_CYHSCROLL] = V(gspv.ncm.iScrollWidth);     // 16;
    piSysMet[SM_CXHTHUMB] = V(gspv.ncm.iScrollHeight);     // 16;
    piSysMet[SM_CYVSCROLL] = V(gspv.ncm.iScrollHeight);    // 16
    piSysMet[SM_CXHSCROLL] = V(gspv.ncm.iScrollHeight);    // 16;
    piSysMet[SM_CXICON] = D(32);
    piSysMet[SM_CYICON] = D(32);
    piSysMet[SM_CXSMICON] = D(16) & ~1;
    piSysMet[SM_CYSMICON] = D(16) & ~1;
    piSysMet[SM_CXICONSPACING] = V(gspv.im.iHorzSpacing);  // 64;
    piSysMet[SM_CYICONSPACING] = V(gspv.im.iVertSpacing);  // 64;
    piSysMet[SM_CXCURSOR] = D(32);
    if (piSysMet[SM_CXCURSOR] >= 96)
        piSysMet[SM_CXCURSOR] = 96;
    else if (piSysMet[SM_CXCURSOR] >= 64)
        piSysMet[SM_CXCURSOR] = 64;
    else if (piSysMet[SM_CXCURSOR] >= 48)
        piSysMet[SM_CXCURSOR] = 48;
    else
        piSysMet[SM_CXCURSOR] = 32;
    piSysMet[SM_CYCURSOR] = piSysMet[SM_CXCURSOR];
    piSysMet[SM_CXMINTRACK] = piSysMet[SM_CXMIN];       // 117
    piSysMet[SM_CYMINTRACK] = piSysMet[SM_CYMIN];       // 27
    piSysMet[SM_CXDRAG] = gspv.iDragWidth;
    piSysMet[SM_CYDRAG] = gspv.iDragHeight;
    piSysMet[SM_ARRANGE] = gspv.mm.iArrange;            // 8;

    /* Menu */
    piSysMet[SM_CYMENU] = V(gspv.ncm.iMenuHeight) + 1;
    piSysMet[SM_MENUDROPALIGNMENT] = gspv.bMenuDropAlign;
    piSysMet[SM_CXMENUCHECK] = ((1 + V(gspv.tmMenuFont.tmHeight) +
                                 V(gspv.tmMenuFont.tmExternalLeading)) & ~1) - 1; // 13;
    piSysMet[SM_CYMENUCHECK] = piSysMet[SM_CXMENUCHECK];
    piSysMet[SM_CXMENUSIZE] = V(gspv.ncm.iMenuWidth);      // 18;
    piSysMet[SM_CYMENUSIZE] = V(gspv.ncm.iMenuHeight);     // 18;

    /* Mouse */
    piSysMet[SM_MOUSEPRESENT] = 1;
    piSysMet[SM_MOUSEWHEELPRESENT] = 1;
    piSysMet[SM_CMOUSEBUTTONS] = 2;
    piSysMet[SM_SWAPBUTTON] = gspv.bMouseBtnSwap ? 1 : 0;
    piSysMet[SM_CXDOUBLECLK] = gspv.iDblClickWidth;
    piSysMet[SM_CYDOUBLECLK] = gspv.iDblClickHeight;
    piSysMet[SM_MOUSEHORIZONTALWHEELPRESENT] = 0;

    /* Version info */
    piSysMet[SM_TABLETPC] = 0;
    piSysMet[SM_MEDIACENTER] = 0;
    piSysMet[SM_STARTER] = 0;
    piSysMet[SM_SERVERR2] = 0;
    piSysMet[SM_PENWINDOWS] = 0;

    /* Other */
    piSysMet[SM_DEBUG] = 0;
    piSysMet[SM_NETWORK] = 3;
    piSysMet[SM_SLOWMACHINE] = 0;
    piSysMet[SM_SECURE] = 0;
    piSysMet[SM_DBCSENABLED] = NLS_MB_CODE_PAGE_TAG;
    piSysMet[SM_SHOWSOUNDS] = gspv.bShowSounds;
    piSysMet[SM_MIDEASTENABLED] = 0;
    piSysMet[SM_CMONITORS] = Monitors;
    piSysMet[SM_SAMEDISPLAYFORMAT] = 1;
    piSysMet[SM_IMMENABLED] = NLS_MB_CODE_PAGE_TAG;

    /* Reserved */
    piSysMet[SM_RESERVED1] = 0;
    piSysMet[SM_RESERVED2] = 0;
    piSysMet[SM_RESERVED3] = 0;
    piSysMet[SM_RESERVED4] = 0;
    piSysMet[64] = 0;
    piSysMet[65] = 0;
    piSysMet[66] = 0;
    piSysMet[90] = 0;
#undef D
#undef V
}

BOOL
NTAPI
InitMetrics(VOID)
{
    INT *piSysMet = gpsi->aiSysMet;
    ULONG Width, Height, VirtualWidth, VirtualHeight, Monitors = 1;
    LONG VirtualX = 0, VirtualY = 0;

    /* Note: used for the SM_CLEANBOOT metric */
    DWORD dwValue = 0;
    HKEY hKey = 0;

    /* Clean boot */
    piSysMet[SM_CLEANBOOT] = 0; // Fallback value of 0 (normal mode)
    if(NT_SUCCESS(RegOpenKey(L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Control\\SafeBoot\\Option", &hKey)))
    {
        if(RegReadDWORD(hKey, L"OptionValue", &dwValue)) piSysMet[SM_CLEANBOOT] = (INT)dwValue;
        ZwClose(hKey);
    }

    /* FIXME: HACK, due to missing MDEV on first init */
    if (!gpmdev)
    {
        Width = 640;
        Height = 480;
    }
    else
    {
        Width = gpmdev->ppdevGlobal->gdiinfo.ulHorzRes;
        Height = gpmdev->ppdevGlobal->gdiinfo.ulVertRes;
        if (gpmdev->cDev > 1)
        {
            PPDEVOBJ ppdevPrimary = MultiPrimaryDisplay(gpmdev);

            Width = ppdevPrimary->gdiinfo.ulHorzRes;
            Height = ppdevPrimary->gdiinfo.ulVertRes;
            Monitors = MultiMonitorCount(gpmdev);
        }
    }
    VirtualWidth = gpmdev ? gpmdev->ppdevGlobal->gdiinfo.ulHorzRes : Width;
    VirtualHeight = gpmdev ? gpmdev->ppdevGlobal->gdiinfo.ulVertRes : Height;
    if (gpmdev)
    {
        VirtualX = gpmdev->ppdevGlobal->ptlOrigion.x;
        VirtualY = gpmdev->ppdevGlobal->ptlOrigion.y;
    }

    IntInitMetricValues(piSysMet, Width, Height, VirtualX, VirtualY, VirtualWidth, VirtualHeight, Monitors, FALSE);
    IntInitMetricValues(gaiSysMetVirtual, Width, Height, VirtualX, VirtualY, VirtualWidth, VirtualHeight, Monitors, TRUE);
    gaiSysMetVirtual[SM_CLEANBOOT] = piSysMet[SM_CLEANBOOT];

    if (UserIsDBCSEnabled())
        gpsi->dwSRVIFlags |= SRVINFO_DBCSENABLED; /* DBCS Support */

    if (UserIsIMMEnabled())
        gpsi->dwSRVIFlags |= SRVINFO_IMM32; /* IME Support */

    if (UserIsCTFIMEEnabled())
        gpsi->dwSRVIFlags |= SRVINFO_CTFIME_ENABLED; /* CTF IME support */

    if (gspv.bThemeActive)
        gpsi->dwSRVIFlags |= SRVINFO_THEMEACTIVE;
    else
        gpsi->dwSRVIFlags &= ~SRVINFO_THEMEACTIVE;

#if DBG
    Setup = TRUE;
#endif

    return TRUE;
}

LONG
NTAPI
UserGetSystemMetrics(ULONG Index)
{
    ASSERT(gpsi);
    ASSERT(Setup);
    TRACE("UserGetSystemMetrics(%lu)\n", Index);

    if (Index == SM_DBCSENABLED)
        return !!(gpsi->dwSRVIFlags & SRVINFO_DBCSENABLED);

    if (Index == SM_IMMENABLED)
        return !!(gpsi->dwSRVIFlags & SRVINFO_IMM32);

    /* Get metrics from array */
    if (Index < SM_CMETRICS)
    {
        PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

        /* FIXME: a thread asking about a window of another process gets the frame metrics of its own image */
        return UserGetImageMetric(gpsi->aiSysMet, Index, pti && LOWORD(pti->dwExpWinVer) < _WIN32_WINNT_VISTA);
    }

    /* Handle special values */
    switch (Index)
    {
        case SM_REMOTESESSION:
            return gulRemoteSessionId == PsGetCurrentProcessSessionId();

        case SM_SHUTTINGDOWN:
            return 0; // FIXME

        case SM_REMOTECONTROL:
            return 0; // FIXME
    }

    ERR("UserGetSystemMetrics() called with invalid index %lu\n", Index);
    return 0;
}

LONG
NTAPI
UserGetCallerSystemMetrics(ULONG Index)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    if (Index < SM_CMETRICS && Index != SM_DBCSENABLED && Index != SM_IMMENABLED &&
        UserDpiIsVirtualThread(pti))
    {
        return UserGetImageMetric(gaiSysMetVirtual, Index, LOWORD(pti->dwExpWinVer) < _WIN32_WINNT_VISTA);
    }
    return UserGetSystemMetrics(Index);
}

LONG
NTAPI
UserGetWindowViewMetric(PWND Window, ULONG Index)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(Index < SM_CMETRICS);
    if (UserDpiIsVirtualWindow(Window))
        return UserGetImageMetric(gaiSysMetVirtual, Index, pti && LOWORD(pti->dwExpWinVer) < _WIN32_WINNT_VISTA);
    return UserGetSystemMetrics(Index);
}

LONG
NTAPI
UserWindowViewToPhysical(PWND Window, LONG Value)
{
    return UserDpiIsVirtualWindow(Window) ? UserDpiToPhysical(Value) : Value;
}

LONG
NTAPI
UserGetWindowSystemMetrics(PWND Window, ULONG Index)
{
    return UserWindowViewToPhysical(Window, UserGetWindowViewMetric(Window, Index));
}

LONG
NTAPI
UserGetCallerUnfoldedSystemMetrics(ULONG Index)
{
    ASSERT(Index < SM_CMETRICS);
    if (UserDpiIsVirtualThread(PsGetCurrentThreadWin32Thread()))
        return gaiSysMetVirtual[Index];
    return gpsi->aiSysMet[Index];
}

/* EOF */
