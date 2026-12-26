/*
 * PROJECT:     ReactOS Shell
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     CLanStatus: Lan connection status dialog
 * COPYRIGHT:   Copyright 2008 Johannes Anderwald (johannes.anderwald@reactos.org)
 */

#include "precomp.h"


#include <dbt.h>
#include <wlanapi.h>
#include <netlistmgr.h>
extern "C"
{
#include <netioapi.h>
}

#define NETSHELL_MAX_TRAY 32

static struct
{
    HWND hwnd;
    DWORD Rank;
    BOOL Shown;
} g_Tray[NETSHELL_MAX_TRAY];

class CNetShellConnectivitySink :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public INetworkConnectionEvents
{
    public:
        HWND m_hwnd;

        STDMETHOD(NetworkConnectionConnectivityChanged)(GUID connectionId, NLM_CONNECTIVITY newConnectivity) override
        {
            PostMessageW(m_hwnd, WM_NETSTATUSCHANGED, 0, 0);
            return S_OK;
        }

        STDMETHOD(NetworkConnectionPropertyChanged)(GUID connectionId, NLM_CONNECTION_PROPERTY_CHANGE flags) override
        {
            return S_OK;
        }

        BEGIN_COM_MAP(CNetShellConnectivitySink)
            COM_INTERFACE_ENTRY_IID(IID_INetworkConnectionEvents, INetworkConnectionEvents)
        END_COM_MAP()
};

static VOID
NetShellAdviseConnectivity(LANSTATUSUI_CONTEXT *pContext)
{
    CComPtr<IConnectionPointContainer> pContainer;
    CComPtr<IConnectionPoint> pPoint;
    CComObject<CNetShellConnectivitySink> *pSink;

    if (FAILED(pContext->pNetworkListManager->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &pContainer))) ||
        FAILED(pContainer->FindConnectionPoint(IID_INetworkConnectionEvents, &pPoint)) ||
        FAILED(CComObject<CNetShellConnectivitySink>::CreateInstance(&pSink)))
    {
        return;
    }

    pSink->m_hwnd = pContext->hwndStatusDlg;
    pSink->AddRef();
    if (FAILED(pPoint->Advise(pSink, &pContext->dwConnectivityCookie)))
        pContext->dwConnectivityCookie = 0;
    pSink->Release();
}

static VOID
NetShellUnadviseConnectivity(LANSTATUSUI_CONTEXT *pContext)
{
    CComPtr<IConnectionPointContainer> pContainer;
    CComPtr<IConnectionPoint> pPoint;

    if (!pContext->dwConnectivityCookie)
        return;

    if (SUCCEEDED(pContext->pNetworkListManager->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &pContainer))) &&
        SUCCEEDED(pContainer->FindConnectionPoint(IID_INetworkConnectionEvents, &pPoint)))
    {
        pPoint->Unadvise(pContext->dwConnectivityCookie);
    }
    pContext->dwConnectivityCookie = 0;
}


static NLM_CONNECTIVITY
NetShellGetConnectivity(LANSTATUSUI_CONTEXT *pContext, const GUID *pAdapterId)
{
    CComPtr<IEnumNetworkConnections> pEnum;
    NLM_CONNECTIVITY Result = NLM_CONNECTIVITY_DISCONNECTED;

    if (pAdapterId == NULL)
        return Result;
    /* Keep the manager on the status window's thread. Creating it on every
       timer tick also recreates its interface/address/route notification threads. */
    if (!pContext->pNetworkListManager)
    {
        if (FAILED(CoCreateInstance(CLSID_NetworkListManager, NULL, CLSCTX_ALL,
                                    IID_PPV_ARG(INetworkListManager, &pContext->pNetworkListManager))))
            return Result;
        NetShellAdviseConnectivity(pContext);
    }
    if (FAILED(pContext->pNetworkListManager->GetNetworkConnections(&pEnum)))
        return Result;

    for (;;)
    {
        CComPtr<INetworkConnection> pConn;
        ULONG Fetched = 0;
        GUID Adapter;

        if (pEnum->Next(1, &pConn, &Fetched) != S_OK || Fetched == 0)
            break;
        if (SUCCEEDED(pConn->GetAdapterId(&Adapter)) &&
            IsEqualGUID(Adapter, *pAdapterId))
        {
            NLM_CONNECTIVITY Conn;

            if (SUCCEEDED(pConn->GetConnectivity(&Conn)))
                Result = Conn;
            break;
        }
    }
    return Result;
}

#define NS_WIFI_NOINFO  (-2)
#define NS_WIFI_NOASSOC (-1)

static DWORD
NetShellRankConnection(DWORD dwOperStatus, NLM_CONNECTIVITY Conn, DWORD dwType, int nQuality)
{
    DWORD Link, Scope, Iface, Signal;

    if ((dwOperStatus != MIB_IF_OPER_STATUS_CONNECTED &&
         dwOperStatus != MIB_IF_OPER_STATUS_OPERATIONAL) ||
        (dwType == IF_TYPE_IEEE80211 && nQuality == NS_WIFI_NOASSOC))
        Link = 0;
    else
        Link = 1;

    if (Conn & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET))
        Scope = 3;
    else if (Conn & (NLM_CONNECTIVITY_IPV4_LOCALNETWORK |
                     NLM_CONNECTIVITY_IPV6_LOCALNETWORK))
        Scope = 2;
    else if (Conn & (NLM_CONNECTIVITY_IPV4_SUBNET | NLM_CONNECTIVITY_IPV6_SUBNET))
        Scope = 1;
    else
        Scope = 0;

    if (dwType == IF_TYPE_PPP || dwType == IF_TYPE_SLIP)
        Iface = 0;
    else if (dwType == IF_TYPE_IEEE80211)
        Iface = 2;
    else
        Iface = 1;

    if (dwType == IF_TYPE_IEEE80211)
        Signal = (nQuality < 0) ? 0 : (DWORD)nQuality;
    else
        Signal = 0;

    return Link * 10000000 + Iface * 1000000 + Scope * 1000 + Signal;
}

static VOID
NetShellUpdateTrayVisibility(VOID)
{
    UINT i, Best = 0;

    for (i = 0; i < NETSHELL_MAX_TRAY; i++)
    {
        if (g_Tray[i].Rank > g_Tray[Best].Rank)
            Best = i;
    }

    for (i = 0; i < NETSHELL_MAX_TRAY; i++)
    {
        NOTIFYICONDATAW nid;
        BOOL bShow = (i == Best && g_Tray[i].Rank != 0);

        if (g_Tray[i].hwnd == NULL || g_Tray[i].Shown == bShow)
            continue;

        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.hWnd = g_Tray[i].hwnd;
        nid.uID = i;
        nid.uFlags = NIF_STATE;
        nid.dwStateMask = NIS_HIDDEN;
        nid.dwState = bShow ? 0 : NIS_HIDDEN;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
        g_Tray[i].Shown = bShow;
    }
}

static VOID
NetShellSetTrayRank(UINT uID, HWND hwnd, DWORD Rank)
{
    if (uID >= NETSHELL_MAX_TRAY)
        return;

    g_Tray[uID].hwnd = hwnd;
    g_Tray[uID].Rank = Rank + 1;
    NetShellUpdateTrayVisibility();
}

static VOID
NetShellClearTrayRank(UINT uID, HWND hwnd)
{
    if (uID >= NETSHELL_MAX_TRAY || g_Tray[uID].hwnd != hwnd)
        return;

    ZeroMemory(&g_Tray[uID], sizeof(g_Tray[uID]));
    NetShellUpdateTrayVisibility();
}

typedef DWORD (WINAPI *PFN_NS_WLANOPENHANDLE)(DWORD, PVOID, PDWORD, PHANDLE);
typedef DWORD (WINAPI *PFN_NS_WLANCLOSEHANDLE)(HANDLE, PVOID);
typedef DWORD (WINAPI *PFN_NS_WLANENUMINTERFACES)(HANDLE, PVOID, PWLAN_INTERFACE_INFO_LIST *);
typedef DWORD (WINAPI *PFN_NS_WLANQUERYINTERFACE)(HANDLE, const GUID *, WLAN_INTF_OPCODE, PVOID, PDWORD, PVOID *, WLAN_OPCODE_VALUE_TYPE *);
typedef VOID (WINAPI *PFN_NS_WLANFREEMEMORY)(PVOID);

static HMODULE g_hWlanApi = NULL;
static PFN_NS_WLANOPENHANDLE g_pfnWlanOpen;
static PFN_NS_WLANCLOSEHANDLE g_pfnWlanClose;
static PFN_NS_WLANENUMINTERFACES g_pfnWlanEnum;
static PFN_NS_WLANQUERYINTERFACE g_pfnWlanQuery;
static PFN_NS_WLANFREEMEMORY g_pfnWlanFree;

