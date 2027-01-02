/*
 * PROJECT:     LiberNT system tray
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bluetooth notification icon
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <dbt.h>
#include <initguid.h>
#include <bthdef.h>
#include "../../../drivers/bluetooth/include/radiolink.h"

struct BLUETOOTH_STATE
{
    HWND hWnd;
    BOOL bPresent;
    UINT cConnected;
    WCHAR szNames[128];
};

static HICON g_hIconBluetooth = NULL;
static WCHAR g_szBluetoothTip[128];
static BTH_RADIO_WATCH g_BluetoothWatch;
static BOOL g_bBluetoothPresent = FALSE;
static BOOL g_bBluetoothConnected = FALSE;
static BOOL g_bBluetoothQuerying = FALSE;
static BOOL g_bBluetoothChanged = FALSE;

static DWORD WINAPI
Bluetooth_QueryThread(LPVOID pParameter)
{
    BLUETOOTH_STATE *pState = (BLUETOOTH_STATE *)pParameter;
    HANDLE hRadio = BthOpenRadio();

    if (hRadio)
    {
        pState->bPresent = TRUE;
        pState->cConnected = BthConnectedDevices(hRadio, pState->szNames, _countof(pState->szNames));
        CloseHandle(hRadio);
    }
    if (!PostMessageW(pState->hWnd, BLUETOOTH_WM_STATE, 0, (LPARAM)pState))
        HeapFree(GetProcessHeap(), 0, pState);
    return 0;
}

static VOID
Bluetooth_Query(HWND hWnd)
{
    BLUETOOTH_STATE *pState;
    HANDLE hThread;

    if (g_bBluetoothQuerying)
    {
        g_bBluetoothChanged = TRUE;
        return;
    }
    g_bBluetoothChanged = FALSE;
    BthWatchStart(&g_BluetoothWatch, hWnd, BLUETOOTH_WM_CHANGED);
    pState = (BLUETOOTH_STATE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*pState));
    if (!pState)
        return;
    pState->hWnd = hWnd;
    hThread = CreateThread(NULL, 0, Bluetooth_QueryThread, pState, 0, NULL);
    if (!hThread)
    {
        HeapFree(GetProcessHeap(), 0, pState);
        return;
    }
    CloseHandle(hThread);
    g_bBluetoothQuerying = TRUE;
}

static VOID
Bluetooth_SetIcon(CSysTray *pSysTray)
{
    HICON hOld = g_hIconBluetooth;

    g_hIconBluetooth = StoLoadTrayIcon(g_hInstance, g_bBluetoothConnected ? IDI_BLUETOOTH_ON : IDI_BLUETOOTH);
    pSysTray->NotifyIcon(NIM_MODIFY, ID_ICON_BLUETOOTH, g_hIconBluetooth, g_szBluetoothTip,
                         g_bBluetoothPresent ? 0 : NIS_HIDDEN);
    if (hOld)
        DestroyIcon(hOld);
}

static VOID
Bluetooth_SetState(CSysTray *pSysTray, const BLUETOOTH_STATE *pState)
{
    WCHAR szTitle[64];

    g_bBluetoothPresent = pState->bPresent;
    g_bBluetoothConnected = pState->cConnected != 0;
    if (!LoadStringW(g_hInstance, IDS_BT_DEVICES, szTitle, _countof(szTitle)))
        szTitle[0] = UNICODE_NULL;
    StringCchPrintfW(g_szBluetoothTip, _countof(g_szBluetoothTip), pState->szNames[0] ? L"%s\n%s" : L"%s", szTitle,
                     pState->szNames);
    Bluetooth_SetIcon(pSysTray);
}

static VOID
Bluetooth_ShowFlyout(VOID)
{
    HWND hwndTaskbar = FindWindowW(L"Shell_TrayWnd", NULL);

    if (!hwndTaskbar || !SendMessageW(hwndTaskbar, WM_USER + 274, 0, 0))
        ShellExecuteW(NULL, NULL, L"ms-settings:bluetooth", NULL, NULL, SW_SHOWNORMAL);
}

static VOID
Bluetooth_ShowContextMenu(CSysTray *pSysTray)
{
    WCHAR szShow[128], szSettings[128];
    HMENU hPopup;
    POINT pt;
    UINT id;

    LoadStringW(g_hInstance, IDS_BT_SHOW, szShow, _countof(szShow));
    LoadStringW(g_hInstance, IDS_BT_SETTINGS, szSettings, _countof(szSettings));
    hPopup = CreatePopupMenu();
    AppendMenuW(hPopup, MF_STRING, IDS_BT_SHOW, szShow);
    AppendMenuW(hPopup, MF_STRING, IDS_BT_SETTINGS, szSettings);
    ShellFrame::SetMenuGlyph(hPopup, IDS_BT_SHOW, FALSE, L"bluetooth_20_regular");
    ShellFrame::SetMenuGlyph(hPopup, IDS_BT_SETTINGS, FALSE, L"settings_16_regular");
    SetMenuDefaultItem(hPopup, IDS_BT_SHOW, FALSE);
    SetForegroundWindow(pSysTray->GetHWnd());
    GetCursorPos(&pt);
    id = TrackPopupMenuEx(hPopup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
                          pt.x, pt.y, pSysTray->GetHWnd(), NULL);
    DestroyMenu(hPopup);

    if (id == IDS_BT_SHOW)
        Bluetooth_ShowFlyout();
    else if (id == IDS_BT_SETTINGS)
        ShellExecuteW(NULL, NULL, L"ms-settings:bluetooth", NULL, NULL, SW_SHOWNORMAL);
}

HRESULT STDMETHODCALLTYPE Bluetooth_Init(_In_ CSysTray * pSysTray)
{
    g_hIconBluetooth = StoLoadTrayIcon(g_hInstance, IDI_BLUETOOTH);
    if (!LoadStringW(g_hInstance, IDS_BT_DEVICES, g_szBluetoothTip, _countof(g_szBluetoothTip)))
        g_szBluetoothTip[0] = UNICODE_NULL;
    g_bBluetoothPresent = g_bBluetoothConnected = FALSE;
    Bluetooth_Query(pSysTray->GetHWnd());
    return pSysTray->NotifyIcon(NIM_ADD, ID_ICON_BLUETOOTH, g_hIconBluetooth, g_szBluetoothTip, NIS_HIDDEN);
}

HRESULT STDMETHODCALLTYPE Bluetooth_Update(_In_ CSysTray * pSysTray)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Bluetooth_Shutdown(_In_ CSysTray * pSysTray)
{
    KillTimer(pSysTray->GetHWnd(), BLUETOOTH_TIMER_ID);
    BthWatchStop(&g_BluetoothWatch);
    if (g_hIconBluetooth)
    {
        DestroyIcon(g_hIconBluetooth);
        g_hIconBluetooth = NULL;
    }
    return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_BLUETOOTH, NULL, NULL);
}

HRESULT STDMETHODCALLTYPE Bluetooth_Message(_In_ CSysTray * pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    if (ShellTrayColorsChanged(uMsg, lParam))
    {
        if (pSysTray->IsServiceEnabled(BLUETOOTH_SERVICE_FLAG) && g_hIconBluetooth)
            Bluetooth_SetIcon(pSysTray);
        return S_FALSE;
    }

    switch (uMsg)
    {
        case WM_DEVICECHANGE:
            if (wParam == DBT_DEVNODES_CHANGED && pSysTray->IsServiceEnabled(BLUETOOTH_SERVICE_FLAG))
                SetTimer(pSysTray->GetHWnd(), BLUETOOTH_TIMER_ID, 200, NULL);
            return S_FALSE;

        case WM_TIMER:
            if (wParam != BLUETOOTH_TIMER_ID)
                return S_FALSE;
            KillTimer(pSysTray->GetHWnd(), BLUETOOTH_TIMER_ID);
            Bluetooth_Query(pSysTray->GetHWnd());
            return S_OK;

        case BLUETOOTH_WM_CHANGED:
            if (pSysTray->IsServiceEnabled(BLUETOOTH_SERVICE_FLAG))
                Bluetooth_Query(pSysTray->GetHWnd());
            return S_OK;

        case BLUETOOTH_WM_STATE:
            g_bBluetoothQuerying = FALSE;
            if (pSysTray->IsServiceEnabled(BLUETOOTH_SERVICE_FLAG))
            {
                Bluetooth_SetState(pSysTray, (const BLUETOOTH_STATE *)lParam);
                if (g_bBluetoothChanged)
                    Bluetooth_Query(pSysTray->GetHWnd());
            }
            HeapFree(GetProcessHeap(), 0, (PVOID)lParam);
            return S_OK;

        case ID_ICON_BLUETOOTH:
            switch (lParam)
            {
                case WM_LBUTTONUP:
                    Bluetooth_ShowFlyout();
                    break;

                case WM_RBUTTONUP:
                    Bluetooth_ShowContextMenu(pSysTray);
                    break;
            }
            return S_OK;
    }

    return S_FALSE;
}
