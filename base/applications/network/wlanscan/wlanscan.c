/*
 * PROJECT:     LiberNT Native WiFi
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Command-line scan of available 802.11 networks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <windows.h>
#include <wlanapi.h>
#include <stdio.h>

static void
WlanEmit(PCWSTR Format, ...)
{
    WCHAR WideBuffer[1024];
    CHAR AnsiBuffer[1024];
    va_list Args;

    va_start(Args, Format);
    _vsnwprintf(WideBuffer, ARRAYSIZE(WideBuffer) - 1, Format, Args);
    va_end(Args);
    WideBuffer[ARRAYSIZE(WideBuffer) - 1] = L'\0';

    fputws(WideBuffer, stdout);
    fflush(stdout);

    WideCharToMultiByte(CP_UTF8, 0, WideBuffer, -1, AnsiBuffer, sizeof(AnsiBuffer), NULL, NULL);
    OutputDebugStringA(AnsiBuffer);
}
#define wprintf WlanEmit

static PCWSTR
AuthName(DOT11_AUTH_ALGORITHM Auth)
{
    switch (Auth)
    {
        case DOT11_AUTH_ALGO_80211_OPEN:       return L"Open";
        case DOT11_AUTH_ALGO_80211_SHARED_KEY: return L"Shared";
        case DOT11_AUTH_ALGO_WPA:              return L"WPA";
        case DOT11_AUTH_ALGO_WPA_PSK:          return L"WPA-PSK";
        case DOT11_AUTH_ALGO_RSNA:             return L"WPA2";
        case DOT11_AUTH_ALGO_RSNA_PSK:         return L"WPA2-PSK";
        case DOT11_AUTH_ALGO_WPA_NONE:         return L"WPA-None";
        case DOT11_AUTH_ALGO_WPA3_ENT_192:     return L"WPA3-Ent192";
        case DOT11_AUTH_ALGO_WPA3_SAE:         return L"WPA3-SAE";
        case DOT11_AUTH_ALGO_OWE:              return L"OWE";
        case DOT11_AUTH_ALGO_WPA3_ENT:         return L"WPA3-Ent";
        default:
            return (Auth >= DOT11_AUTH_ALGO_IHV_START) ? L"IHV" : L"?";
    }
}

/* The SSID is a raw byte array; render it as text for display. */
static VOID
SsidToString(const DOT11_SSID *Ssid, WCHAR *Buffer, int cch)
{
    int len;

    if (Ssid->uSSIDLength == 0)
    {
        lstrcpynW(Buffer, L"<hidden>", cch);
        return;
    }

    len = MultiByteToWideChar(CP_UTF8, 0, (const char *)Ssid->ucSSID,
                              Ssid->uSSIDLength, Buffer, cch - 1);
    if (len <= 0)
        len = 0;
    Buffer[len] = L'\0';
}

static VOID
ListBss(HANDLE hClient, const GUID *pGuid)
{
    PWLAN_BSS_LIST pBssList = NULL;
    DWORD dwResult, i;
    DWORD Count24 = 0, Count5 = 0, Count6 = 0;

    dwResult = WlanGetNetworkBssList(hClient, pGuid, NULL, dot11_BSS_type_any, FALSE, NULL, &pBssList);
    if (dwResult != ERROR_SUCCESS || pBssList == NULL)
    {
        wprintf(L"  WlanGetNetworkBssList failed: %lu\n", dwResult);
        return;
    }

    wprintf(L"\n  %-32s %-17s  %6s  %4s  %s\n", L"SSID", L"BSSID", L"MHz", L"RSSI", L"Band");
    wprintf(L"  ---------------------------------------------------------------------\n");
    for (i = 0; i < pBssList->dwNumberOfItems; i++)
    {
        PWLAN_BSS_ENTRY Bss = &pBssList->wlanBssEntries[i];
        ULONG Mhz = Bss->ulChCenterFrequency / 1000;
        PCWSTR Band;
        WCHAR szSsid[64];

        if (Mhz >= 5925)
        {
            Band = L"6 GHz";
            Count6++;
        }
        else if (Mhz >= 4900)
        {
            Band = L"5 GHz";
            Count5++;
        }
        else
        {
            Band = L"2.4 GHz";
            Count24++;
        }

        SsidToString(&Bss->dot11Ssid, szSsid, ARRAYSIZE(szSsid));
        wprintf(L"  %-32.32s %02x:%02x:%02x:%02x:%02x:%02x  %6lu  %4ld  %s\n",
                szSsid,
                Bss->dot11Bssid[0], Bss->dot11Bssid[1], Bss->dot11Bssid[2],
                Bss->dot11Bssid[3], Bss->dot11Bssid[4], Bss->dot11Bssid[5],
                Mhz, Bss->lRssi, Band);
    }
    wprintf(L"  (%lu BSS: %lu on 2.4 GHz, %lu on 5 GHz, %lu on 6 GHz)\n",
            pBssList->dwNumberOfItems, Count24, Count5, Count6);

    WlanFreeMemory(pBssList);
}