static int
NetShellWifiQuality(const GUID *pConnGuid)
{
    HANDLE hWlan = NULL;
    DWORD dwVersion = 0;
    PWLAN_INTERFACE_INFO_LIST pList = NULL;
    int nQuality = NS_WIFI_NOINFO;

    if (!g_hWlanApi)
    {
        g_hWlanApi = LoadLibraryW(L"wlanapi.dll");
        if (!g_hWlanApi)
            return NS_WIFI_NOINFO;
        g_pfnWlanOpen = (PFN_NS_WLANOPENHANDLE)GetProcAddress(g_hWlanApi, "WlanOpenHandle");
        g_pfnWlanClose = (PFN_NS_WLANCLOSEHANDLE)GetProcAddress(g_hWlanApi, "WlanCloseHandle");
        g_pfnWlanEnum = (PFN_NS_WLANENUMINTERFACES)GetProcAddress(g_hWlanApi, "WlanEnumInterfaces");
        g_pfnWlanQuery = (PFN_NS_WLANQUERYINTERFACE)GetProcAddress(g_hWlanApi, "WlanQueryInterface");
        g_pfnWlanFree = (PFN_NS_WLANFREEMEMORY)GetProcAddress(g_hWlanApi, "WlanFreeMemory");
    }
    if (!g_pfnWlanOpen || !g_pfnWlanClose || !g_pfnWlanEnum || !g_pfnWlanQuery || !g_pfnWlanFree)
        return NS_WIFI_NOINFO;
    if (g_pfnWlanOpen(2, NULL, &dwVersion, &hWlan) != ERROR_SUCCESS || !hWlan)
        return NS_WIFI_NOINFO;
    if (g_pfnWlanEnum(hWlan, NULL, &pList) == ERROR_SUCCESS && pList)
    {
        nQuality = NS_WIFI_NOASSOC;
        for (DWORD i = 0; i < pList->dwNumberOfItems; i++)
        {
            WLAN_INTERFACE_INFO *pInfo = &pList->InterfaceInfo[i];
            DWORD cb = 0;
            PVOID pData = NULL;
            WLAN_OPCODE_VALUE_TYPE vt;
            if (pConnGuid && !IsEqualGUID(pInfo->InterfaceGuid, *pConnGuid) && pList->dwNumberOfItems > 1)
                continue;
            if (pInfo->isState != wlan_interface_state_connected)
                continue;
            if (g_pfnWlanQuery(hWlan, &pInfo->InterfaceGuid, wlan_intf_opcode_current_connection,
                               NULL, &cb, &pData, &vt) == ERROR_SUCCESS && pData)
            {
                WLAN_CONNECTION_ATTRIBUTES *pAttr = (WLAN_CONNECTION_ATTRIBUTES *)pData;
                nQuality = (int)pAttr->wlanAssociationAttributes.wlanSignalQuality;
                g_pfnWlanFree(pData);
                break;
            }
        }
        g_pfnWlanFree(pList);
    }
    g_pfnWlanClose(hWlan, NULL);
    return nQuality;
}

static UINT
NetShellTrayIcon(DWORD dwType, DWORD dwOperStatus, NLM_CONNECTIVITY Conn, int nQuality)
{
    BOOL bWifi = (dwType == IF_TYPE_IEEE80211);
    BOOL bInternet = (Conn & (NLM_CONNECTIVITY_IPV4_INTERNET |
                              NLM_CONNECTIVITY_IPV6_INTERNET)) != 0;

    if (dwOperStatus != MIB_IF_OPER_STATUS_CONNECTED &&
        dwOperStatus != MIB_IF_OPER_STATUS_OPERATIONAL)
    {
        return bWifi ? IDI_NET_TRAY_WIFIOFF : IDI_NET_TRAY_WIRED_X;
    }

    if (bWifi && nQuality == NS_WIFI_NOASSOC)
        return IDI_NET_TRAY_WIFIOFF;

    if (!bWifi)
        return bInternet ? IDI_NET_TRAY_WIRED : IDI_NET_TRAY_WIRED_WARN;

    if (!bInternet)
        return IDI_NET_TRAY_WIFI_WARN;

    if (nQuality >= 75 || nQuality == NS_WIFI_NOINFO)
        return IDI_NET_TRAY_WIFI1;
    if (nQuality >= 50)
        return IDI_NET_TRAY_WIFI2;
    if (nQuality >= 25)
        return IDI_NET_TRAY_WIFI3;
    return IDI_NET_TRAY_WIFI4;
}

#define NETTIMERID 0xFABC

#define NETSHELL_RETRY_TIMER   1
#define NETSHELL_REFRESH_TIMER 2
#define NETSHELL_REFRESH_DELAY 500

CLanStatus::CLanStatus() :
    m_lpNetMan(NULL),
    m_pHead(NULL),
    m_hwndWatch(NULL),
    m_Enumerating(FALSE),
    m_hInterfaceNotify(NULL)
{
}

static VOID WINAPI
NetShellConnectionsChanged(PVOID CallerContext, PMIB_IPINTERFACE_ROW Row, MIB_NOTIFICATION_TYPE NotificationType)
{
    UNREFERENCED_PARAMETER(Row);

    if (NotificationType == MibAddInstance || NotificationType == MibDeleteInstance)
        PostMessageW((HWND)CallerContext, WM_NETCONNECTIONSCHANGED, 0, 0);
}

static
VOID
RefreshConnectionsFolder()
{
    PIDLIST_ABSOLUTE Folder;

    if (SHGetSpecialFolderLocation(NULL, CSIDL_CONNECTIONS, &Folder) != S_OK)
        return;
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, Folder, NULL);
    ILFree(Folder);
}

LRESULT CALLBACK
CLanStatus::WatchWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    CLanStatus *pThis;

    if (uMsg == WM_NCCREATE)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lParam)->lpCreateParams);
        return TRUE;
    }

    pThis = (CLanStatus *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!pThis)
        return DefWindowProcW(hwnd, uMsg, wParam, lParam);

    switch (uMsg)
    {
        case WM_DEVICECHANGE:
            if (wParam == DBT_DEVNODES_CHANGED || wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE)
                SetTimer(hwnd, NETSHELL_REFRESH_TIMER, NETSHELL_REFRESH_DELAY, NULL);
            return TRUE;

        case WM_NETCONNECTIONSCHANGED:
            SetTimer(hwnd, NETSHELL_REFRESH_TIMER, NETSHELL_REFRESH_DELAY, NULL);
            return 0;

        case WM_TIMER:
            if (wParam == NETSHELL_REFRESH_TIMER)
            {
                KillTimer(hwnd, NETSHELL_REFRESH_TIMER);
                RefreshConnectionsFolder();
            }
            pThis->InitializeNetTaskbarNotifications();
            return 0;
    }

    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

VOID
CLanStatus::StartWatch()
{
    WNDCLASSW wc;

    if (m_hwndWatch)
        return;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WatchWndProc;
    wc.hInstance = netshell_hInstance;
    wc.lpszClassName = L"NetshellLanStatusWatch";
    RegisterClassW(&wc);
    m_hwndWatch = CreateWindowExW(0, wc.lpszClassName, NULL, WS_OVERLAPPED, 0, 0, 0, 0,
                                  NULL, NULL, netshell_hInstance, this);
    if (m_hwndWatch)
        NotifyIpInterfaceChange(AF_UNSPEC, NetShellConnectionsChanged, m_hwndWatch, FALSE, &m_hInterfaceNotify);
}

HRESULT
CLanStatus::InitializeNetTaskbarNotifications()
{
    HRESULT hr;

    StartWatch();
    if (m_Enumerating)
    {
        if (m_hwndWatch)
            SetTimer(m_hwndWatch, NETSHELL_REFRESH_TIMER, NETSHELL_REFRESH_DELAY, NULL);
        return S_OK;
    }

    m_Enumerating = TRUE;
    hr = EnumerateTrayConnections();
    m_Enumerating = FALSE;
    if (!m_pHead)
    {
        TRACE("LanStatus: no network connections enumerated (hr %08x), retrying later\n", hr);
        if (m_hwndWatch)
            SetTimer(m_hwndWatch, NETSHELL_RETRY_TIMER, 5000, NULL);
    }
    else if (m_hwndWatch)
    {
        KillTimer(m_hwndWatch, NETSHELL_RETRY_TIMER);
    }
    return S_OK;
}

