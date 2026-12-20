/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Safe-removal balloon of the removable devices notification icon
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define HOTPLUG_BALLOON_TIMEOUT 10000

static BOOL g_HotplugBalloonShown;

static
VOID
HotplugSetBalloon(
    _In_ CSysTray *pSysTray,
    _In_ PCWSTR Title,
    _In_ PCWSTR Info)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };

    Data.hWnd = pSysTray->GetHWnd();
    Data.uID = ID_ICON_HOTPLUG;
    Data.uFlags = NIF_INFO;
    Data.uTimeout = HOTPLUG_BALLOON_TIMEOUT;
    Data.dwInfoFlags = NIIF_INFO;
    StringCchCopyW(Data.szInfoTitle, _countof(Data.szInfoTitle), Title);
    StringCchCopyW(Data.szInfo, _countof(Data.szInfo), Info);
    Shell_NotifyIconW(NIM_MODIFY, &Data);
}

VOID
HotplugShowEjectBalloon(
    _In_ CSysTray *pSysTray,
    _In_ PCWSTR DeviceName)
{
    WCHAR Info[128];

    StringCchPrintfW(Info, _countof(Info), L"The %ls can now be safely removed from the system.", DeviceName);
    HotplugSetBalloon(pSysTray, L"Safe to Remove Hardware", Info);
    g_HotplugBalloonShown = TRUE;
    SetTimer(pSysTray->GetHWnd(), HOTPLUG_BALLOON_TIMER_ID, HOTPLUG_BALLOON_TIMEOUT, NULL);
}

VOID
HotplugEndEjectBalloon(
    _In_ CSysTray *pSysTray)
{
    KillTimer(pSysTray->GetHWnd(), HOTPLUG_BALLOON_TIMER_ID);
    if (!g_HotplugBalloonShown)
        return;
    HotplugSetBalloon(pSysTray, L"", L"");
    g_HotplugBalloonShown = FALSE;
}

BOOL
HotplugEjectBalloonShown(VOID)
{
    return g_HotplugBalloonShown;
}