typedef struct _SCAN_WAIT_CONTEXT
{
    HANDLE Event;
    GUID InterfaceGuid;
    DWORD NotificationCode;
    WLAN_REASON_CODE ReasonCode;
} SCAN_WAIT_CONTEXT;

static VOID WINAPI
ScanNotify(PWLAN_NOTIFICATION_DATA Data, PVOID Context)
{
    SCAN_WAIT_CONTEXT *Wait = (SCAN_WAIT_CONTEXT *)Context;

    if (Data == NULL || Data->NotificationSource != WLAN_NOTIFICATION_SOURCE_ACM)
        return;

    if (Data->NotificationCode != wlan_notification_acm_scan_complete &&
        Data->NotificationCode != wlan_notification_acm_scan_fail)
        return;

    if (!IsEqualGUID(&Data->InterfaceGuid, &Wait->InterfaceGuid) || Wait->NotificationCode != 0)
        return;

    Wait->NotificationCode = Data->NotificationCode;
    if (Data->NotificationCode == wlan_notification_acm_scan_fail &&
        Data->pData != NULL && Data->dwDataSize >= sizeof(WLAN_REASON_CODE))
    {
        Wait->ReasonCode = *(WLAN_REASON_CODE *)Data->pData;
    }
    SetEvent(Wait->Event);
}