VOID
UpdateLanStatusUiDlg(
    HWND hwndDlg,
    MIB_IFROW *IfEntry,
    LANSTATUSUI_CONTEXT *pContext)
{
    WCHAR szFormat[MAX_PATH] = {0};
    WCHAR szBuffer[MAX_PATH] = {0};
    SYSTEMTIME TimeConnected;
    DWORD DurationSeconds;
    WCHAR Buffer[100];
    WCHAR DayBuffer[30];
    WCHAR LocBuffer[50];

#if 0
    ULONGLONG Ticks;
#else
    DWORD Ticks;
#endif

    if (IfEntry->dwSpeed < 1000)
    {
        if (LoadStringW(netshell_hInstance, IDS_FORMAT_BIT, szFormat, sizeof(szFormat)/sizeof(WCHAR)))
        {
            _swprintf(szBuffer, szFormat, IfEntry->dwSpeed);
            SendDlgItemMessageW(hwndDlg, IDC_SPEED, WM_SETTEXT, 0, (LPARAM)szBuffer);
        }
    }
    else if (IfEntry->dwSpeed < 1000000)
    {
        if (LoadStringW(netshell_hInstance, IDS_FORMAT_KBIT, szFormat, sizeof(szFormat)/sizeof(WCHAR)))
        {
            _swprintf(szBuffer, szFormat, IfEntry->dwSpeed/1000);
            SendDlgItemMessageW(hwndDlg, IDC_SPEED, WM_SETTEXT, 0, (LPARAM)szBuffer);
        }
    }
    else if (IfEntry->dwSpeed < 1000000000)
    {
        if (LoadStringW(netshell_hInstance, IDS_FORMAT_MBIT, szFormat, sizeof(szFormat)/sizeof(WCHAR)))
        {
            _swprintf(szBuffer, szFormat, IfEntry->dwSpeed/1000000);
            SendDlgItemMessageW(hwndDlg, IDC_SPEED, WM_SETTEXT, 0, (LPARAM)szBuffer);
        }
    }
    else
    {
        if (LoadStringW(netshell_hInstance, IDS_FORMAT_GBIT, szFormat, sizeof(szFormat)/sizeof(WCHAR)))
        {
            _swprintf(szBuffer, szFormat, IfEntry->dwSpeed/1000000000);
            SendDlgItemMessageW(hwndDlg, IDC_SPEED, WM_SETTEXT, 0, (LPARAM)szBuffer);
        }
    }

    if (StrFormatByteSizeW(IfEntry->dwInOctets, szBuffer, _countof(szBuffer)))
    {
        SendDlgItemMessageW(hwndDlg, IDC_RECEIVED, WM_SETTEXT, 0, (LPARAM)szBuffer);
    }

    if (StrFormatByteSizeW(IfEntry->dwOutOctets, szBuffer, _countof(szBuffer)))
    {
        SendDlgItemMessageW(hwndDlg, IDC_SEND, WM_SETTEXT, 0, (LPARAM)szBuffer);
    }

#if 0
    Ticks = GetTickCount64();
#else
    Ticks = GetTickCount();
#endif

    DurationSeconds = Ticks / 1000;
    TimeConnected.wSecond = (DurationSeconds % 60);
    TimeConnected.wMinute = (DurationSeconds / 60) % 60;
    TimeConnected.wHour = (DurationSeconds / (60 * 60)) % 24;
    TimeConnected.wDay = DurationSeconds / (60 * 60 * 24);

    if (!GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &TimeConnected, L"HH':'mm':'ss", LocBuffer, sizeof(LocBuffer) / sizeof(LocBuffer[0])))
        return;

    if (!TimeConnected.wDay)
    {
        SendDlgItemMessageW(hwndDlg, IDC_DURATION, WM_SETTEXT, 0, (LPARAM)LocBuffer);
    }
    else
    {
        if (TimeConnected.wDay == 1)
        {
            if (!LoadStringW(netshell_hInstance, IDS_DURATION_DAY, DayBuffer, sizeof(DayBuffer) / sizeof(DayBuffer[0])))
                DayBuffer[0] = L'\0';
        }
        else
        {
            if (!LoadStringW(netshell_hInstance, IDS_DURATION_DAYS, DayBuffer, sizeof(DayBuffer) / sizeof(DayBuffer[0])))
                DayBuffer[0] = L'\0';
        }
        _swprintf(Buffer, DayBuffer, TimeConnected.wDay, LocBuffer);
        SendDlgItemMessageW(hwndDlg, IDC_DURATION, WM_SETTEXT, 0, (LPARAM)Buffer);
    }

}

static VOID
NetShellUpdateTimer(LANSTATUSUI_CONTEXT *pContext)
{
    BOOL bPoll = pContext->hwndDlg != NULL || pContext->dwIfType == IF_TYPE_IEEE80211;

    if (bPoll && !pContext->nIDEvent)
        pContext->nIDEvent = SetTimer(pContext->hwndStatusDlg, NETTIMERID, 1000, NULL);
    else if (!bPoll && pContext->nIDEvent)
    {
        KillTimer(pContext->hwndStatusDlg, pContext->nIDEvent);
        pContext->nIDEvent = 0;
    }
}

VOID
UpdateLanStatus(HWND hwndDlg, LANSTATUSUI_CONTEXT * pContext)
{
    MIB_IFROW IfEntry;
    HICON hIcon, hOldIcon = NULL;
    NOTIFYICONDATAW nid;
    NETCON_PROPERTIES * pProperties = NULL;
    NLM_CONNECTIVITY Conn;
    int nQuality;

    ZeroMemory(&IfEntry, sizeof(IfEntry));
    IfEntry.dwIndex = pContext->dwAdapterIndex;
    if (GetIfEntry(&IfEntry) != NO_ERROR)
    {
        NetShellClearTrayRank(pContext->uID, pContext->hwndStatusDlg);
        return;
    }
    pContext->dwIfType = IfEntry.dwType;
    if (pContext->dwOperStatus != IfEntry.dwOperStatus)
    {
        pContext->dwOperStatus = IfEntry.dwOperStatus;
        RefreshConnectionsFolder();
    }

    if (pContext->Status == (UINT)-1)
    {
        /*
         * On first execution, pContext->dw[In|Out]Octets will be zero while
         * the interface info is already refreshed with non-null data, so a
         * gap is normal and does not correspond to an effective TX or RX packet.
         */
        pContext->dwInOctets = IfEntry.dwInOctets;
        pContext->dwOutOctets = IfEntry.dwOutOctets;
    }

    hIcon = NULL;
    {
        NETCON_PROPERTIES *pProps = NULL;
        GUID guid;
        const GUID *pGuid = NULL;
        UINT nIcon;

        if (pContext->pNet->GetProperties(&pProps) == S_OK && pProps)
        {
            guid = pProps->guidId;
            pGuid = &guid;
            NcFreeNetconProperties(pProps);
        }

        nQuality = (IfEntry.dwType == IF_TYPE_IEEE80211) ? NetShellWifiQuality(pGuid)
                                                         : NS_WIFI_NOINFO;
        Conn = NetShellGetConnectivity(pContext, pGuid);
        nIcon = NetShellTrayIcon(IfEntry.dwType, IfEntry.dwOperStatus, Conn, nQuality);

        if (pContext->Status != nIcon)
        {
            hIcon = (HICON)LoadImage(netshell_hInstance, MAKEINTRESOURCE(nIcon),
                                     IMAGE_ICON, 32, 32, LR_SHARED);
            pContext->Status = nIcon;
        }
    }

    if (hwndDlg && hIcon)
    {
        hOldIcon = (HICON)SendDlgItemMessageW(hwndDlg, IDC_NETSTAT, STM_SETICON, (WPARAM)hIcon, 0);
        if (hOldIcon)
            DestroyIcon(hOldIcon);
    }

    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.uID = pContext->uID;
    nid.hWnd = pContext->hwndStatusDlg;
    nid.uVersion = NOTIFYICON_VERSION;

    if (pContext->pNet->GetProperties(&pProperties) == S_OK)
    {
        if (pProperties->dwCharacter & NCCF_SHOW_ICON)
        {
            nid.uFlags |= NIF_ICON;

            NetShellSetTrayRank(pContext->uID, nid.hWnd,
                                NetShellRankConnection(IfEntry.dwOperStatus, Conn, IfEntry.dwType, nQuality));

            if (pProperties->pszwName)
            {
                if (wcslen(pProperties->pszwName) * sizeof(WCHAR) < sizeof(nid.szTip))
                {
                    nid.uFlags |= NIF_TIP;
                    wcscpy(nid.szTip, pProperties->pszwName);
                }
                else
                {
                    CopyMemory(nid.szTip, pProperties->pszwName, sizeof(nid.szTip) - sizeof(WCHAR));
                    nid.szTip[(sizeof(nid.szTip)/sizeof(WCHAR))-1] = L'\0';
                    nid.uFlags |= NIF_TIP;
                }
            }
        }
        else
        {
            NetShellClearTrayRank(pContext->uID, nid.hWnd);
            nid.uFlags |= NIF_STATE;
            nid.dwState = NIS_HIDDEN;
            nid.dwStateMask = NIS_HIDDEN;

        }
        NcFreeNetconProperties(pProperties);
    }
    else
    {
        NetShellClearTrayRank(pContext->uID, nid.hWnd);
    }

    if (pContext->TrayStatus != pContext->Status || pContext->TrayFlags != nid.uFlags ||
        wcscmp(pContext->TrayTip, nid.szTip) != 0)
    {
        pContext->TrayStatus = pContext->Status;
        pContext->TrayFlags = nid.uFlags;
        wcscpy(pContext->TrayTip, nid.szTip);

        if (nid.uFlags & NIF_ICON)
        {
            nid.hIcon = (HICON)LoadImageW(netshell_hInstance,
                                          MAKEINTRESOURCEW(ShellTrayIconId(netshell_hInstance, pContext->Status)),
                                          IMAGE_ICON,
                                          ShellTrayIconRenderSize(),
                                          ShellTrayIconRenderSize(), 0);
            if (!nid.hIcon)
                nid.uFlags &= ~NIF_ICON;
        }

        Shell_NotifyIconW(NIM_MODIFY, &nid);

        if (nid.uFlags & NIF_ICON)
            DestroyIcon(nid.hIcon);
    }

    pContext->dwInOctets = IfEntry.dwInOctets;
    pContext->dwOutOctets = IfEntry.dwOutOctets;

    if (hwndDlg)
        UpdateLanStatusUiDlg(hwndDlg, &IfEntry, pContext);
}


VOID
InitializeLANStatusUiDlg(HWND hwndDlg, LANSTATUSUI_CONTEXT * pContext)
{
    WCHAR szBuffer[MAX_PATH] = {0};
    NETCON_PROPERTIES * pProperties;

    if (pContext->pNet->GetProperties(&pProperties) != S_OK)
        return;

    if (pProperties->Status == NCS_DISCONNECTED)
        LoadStringW(netshell_hInstance, IDS_STATUS_UNREACHABLE, szBuffer, MAX_PATH);
    else if (pProperties->Status == NCS_MEDIA_DISCONNECTED)
        LoadStringW(netshell_hInstance, IDS_STATUS_DISCONNECTED, szBuffer, MAX_PATH);
    else if (pProperties->Status == NCS_CONNECTING)
        LoadStringW(netshell_hInstance, IDS_STATUS_CONNECTING, szBuffer, MAX_PATH);
    else if (pProperties->Status == NCS_CONNECTED)
         LoadStringW(netshell_hInstance, IDS_STATUS_CONNECTED, szBuffer, MAX_PATH);

    SendDlgItemMessageW(hwndDlg, IDC_STATUS, WM_SETTEXT, 0, (LPARAM)szBuffer);

    pContext->dwInOctets = 0;
    pContext->dwOutOctets = 0;

    /* update adapter info */
    pContext->Status = -1;
    UpdateLanStatus(hwndDlg, pContext);
    NcFreeNetconProperties(pProperties);
}