static DWORD
ScanInterface(HANDLE hClient, const GUID *pGuid)
{
    DWORD dwResult, i;
    PWLAN_AVAILABLE_NETWORK_LIST pNetList = NULL;
    SCAN_WAIT_CONTEXT Wait;
    DWORD PrevSource = 0;
    DWORD WaitResult;
    DWORD WaitError = ERROR_SUCCESS;
    BOOLEAN ScanFresh = FALSE;

    wprintf(L"  Scanning...\n");

    Wait.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Wait.InterfaceGuid = *pGuid;
    Wait.NotificationCode = 0;
    Wait.ReasonCode = WLAN_REASON_CODE_SUCCESS;
    if (Wait.Event != NULL &&
        WlanRegisterNotification(hClient, WLAN_NOTIFICATION_SOURCE_ACM, FALSE, ScanNotify, &Wait, NULL, &PrevSource) != ERROR_SUCCESS)
    {
        CloseHandle(Wait.Event);
        Wait.Event = NULL;
    }

    dwResult = WlanScan(hClient, pGuid, NULL, NULL, NULL);
    if (dwResult != ERROR_SUCCESS)
        wprintf(L"  Scan status: WlanScan request failed (error %lu); showing cached results\n", dwResult);

    if (Wait.Event != NULL)
    {
        WaitResult = WAIT_FAILED;
        if (dwResult == ERROR_SUCCESS)
        {
            WaitResult = WaitForSingleObject(Wait.Event, 10000);
            if (WaitResult == WAIT_FAILED)
                WaitError = GetLastError();
        }
        WlanRegisterNotification(hClient, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, NULL, &PrevSource);
        CloseHandle(Wait.Event);
    }
    else
    {
        if (dwResult == ERROR_SUCCESS)
            Sleep(4000);
        WaitResult = WAIT_FAILED;
        WaitError = ERROR_INVALID_HANDLE;
    }

    if (dwResult == ERROR_SUCCESS)
    {
        if (WaitResult == WAIT_TIMEOUT)
        {
            wprintf(L"  Scan status: timeout (no completion within 10000 ms); showing cached results\n");
        }
        else if (WaitResult == WAIT_OBJECT_0)
        {
            if (Wait.NotificationCode == wlan_notification_acm_scan_complete)
            {
                wprintf(L"  Scan status: complete\n");
                ScanFresh = TRUE;
            }
            else if (Wait.NotificationCode == wlan_notification_acm_scan_fail)
            {
                wprintf(L"  Scan status: failed (reason 0x%lx); showing cached results\n", Wait.ReasonCode);
            }
            else
            {
                wprintf(L"  Scan status: indeterminate (no scan notification received); showing cached results\n");
            }
        }
        else
        {
            wprintf(L"  Scan status: wait error %lu; showing cached results\n", WaitError);
        }
    }
    wprintf(L"  Results: %s\n", ScanFresh ? L"fresh scan data" : L"scan cache (may be stale)");

    dwResult = WlanGetAvailableNetworkList(hClient, pGuid,
                   WLAN_AVAILABLE_NETWORK_INCLUDE_ALL_MANUAL_HIDDEN_PROFILES,
                   NULL, &pNetList);
    if (dwResult != ERROR_SUCCESS || pNetList == NULL)
    {
        wprintf(L"  WlanGetAvailableNetworkList failed: %lu\n", dwResult);
        return dwResult;
    }

    if (pNetList->dwNumberOfItems == 0)
    {
        wprintf(L"  No networks found.\n");
    }
    else
    {
        wprintf(L"  %-32s %5s  %-7s  %s\n", L"SSID", L"Sig%", L"Sec", L"Auth");
        wprintf(L"  ---------------------------------------------------------------\n");

        for (i = 0; i < pNetList->dwNumberOfItems; i++)
        {
            PWLAN_AVAILABLE_NETWORK n = &pNetList->Network[i];
            WCHAR szSsid[64];

            SsidToString(&n->dot11Ssid, szSsid, ARRAYSIZE(szSsid));
            wprintf(L"  %-32.32s %5lu  %-7s  %s%s\n",
                    szSsid,
                    n->wlanSignalQuality,
                    n->bSecurityEnabled ? L"secured" : L"open",
                    AuthName(n->dot11DefaultAuthAlgorithm),
                    (n->dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) ? L"  [connected]" : L"");
        }
        wprintf(L"  (%lu network(s))\n", pNetList->dwNumberOfItems);
    }

    WlanFreeMemory(pNetList);
    ListBss(hClient, pGuid);
    return ERROR_SUCCESS;
}

int
wmain(int argc, WCHAR *argv[])
{
    HANDLE hClient = NULL;
    DWORD dwVersion = 0, dwResult, i;
    PWLAN_INTERFACE_INFO_LIST pIfList = NULL;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);

    wprintf(L"LiberNT Native WiFi scan\n\n");

    dwResult = WlanOpenHandle(WLAN_API_VERSION_2_0, NULL, &dwVersion, &hClient);
    if (dwResult != ERROR_SUCCESS)
    {
        wprintf(L"WlanOpenHandle failed: %lu "
                L"(is the WLAN AutoConfig service running?)\n", dwResult);
        return 1;
    }

    dwResult = WlanEnumInterfaces(hClient, NULL, &pIfList);
    if (dwResult != ERROR_SUCCESS || pIfList == NULL)
    {
        wprintf(L"WlanEnumInterfaces failed: %lu\n", dwResult);
        WlanCloseHandle(hClient, NULL);
        return 1;
    }

    if (pIfList->dwNumberOfItems == 0)
        wprintf(L"No wireless interfaces present.\n");

    for (i = 0; i < pIfList->dwNumberOfItems; i++)
    {
        PWLAN_INTERFACE_INFO pIf = &pIfList->InterfaceInfo[i];

        wprintf(L"Interface %lu: %s\n", i, pIf->strInterfaceDescription);
        ScanInterface(hClient, &pIf->InterfaceGuid);
        wprintf(L"\n");
    }

    WlanFreeMemory(pIfList);
    WlanCloseHandle(hClient, NULL);
    return 0;
}