static
VOID
InsertColumnToListView(
    HWND hDlgCtrl,
    UINT ResId,
    UINT SubItem,
    UINT Size)
{
    WCHAR szBuffer[200];
    LVCOLUMNW lc;

    if (!LoadStringW(netshell_hInstance, ResId, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
        return;

    memset(&lc, 0, sizeof(LV_COLUMN) );
    lc.mask = LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM | LVCF_FMT;
    lc.iSubItem   = SubItem;
    lc.fmt = LVCFMT_FIXED_WIDTH;
    lc.cx         = Size;
    lc.cchTextMax = wcslen(szBuffer);
    lc.pszText    = szBuffer;

    (void)SendMessageW(hDlgCtrl, LVM_INSERTCOLUMNW, SubItem, (LPARAM)&lc);
}

static
VOID
AddIPAddressToListView(
    HWND hDlgCtrl,
    PIP_ADDR_STRING pAddr,
    INT Index)
{
    LVITEMW li;
    PIP_ADDR_STRING pCur;
    WCHAR szBuffer[100];
    UINT SubIndex;

    ZeroMemory(&li, sizeof(LVITEMW));
    li.mask = LVIF_TEXT;
    li.iItem = Index;
    pCur = pAddr;
    SubIndex = 0;

    do
    {
        if (SubIndex)
        {
            ZeroMemory(&li, sizeof(LVITEMW));
            li.mask = LVIF_TEXT;
            li.iItem = Index;
            li.iSubItem = 0;
            li.pszText = (LPWSTR)L"";
            li.iItem = SendMessageW(hDlgCtrl, LVM_INSERTITEMW, 0, (LPARAM)&li);
        }

        if (MultiByteToWideChar(CP_ACP, 0, pCur->IpAddress.String, -1, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
        {
            li.pszText = szBuffer;
            li.iSubItem = 1;
            li.iItem = Index++;
            SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
        }
        SubIndex++;
        pCur = pCur->Next;
    } while (pCur && pCur->IpAddress.String[0]);
}

static
INT
InsertItemToListView(
    HWND hDlgCtrl,
    UINT ResId)
{
    LVITEMW li;
    WCHAR szBuffer[100];

    ZeroMemory(&li, sizeof(LVITEMW));
    li.mask = LVIF_TEXT;
    li.iItem = ListView_GetItemCount(hDlgCtrl);
    if (LoadStringW(netshell_hInstance, ResId, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
    {
        li.pszText = szBuffer;
        return (INT)SendMessageW(hDlgCtrl, LVM_INSERTITEMW, 0, (LPARAM)&li);
    }
    return -1;
}

static
BOOL
tmToStr(
    IN struct tm *pTM,
    OUT LPWSTR szBuffer,
    IN UINT nBufferSize)
{
    SYSTEMTIME st;
    CString strBufferDate;
    CString strBufferTime;
    UINT nCharDate, nCharTime;
    BOOL bResult = FALSE;

    st.wYear = pTM->tm_year + 1900;
    st.wMonth = pTM->tm_mon + 1;
    st.wDay = pTM->tm_mday;
    st.wHour = pTM->tm_hour;
    st.wMinute = pTM->tm_min;
    st.wSecond = pTM->tm_sec;

    /* Check required size before cpy/cat */
    nCharDate = GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, NULL, NULL, 0) + 1;
    nCharTime = GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &st, NULL, NULL, 0) + 1;

    if (GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, NULL, strBufferDate.GetBuffer(nCharDate), nCharDate) &&
        GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &st, NULL, strBufferTime.GetBuffer(nCharTime), nCharTime))
    {
        StringCbCopy(szBuffer, nBufferSize, strBufferDate);
        StringCbCat(szBuffer, nBufferSize, L" ");
        StringCbCat(szBuffer, nBufferSize, strBufferTime);
        bResult = TRUE;
    }
    strBufferDate.ReleaseBuffer();
    strBufferTime.ReleaseBuffer();

    return bResult;
}

INT_PTR
CALLBACK
LANStatusUiDetailsDlg(
    HWND hwndDlg,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam
)
{
    LANSTATUSUI_CONTEXT * pContext;
    LVITEMW li;
    WCHAR szBuffer[100];
    PIP_ADAPTER_INFO pAdapterInfo, pCurAdapter;
    PIP_PER_ADAPTER_INFO pPerAdapter;
    DWORD dwSize;
    HWND hDlgCtrl;
    RECT rect;

    switch (uMsg)
    {
        case WM_INITDIALOG:
            pContext = (LANSTATUSUI_CONTEXT*)lParam;

            hDlgCtrl = GetDlgItem(hwndDlg, IDC_DETAILS);
            ListView_SetExtendedListViewStyleEx(hDlgCtrl, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);

            /* Calculate column width */
            GetClientRect(hDlgCtrl, &rect);
            dwSize = rect.right / 2;

            InsertColumnToListView(hDlgCtrl, IDS_PROPERTY, 0, dwSize);
            InsertColumnToListView(hDlgCtrl, IDS_VALUE, 1, dwSize);

            dwSize = 0;
            pCurAdapter = NULL;
            pAdapterInfo = NULL;
            if (GetAdaptersInfo(NULL, &dwSize) == ERROR_BUFFER_OVERFLOW)
            {
                pAdapterInfo = static_cast<PIP_ADAPTER_INFO>(CoTaskMemAlloc(dwSize));
                if (pAdapterInfo)
                {
                    if (GetAdaptersInfo(pAdapterInfo, &dwSize) == NO_ERROR)
                    {
                        pCurAdapter = pAdapterInfo;
                        while (pCurAdapter && pCurAdapter->Index != pContext->dwAdapterIndex)
                            pCurAdapter = pCurAdapter->Next;

                    }
                }
            }

            ZeroMemory(&li, sizeof(LVITEMW));
            li.mask = LVIF_TEXT;
            li.iSubItem = 1;
            li.pszText = szBuffer;

            if (pCurAdapter)
            {
                li.iItem = InsertItemToListView(hDlgCtrl, IDS_PHYSICAL_ADDRESS);
                if (li.iItem >= 0)
                {
                    _swprintf(szBuffer, L"%02x-%02x-%02x-%02x-%02x-%02x",pCurAdapter->Address[0], pCurAdapter->Address[1],
                              pCurAdapter->Address[2], pCurAdapter->Address[3], pCurAdapter->Address[4], pCurAdapter->Address[5]);
                    SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
                }
                li.iItem = InsertItemToListView(hDlgCtrl, IDS_IP_ADDRESS);
                if (li.iItem >= 0)
                    if (MultiByteToWideChar(CP_ACP, 0, pCurAdapter->IpAddressList.IpAddress.String, -1, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);

                li.iItem = InsertItemToListView(hDlgCtrl, IDS_SUBNET_MASK);
                if (li.iItem >= 0)
                    if (MultiByteToWideChar(CP_ACP, 0, pCurAdapter->IpAddressList.IpMask.String, -1, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);

                li.iItem = InsertItemToListView(hDlgCtrl, IDS_DEF_GATEWAY);
                if (li.iItem >= 0 && pCurAdapter->GatewayList.IpAddress.String[0] != '0')
                {
                    if (MultiByteToWideChar(CP_ACP, 0, pCurAdapter->GatewayList.IpAddress.String, -1, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
                }

                li.iItem = InsertItemToListView(hDlgCtrl, IDS_DHCP_SERVER);
                if (li.iItem >= 0 && pCurAdapter->DhcpServer.IpAddress.String[0] != '0')
                {
                    if (MultiByteToWideChar(CP_ACP, 0, pCurAdapter->DhcpServer.IpAddress.String, -1, szBuffer, sizeof(szBuffer)/sizeof(WCHAR)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
                }

                li.iItem = InsertItemToListView(hDlgCtrl, IDS_LEASE_OBTAINED);
                if (li.iItem >= 0 && pCurAdapter->LeaseObtained != NULL)
                {
                    struct tm *leaseOptained;

                    leaseOptained = localtime(&pCurAdapter->LeaseObtained);

                    if (tmToStr(leaseOptained, szBuffer, _countof(szBuffer)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
                }

                li.iItem = InsertItemToListView(hDlgCtrl, IDS_LEASE_EXPIRES);
                if (li.iItem >= 0 && pCurAdapter->LeaseExpires != NULL)
                {
                    struct tm *leaseExpire;

                    leaseExpire = localtime(&pCurAdapter->LeaseExpires);

                    if (tmToStr(leaseExpire, szBuffer, _countof(szBuffer)))
                        SendMessageW(hDlgCtrl, LVM_SETITEMW, 0, (LPARAM)&li);
                }
            }

            dwSize = 0;
            li.iItem = InsertItemToListView(hDlgCtrl, IDS_DNS_SERVERS);
            if (GetPerAdapterInfo(pContext->dwAdapterIndex, NULL, &dwSize) == ERROR_BUFFER_OVERFLOW)
            {
                pPerAdapter = static_cast<PIP_PER_ADAPTER_INFO>(CoTaskMemAlloc(dwSize));
                if (pPerAdapter)
                {
                    if (GetPerAdapterInfo(pContext->dwAdapterIndex, pPerAdapter, &dwSize) == ERROR_SUCCESS)
                    {
                        if (li.iItem >= 0)
                            AddIPAddressToListView(hDlgCtrl, &pPerAdapter->DnsServerList, li.iItem);
                    }
                    CoTaskMemFree(pPerAdapter);
                }
            }

            if (pCurAdapter)
            {
                li.iItem = InsertItemToListView(hDlgCtrl, IDS_WINS_SERVERS);
                if (pCurAdapter->HaveWins)
                {
                    AddIPAddressToListView(hDlgCtrl, &pCurAdapter->PrimaryWinsServer, li.iItem);
                    AddIPAddressToListView(hDlgCtrl, &pCurAdapter->SecondaryWinsServer, li.iItem+1);
                }
            }

            CoTaskMemFree(pAdapterInfo);
            break;

        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hwndDlg, FALSE);
                break;
            }
    }

    return FALSE;
}

INT_PTR
CALLBACK
LANStatusUiAdvancedDlg(
    HWND hwndDlg,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam)
{
    WCHAR szBuffer[100] = {0};
    PROPSHEETPAGE *page;
    LANSTATUSUI_CONTEXT * pContext;
    DWORD dwIpAddr;


    switch (uMsg)
    {
        case WM_INITDIALOG:
            page = (PROPSHEETPAGE*)lParam;
            pContext = (LANSTATUSUI_CONTEXT*)page->lParam;
            SetWindowLongPtr(hwndDlg, DWLP_USER, (LONG_PTR)pContext);
            if (pContext->DHCPEnabled)
                LoadStringW(netshell_hInstance, IDS_ASSIGNED_DHCP, szBuffer, sizeof(szBuffer)/sizeof(WCHAR));
            else
                LoadStringW(netshell_hInstance, IDS_ASSIGNED_MANUAL, szBuffer, sizeof(szBuffer)/sizeof(WCHAR));

            szBuffer[(sizeof(szBuffer)/sizeof(WCHAR))-1] = L'\0';
            SendDlgItemMessageW(hwndDlg, IDC_DETAILSTYPE, WM_SETTEXT, 0, (LPARAM)szBuffer);


            dwIpAddr = ntohl(pContext->IpAddress);
            _swprintf(szBuffer, L"%u.%u.%u.%u", FIRST_IPADDRESS(dwIpAddr), SECOND_IPADDRESS(dwIpAddr),
                      THIRD_IPADDRESS(dwIpAddr), FOURTH_IPADDRESS(dwIpAddr));
            SendDlgItemMessageW(hwndDlg, IDC_DETAILSIP, WM_SETTEXT, 0, (LPARAM)szBuffer);

            dwIpAddr = ntohl(pContext->SubnetMask);
            _swprintf(szBuffer, L"%u.%u.%u.%u", FIRST_IPADDRESS(dwIpAddr), SECOND_IPADDRESS(dwIpAddr),
                      THIRD_IPADDRESS(dwIpAddr), FOURTH_IPADDRESS(dwIpAddr));
            SendDlgItemMessageW(hwndDlg, IDC_DETAILSSUBNET, WM_SETTEXT, 0, (LPARAM)szBuffer);

            dwIpAddr = ntohl(pContext->Gateway);
            if (dwIpAddr)
            {
                _swprintf(szBuffer, L"%u.%u.%u.%u", FIRST_IPADDRESS(dwIpAddr), SECOND_IPADDRESS(dwIpAddr),
                          THIRD_IPADDRESS(dwIpAddr), FOURTH_IPADDRESS(dwIpAddr));
                SendDlgItemMessageW(hwndDlg, IDC_DETAILSGATEWAY, WM_SETTEXT, 0, (LPARAM)szBuffer);
            }
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_DETAILS)
            {
                pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
                if (pContext)
                {
                    DialogBoxParamW(netshell_hInstance, MAKEINTRESOURCEW(IDD_LAN_NETSTATUSDETAILS), GetParent(hwndDlg),
                                    LANStatusUiDetailsDlg, (LPARAM)pContext);
                }
            }
            break;
        default:
            break;
    }
    return FALSE;
}

VOID
DisableNetworkAdapter(INetConnection * pNet, LANSTATUSUI_CONTEXT * pContext, HWND hwndDlg)
{
    HRESULT hr = pNet->Disconnect();
    if (FAILED_UNEXPECTEDLY(hr))
        return;

    NOTIFYICONDATAW nid;

    PropSheet_PressButton(GetParent(hwndDlg), PSBTN_CANCEL);
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.uID = pContext->uID;
    nid.hWnd = pContext->hwndDlg;
    nid.uFlags = NIF_STATE;
    nid.dwState = NIS_HIDDEN;
    nid.dwStateMask = NIS_HIDDEN;

    Shell_NotifyIconW(NIM_MODIFY, &nid);
}


INT_PTR
CALLBACK
LANStatusUiDlg(
    HWND hwndDlg,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam)
{
    PROPSHEETPAGE *page;
    LANSTATUSUI_CONTEXT * pContext;
    LPPSHNOTIFY lppsn;

    switch (uMsg)
    {
        case WM_INITDIALOG:
            page = (PROPSHEETPAGE*)lParam;
            pContext = (LANSTATUSUI_CONTEXT*)page->lParam;
            pContext->hwndDlg = hwndDlg;
            InitializeLANStatusUiDlg(hwndDlg, pContext);
            SetWindowLongPtr(hwndDlg, DWLP_USER, (LONG_PTR)pContext);
            NetShellUpdateTimer(pContext);
            return TRUE;
        case WM_COMMAND:
            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (LOWORD(wParam) == IDC_STATUS_PROPERTIES)
            {
                if (pContext)
                {
                    ShowNetConnectionProperties(pContext->pNet, GetParent(pContext->hwndDlg));
                    BringWindowToTop(GetParent(pContext->hwndDlg));
                }
                break;
            }
            else if (LOWORD(wParam) == IDC_ENDISABLE)
            {
                DisableNetworkAdapter(pContext->pNet, pContext, hwndDlg);
                break;
            }
        case WM_NOTIFY:
            lppsn = (LPPSHNOTIFY) lParam;
            if (lppsn->hdr.code == PSN_APPLY || lppsn->hdr.code == PSN_RESET)
            {
                pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
                SetWindowLongPtr(hwndDlg, DWLP_MSGRESULT, PSNRET_NOERROR);
                pContext->hwndDlg = NULL;
                NetShellUpdateTimer(pContext);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

static
BOOL
GetAdapterIndexFromNetCfgInstanceId(PIP_ADAPTER_INFO pAdapterInfo, LPWSTR szNetCfg, PDWORD pIndex)
{
    WCHAR szBuffer[50];
    IP_ADAPTER_INFO * pCurrentAdapter;

    pCurrentAdapter = pAdapterInfo;
    while (pCurrentAdapter)
    {
        szBuffer[0] = L'\0';
        if (MultiByteToWideChar(CP_ACP, 0, pCurrentAdapter->AdapterName, -1, szBuffer, sizeof(szBuffer)/sizeof(szBuffer[0])))
        {
            szBuffer[(sizeof(szBuffer)/sizeof(WCHAR))-1] = L'\0';
        }
        if (!_wcsicmp(szBuffer, szNetCfg))
        {
            *pIndex = pCurrentAdapter->Index;
            return TRUE;
        }
        pCurrentAdapter = pCurrentAdapter->Next;
    }
    return FALSE;
}

VOID
InitializePropertyDialog(
    LANSTATUSUI_CONTEXT * pContext,
    NETCON_PROPERTIES * pProperties)
{
    DWORD dwSize, dwAdapterIndex, dwResult;
    LPOLESTR pStr;
    IP_ADAPTER_INFO *pAdapterInfo, *pCurAdapter;

    if (FAILED(StringFromCLSID((CLSID)pProperties->guidId, &pStr)))
    {
        return;
    }

    /* get the IfTable */
    dwSize = 0;
    dwResult = GetAdaptersInfo(NULL, &dwSize);
    if (dwResult!= ERROR_BUFFER_OVERFLOW)
    {
        CoTaskMemFree(pStr);
        return;
    }

    pAdapterInfo = static_cast<PIP_ADAPTER_INFO>(CoTaskMemAlloc(dwSize));
    if (!pAdapterInfo)
    {
        CoTaskMemFree(pAdapterInfo);
        CoTaskMemFree(pStr);
        return;
    }

    if (GetAdaptersInfo(pAdapterInfo, &dwSize) != NO_ERROR)
    {
        CoTaskMemFree(pAdapterInfo);
        CoTaskMemFree(pStr);
        return;
    }

    if (!GetAdapterIndexFromNetCfgInstanceId(pAdapterInfo, pStr, &dwAdapterIndex))
        dwAdapterIndex = pContext->dwAdapterIndex;

    pCurAdapter = pAdapterInfo;
    while (pCurAdapter && pCurAdapter->Index != dwAdapterIndex)
        pCurAdapter = pCurAdapter->Next;
    if (!pCurAdapter)
    {
        CoTaskMemFree(pAdapterInfo);
        CoTaskMemFree(pStr);
        return;
    }


    pContext->IpAddress = inet_addr(pCurAdapter->IpAddressList.IpAddress.String);
    pContext->SubnetMask = inet_addr(pCurAdapter->IpAddressList.IpMask.String);
    pContext->Gateway = inet_addr(pCurAdapter->GatewayList.IpAddress.String);
    pContext->DHCPEnabled = pCurAdapter->DhcpEnabled;
    CoTaskMemFree(pStr);
    CoTaskMemFree(pAdapterInfo);
    pContext->dwAdapterIndex = dwAdapterIndex;
}

static int CALLBACK
PropSheetProc(HWND hwndDlg, UINT uMsg, LPARAM lParam)
{
    // NOTE: This callback is needed to set large icon correctly.
    HICON hIcon;
    switch (uMsg)
    {
        case PSCB_INITIALIZED:
        {
            hIcon = LoadIconW(netshell_hInstance, MAKEINTRESOURCEW(IDI_NET_IDLE));
            SendMessageW(hwndDlg, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
            break;
        }
    }
    return 0;
}

VOID
ShowStatusPropertyDialog(
    LANSTATUSUI_CONTEXT *pContext,
    HWND hwndDlg)
{
    HPROPSHEETPAGE hppages[2];
    PROPSHEETHEADERW pinfo;
    NETCON_PROPERTIES * pProperties = NULL;

    ZeroMemory(&pinfo, sizeof(PROPSHEETHEADERW));
    ZeroMemory(hppages, sizeof(hppages));
    pinfo.dwSize = sizeof(PROPSHEETHEADERW);
    pinfo.dwFlags = PSH_NOCONTEXTHELP | PSH_PROPTITLE | PSH_NOAPPLYNOW |
                    PSH_USEICONID | PSH_USECALLBACK;
    pinfo.phpage = hppages;
    pinfo.hwndParent = hwndDlg;
    pinfo.hInstance = netshell_hInstance;
    pinfo.pszIcon = MAKEINTRESOURCEW(IDI_NET_IDLE);
    pinfo.pfnCallback = PropSheetProc;

    if (pContext->pNet->GetProperties(&pProperties) == S_OK)
    {
        if (pProperties->pszwName)
        {
            pinfo.pszCaption = pProperties->pszwName;
            pinfo.dwFlags |= PSH_PROPTITLE;
        }
        InitializePropertyDialog(pContext, pProperties);
        if (pProperties->MediaType == NCM_LAN && pProperties->Status == NCS_CONNECTED)
        {
            hppages[0] = InitializePropertySheetPage(MAKEINTRESOURCEW(IDD_LAN_NETSTATUS), LANStatusUiDlg, (LPARAM)pContext, NULL);
            if (hppages[0])
               pinfo.nPages++;

            hppages[pinfo.nPages] = InitializePropertySheetPage(MAKEINTRESOURCEW(IDD_LAN_NETSTATUSADVANCED), LANStatusUiAdvancedDlg, (LPARAM)pContext, NULL);
            if (hppages[pinfo.nPages])
               pinfo.nPages++;

            if (pinfo.nPages)
            {
                PropertySheetW(&pinfo);
            }
        }
        else if (pProperties->Status == NCS_MEDIA_DISCONNECTED || pProperties->Status == NCS_DISCONNECTED ||
                 pProperties->Status == NCS_HARDWARE_DISABLED)
        {
            ShowNetConnectionProperties(pContext->pNet, pContext->hwndDlg);
        }

        NcFreeNetconProperties(pProperties);
    }
}

VOID ShowNetworkIconContextMenu(
    _In_ HWND hwndOwner,
    _In_ LANSTATUSUI_CONTEXT *pContext)
{
    if (!pContext || !pContext->pNet)
        return;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu)
        return;

    POINT pt;
    GetCursorPos(&pt);

    SetForegroundWindow(hwndOwner);

    // The context menu items, set to their default values.
    struct
    {
        UINT uID;
        UINT uFlags;
        UINT_PTR uIDNewItem;
    } MenuItems[] =
    {
        {IDS_NET_ACTIVATE, MF_GRAYED, IDM_NETICON_ENABLE},
        {IDS_NET_STATUS, MF_GRAYED, IDM_NETICON_STATUS},
        {IDS_NET_REPAIR, MF_GRAYED, IDM_NETICON_REPAIR},
        {UINT_MAX, 0, 0}, // Separator
        {IDS_NET_OPEN_CONNECTIONS, MF_ENABLED, IDM_NETICON_OPEN_CONNECTIONS},
        {IDS_NET_PROPERTIES, MF_ENABLED | MFS_DEFAULT, IDM_NETICON_PROPERTIES},
    };

    NETCON_PROPERTIES *pProps = NULL;
    HRESULT hr = pContext->pNet->GetProperties(&pProps);
    if (SUCCEEDED(hr) && pProps)
    {
        if (pProps->Status == NCS_HARDWARE_DISABLED || pProps->Status == NCS_DISCONNECTED)
        {
            MenuItems[0].uID = IDS_NET_ACTIVATE;
            MenuItems[0].uFlags = MF_ENABLED | MFS_DEFAULT;
            MenuItems[0].uIDNewItem = IDM_NETICON_ENABLE;
            MenuItems[5].uFlags = MF_ENABLED;
        }
        else
        {
            MenuItems[0].uID = IDS_NET_DEACTIVATE;
            MenuItems[0].uFlags = MF_ENABLED;
            MenuItems[0].uIDNewItem = IDM_NETICON_DISABLE;
        }

        if (pProps->Status == NCS_CONNECTED)
        {
            MenuItems[1].uFlags = MF_ENABLED;
            MenuItems[2].uFlags = MF_ENABLED;
        }
        else if (pProps->Status == NCS_CONNECTING)
        {
            MenuItems[1].uFlags = MF_ENABLED;
            MenuItems[2].uFlags = MF_GRAYED;
        }
        else
        {
            MenuItems[1].uFlags = MF_GRAYED;
            MenuItems[2].uFlags = MF_GRAYED;
        }

        NcFreeNetconProperties(pProps);
        pProps = NULL;
    }
    else
    {
        MenuItems[0].uFlags = MF_GRAYED;
        MenuItems[1].uFlags = MF_GRAYED;
        MenuItems[2].uFlags = MF_GRAYED;
        MenuItems[5].uFlags = MF_GRAYED;
    }

    // Set the "Properties" item as default, if the Network "Enable/Disable" item isn't.
    if (!(MenuItems[0].uFlags & MFS_DEFAULT))
        MenuItems[5].uFlags |= MFS_DEFAULT;

    WCHAR szMenuItem[128];

    for (USHORT i = 0; i < _countof(MenuItems); ++i)
    {
        if (MenuItems[i].uID != UINT_MAX)
        {
            if (LoadStringW(netshell_hInstance, MenuItems[i].uID, szMenuItem, _countof(szMenuItem)))
                AppendMenuW(hMenu, MF_STRING | MenuItems[i].uFlags, MenuItems[i].uIDNewItem, szMenuItem);
        }
        else
        {
            AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        }
    }
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_ENABLE, FALSE, L"plug_connected_20_regular");
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_DISABLE, FALSE, L"plug_disconnected_16_regular");
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_STATUS, FALSE, L"info_16_regular");
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_REPAIR, FALSE, L"wrench_16_regular");
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_OPEN_CONNECTIONS, FALSE, L"globe_20_regular");
    ShellFrame::SetMenuGlyph(hMenu, IDM_NETICON_PROPERTIES, FALSE, L"settings_16_regular");

    TrackPopupMenuEx(hMenu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, hwndOwner, NULL);

    PostMessage(hwndOwner, WM_NULL, 0, 0);

    DestroyMenu(hMenu);
}

HRESULT RepairConnection(INetConnection *pNet, HWND hwndOwner)
{
    SHELL_ErrorBox(hwndOwner, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));

    return E_NOTIMPL;
}

static VOID WINAPI
NetShellInterfaceChanged(PVOID CallerContext, PMIB_IPINTERFACE_ROW Row, MIB_NOTIFICATION_TYPE NotificationType)
{
    PostMessageW((HWND)CallerContext, WM_NETSTATUSCHANGED, 0, 0);
}

static VOID WINAPI
NetShellAddressChanged(PVOID CallerContext, PMIB_UNICASTIPADDRESS_ROW Row, MIB_NOTIFICATION_TYPE NotificationType)
{
    PostMessageW((HWND)CallerContext, WM_NETSTATUSCHANGED, 0, 0);
}

static VOID WINAPI
NetShellRouteChanged(PVOID CallerContext, PMIB_IPFORWARD_ROW2 Row, MIB_NOTIFICATION_TYPE NotificationType)
{
    PostMessageW((HWND)CallerContext, WM_NETSTATUSCHANGED, 0, 0);
}

static VOID
NetShellStartNotify(LANSTATUSUI_CONTEXT *pContext)
{
    HWND hwnd = pContext->hwndStatusDlg;

    NotifyIpInterfaceChange(AF_UNSPEC, NetShellInterfaceChanged, hwnd, FALSE, &pContext->hInterfaceNotify);
    NotifyUnicastIpAddressChange(AF_UNSPEC, NetShellAddressChanged, hwnd, FALSE, &pContext->hAddressNotify);
    NotifyRouteChange2(AF_UNSPEC, NetShellRouteChanged, hwnd, FALSE, &pContext->hRouteNotify);
    NetShellUpdateTimer(pContext);
}

static VOID
NetShellCancelNotify(PHANDLE phNotify)
{
    if (*phNotify)
    {
        CancelMibChangeNotify2(*phNotify);
        *phNotify = NULL;
    }
}

static
INT_PTR
HandleLanStatusMessage(
    HWND hwndDlg,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam)
{
    LANSTATUSUI_CONTEXT * pContext;

    if (ShellTrayColorsChanged(uMsg, lParam))
    {
        pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
        if (pContext)
        {
            pContext->TrayStatus = 0;
            UpdateLanStatus(pContext->hwndDlg, pContext);
        }
        return FALSE;
    }

    switch (uMsg)
    {
        case WM_INITDIALOG:
            pContext = (LANSTATUSUI_CONTEXT *)lParam;
            SetWindowLongPtr(hwndDlg, DWLP_USER, (LONG_PTR)lParam);
            pContext->hwndStatusDlg = hwndDlg;
            return TRUE;

        case WM_DESTROY:
            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (pContext)
            {
                NetShellCancelNotify(&pContext->hInterfaceNotify);
                NetShellCancelNotify(&pContext->hAddressNotify);
                NetShellCancelNotify(&pContext->hRouteNotify);
                NetShellClearTrayRank(pContext->uID, hwndDlg);
            }
            if (pContext && pContext->nIDEvent)
            {
                KillTimer(hwndDlg, pContext->nIDEvent);
                pContext->nIDEvent = 0;
            }
            if (pContext && pContext->pNetworkListManager)
            {
                NetShellUnadviseConnectivity(pContext);
                pContext->pNetworkListManager->Release();
                pContext->pNetworkListManager = NULL;
            }
            SetWindowLongPtr(hwndDlg, DWLP_USER, (LONG_PTR)NULL);
            break;

        case WM_TIMER:
            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (wParam == (WPARAM)pContext->nIDEvent)
            {
                UpdateLanStatus(pContext->hwndDlg, pContext);
                NetShellUpdateTimer(pContext);
            }
            break;

        case WM_NETSTATUSCHANGED:
        {
            MSG Msg;

            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (!pContext)
                break;
            while (PeekMessageW(&Msg, hwndDlg, WM_NETSTATUSCHANGED, WM_NETSTATUSCHANGED, PM_REMOVE))
                ;
            UpdateLanStatus(pContext->hwndDlg, pContext);
            NetShellUpdateTimer(pContext);
            break;
        }

        case WM_SHOWSTATUSDLG:
            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (!pContext)
                break;

            switch (LOWORD(lParam))
            {
                case WM_LBUTTONUP:
                {
                    HWND hwndTaskbar = FindWindowW(L"Shell_TrayWnd", NULL);
                    if (hwndTaskbar &&
                        SendMessageW(hwndTaskbar, WM_USER + 271, 0, 0))
                    {
                        break;
                    }
                }
                case WM_LBUTTONDBLCLK:
                    if (pContext->hwndDlg)
                    {
                        HWND hwndSheet = GetParent(pContext->hwndDlg);
                        if (hwndSheet)
                        {
                           ShowWindow(hwndSheet, SW_RESTORE);
                           SetForegroundWindow(hwndSheet);
                           BringWindowToTop(hwndSheet);
                        }
                    }
                    else
                    {
                        ShowStatusPropertyDialog(pContext, hwndDlg);
                    }
                    break;

                case WM_RBUTTONUP:
                case WM_CONTEXTMENU:
                    ShowNetworkIconContextMenu(hwndDlg, pContext);
                    break;
            }
            break;

        case WM_COMMAND:
        {
            pContext = (LANSTATUSUI_CONTEXT*)GetWindowLongPtr(hwndDlg, DWLP_USER);
            if (!pContext || !pContext->pNet)
                break;

            switch (LOWORD(wParam))
            {
                case IDM_NETICON_ENABLE:
                    pContext->pNet->Connect();
                    UpdateLanStatus(NULL, pContext);
                    break;

                case IDM_NETICON_DISABLE:
                    pContext->pNet->Disconnect();
                    UpdateLanStatus(NULL, pContext);
                    break;

                case IDM_NETICON_STATUS:
                    if (pContext->hwndDlg)
                    {
                        HWND hwndSheet = GetParent(pContext->hwndDlg);
                        if (hwndSheet)
                        {
                            ShowWindow(hwndSheet, SW_RESTORE);
                            SetForegroundWindow(hwndSheet);
                            BringWindowToTop(hwndSheet);
                        }
                    }
                    else
                    {
                        ShowStatusPropertyDialog(pContext, hwndDlg);
                    }
                    break;

                case IDM_NETICON_REPAIR:
                    RepairConnection(pContext->pNet, hwndDlg);
                    break;

                case IDM_NETICON_PROPERTIES:
                    ShowNetConnectionProperties(pContext->pNet, hwndDlg);
                    break;

                case IDM_NETICON_OPEN_CONNECTIONS:
                    ShellExecuteW(hwndDlg, NULL, L"control", L"netconnections", NULL, SW_SHOWNORMAL);
                    break;
            }
            break;
        }
    }
    return FALSE;
}

INT_PTR
CALLBACK
LANStatusDlg(
    HWND hwndDlg,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam)
{
    LANSTATUSUI_CONTEXT *pContext = (LANSTATUSUI_CONTEXT *)GetWindowLongPtrW(hwndDlg, DWLP_USER);
    INT_PTR Result;

    if (!pContext)
        return HandleLanStatusMessage(hwndDlg, uMsg, wParam, lParam);

    pContext->Busy++;
    Result = HandleLanStatusMessage(hwndDlg, uMsg, wParam, lParam);
    pContext->Busy--;
    return Result;
}

NOTIFICATION_ITEM *
CLanStatus::FindTrayConnection(const GUID *pGuid)
{
    NOTIFICATION_ITEM *pItem;

    for (pItem = m_pHead; pItem; pItem = pItem->pNext)
    {
        if (IsEqualGUID(pItem->guidItem, *pGuid))
            return pItem;
    }
    return NULL;
}

UINT
CLanStatus::FreeTrayId()
{
    NOTIFICATION_ITEM *pItem;
    UINT uID;

    for (uID = 1; uID < NETSHELL_MAX_TRAY; uID++)
    {
        for (pItem = m_pHead; pItem && pItem->uID != uID; pItem = pItem->pNext)
            ;
        if (!pItem)
            return uID;
    }
    return 0;
}

BOOL
CLanStatus::RemoveTrayConnection(NOTIFICATION_ITEM *pItem)
{
    LANSTATUSUI_CONTEXT *pContext;
    NOTIFYICONDATAW nid;

    pContext = reinterpret_cast<LANSTATUSUI_CONTEXT *>(GetWindowLongPtrW(pItem->hwndDlg, DWLP_USER));
    if (pContext && pContext->hwndDlg)
        return FALSE;
    if (pContext && pContext->Busy)
    {
        if (m_hwndWatch)
            SetTimer(m_hwndWatch, NETSHELL_REFRESH_TIMER, NETSHELL_REFRESH_DELAY, NULL);
        return FALSE;
    }

    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = pItem->hwndDlg;
    nid.uID = pItem->uID;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    DestroyWindow(pItem->hwndDlg);
    pItem->pNet->Release();
    if (pContext)
        CoTaskMemFree(pContext);
    return TRUE;
}

HRESULT
CLanStatus::EnumerateTrayConnections()
{
    NOTIFYICONDATAW nid;
    HWND hwndDlg;
    CComPtr<INetConnectionManager> pNetConMan;
    CComPtr<IEnumNetConnection> pEnumCon;
    CComPtr<INetConnection> pNetCon;
    NETCON_PROPERTIES* pProps;
    HRESULT hr;
    ULONG Count;
    UINT uID;
    NOTIFICATION_ITEM *pItem, **ppLink;
    LANSTATUSUI_CONTEXT * pContext;

    TRACE("InitializeNetTaskbarNotifications\n");

    for (pItem = m_pHead; pItem; pItem = pItem->pNext)
        pItem->Seen = FALSE;

    /* get an instance to of IConnectionManager */
    hr = CreateConnectionManager(&pNetConMan);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = pNetConMan->EnumConnections(NCME_DEFAULT, &pEnumCon);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    while (TRUE)
    {
        pNetCon.Release();
        hr = pEnumCon->Next(1, &pNetCon, &Count);
        if (hr != S_OK)
            break;

        if (FAILED(AllowImpersonation(pNetCon)) || FAILED(pNetCon->GetProperties(&pProps)))
            continue;
        if (pProps->Status == NCS_DISCONNECTED)
        {
            NcFreeNetconProperties(pProps);
            continue;
        }

        pItem = FindTrayConnection(&pProps->guidId);
        if (pItem)
        {
            pItem->Seen = TRUE;
            pContext = reinterpret_cast<LANSTATUSUI_CONTEXT *>(GetWindowLongPtrW(pItem->hwndDlg, DWLP_USER));
            if (pContext)
                UpdateLanStatus(NULL, pContext);
            NcFreeNetconProperties(pProps);
            continue;
        }

        uID = FreeTrayId();
        if (!uID)
        {
            NcFreeNetconProperties(pProps);
            break;
        }

        TRACE("new connection\n");
        pItem = static_cast<NOTIFICATION_ITEM*>(CoTaskMemAlloc(sizeof(NOTIFICATION_ITEM)));
        if (!pItem)
        {
            NcFreeNetconProperties(pProps);
            break;
        }

        pContext = static_cast<LANSTATUSUI_CONTEXT*>(CoTaskMemAlloc(sizeof(LANSTATUSUI_CONTEXT)));
        if (!pContext)
        {
            CoTaskMemFree(pItem);
            NcFreeNetconProperties(pProps);
            break;
        }

        ZeroMemory(pContext, sizeof(LANSTATUSUI_CONTEXT));
        pContext->uID = uID;
        pContext->pNet = pNetCon;
        pContext->Status = -1;
        pContext->dwAdapterIndex = uID;
        pItem->uID = uID;
        pItem->pNext = NULL;
        pItem->Seen = TRUE;
        pItem->pNet = pNetCon;
        pItem->pNet->AddRef();
        CopyMemory(&pItem->guidItem, &pProps->guidId, sizeof(GUID));
        hwndDlg = CreateDialogParamW(netshell_hInstance, MAKEINTRESOURCEW(IDD_STATUS), NULL, LANStatusDlg, (LPARAM)pContext);
        if (!hwndDlg)
        {
            ERR("CreateDialogParamW failed\n");
            pItem->pNet->Release();
            CoTaskMemFree(pContext);
            CoTaskMemFree(pItem);
            NcFreeNetconProperties(pProps);
            continue;
        }

        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.uID = uID;
        nid.uFlags = NIF_MESSAGE;
        nid.uVersion = NOTIFYICON_VERSION;
        nid.uCallbackMessage = WM_SHOWSTATUSDLG;
        nid.hWnd = hwndDlg;

        {
            NET_LUID Luid;
            NET_IFINDEX IfIndex;

            if (!ConvertInterfaceGuidToLuid(&pProps->guidId, &Luid) &&
                !ConvertInterfaceLuidToIndex(&Luid, &IfIndex))
            {
                pContext->dwAdapterIndex = IfIndex;
            }
            nid.dwState = NIS_HIDDEN;
            nid.dwStateMask = NIS_HIDDEN;
            nid.uFlags |= NIF_STATE;
            nid.hIcon = (HICON)LoadImage(netshell_hInstance,
                                         MAKEINTRESOURCE(ShellTrayIconId(netshell_hInstance, NetShellTrayIcon(
                                             IF_TYPE_ETHERNET_CSMACD,
                                             pProps->Status == NCS_CONNECTED ?
                                                 MIB_IF_OPER_STATUS_CONNECTED :
                                                 MIB_IF_OPER_STATUS_DISCONNECTED,
                                             NetShellGetConnectivity(pContext, &pProps->guidId),
                                             NS_WIFI_NOINFO))),
                                         IMAGE_ICON,
                                         ShellTrayIconRenderSize(),
                                         ShellTrayIconRenderSize(), 0);

            if (nid.hIcon)
                nid.uFlags |= NIF_ICON;

            if (pProps->pszwName)
            {
                if (wcslen(pProps->pszwName) * sizeof(WCHAR) < sizeof(nid.szTip))
                {
                    wcscpy(nid.szTip, pProps->pszwName);
                }
                else
                {
                    CopyMemory(nid.szTip, pProps->pszwName, sizeof(nid.szTip) - sizeof(WCHAR));
                    nid.szTip[_countof(nid.szTip) - 1] = L'\0';
                }
                nid.uFlags |= NIF_TIP;
            }
            NcFreeNetconProperties(pProps);
        }
        pContext->hwndStatusDlg = hwndDlg;
        pItem->hwndDlg = hwndDlg;

        TRACE("LanStatus tray icon %u state %lu flags %lx icon %p\n", nid.uID, nid.dwState, nid.uFlags, nid.hIcon);
        if (Shell_NotifyIconW(NIM_ADD, &nid))
        {
            for (ppLink = &m_pHead; *ppLink; ppLink = &(*ppLink)->pNext)
                ;
            *ppLink = pItem;
            UpdateLanStatus(NULL, pContext);
            NetShellStartNotify(pContext);
        }
        else
        {
            ERR("Shell_NotifyIconW failed\n");
            DestroyWindow(hwndDlg);
            pItem->pNet->Release();
            CoTaskMemFree(pContext);
            CoTaskMemFree(pItem);
        }

        if (nid.uFlags & NIF_ICON)
            DestroyIcon(nid.hIcon);
    }

    if (hr == S_FALSE)
    {
        for (ppLink = &m_pHead; *ppLink;)
        {
            pItem = *ppLink;
            if (pItem->Seen || !RemoveTrayConnection(pItem))
            {
                ppLink = &pItem->pNext;
                continue;
            }
            *ppLink = pItem->pNext;
            CoTaskMemFree(pItem);
        }
    }

    m_lpNetMan = pNetConMan;
    return S_OK;
}

HRESULT
CLanStatus::ShowStatusDialogByCLSID(const GUID *pguidCmdGroup)
{
    NOTIFICATION_ITEM *pItem;

    pItem = m_pHead;
    while (pItem)
    {
        if (IsEqualGUID(pItem->guidItem, *pguidCmdGroup))
        {
            SendMessageW(pItem->hwndDlg, WM_SHOWSTATUSDLG, 0, WM_LBUTTONDBLCLK);
            return S_OK;
        }
        pItem = pItem->pNext;
    }

    ERR("not found\n");
    return E_FAIL;
}

HRESULT
WINAPI
CLanStatus::QueryStatus(
    const GUID *pguidCmdGroup,
    ULONG cCmds,
    OLECMD *prgCmds,
    OLECMDTEXT *pCmdText)
{
    MessageBoxW(NULL, pCmdText->rgwz, L"IOleCommandTarget_fnQueryStatus", MB_OK);
    return E_NOTIMPL;
}

HRESULT
WINAPI
CLanStatus::Exec(
    const GUID *pguidCmdGroup,
    DWORD nCmdID,
    DWORD nCmdexecopt,
    VARIANT *pvaIn,
    VARIANT *pvaOut)
{
    if (pguidCmdGroup)
    {
        if (IsEqualGUID(*pguidCmdGroup, CGID_ShellServiceObject))
        {
            return InitializeNetTaskbarNotifications();
        }
        else
        {
            /* invoke status dialog */
            return ShowStatusDialogByCLSID(pguidCmdGroup);
        }
    }
    return S_OK;
}
