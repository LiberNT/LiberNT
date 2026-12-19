/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/shellext/stobject/csystray.h
 * PURPOSE:     Systray shell service object
 * PROGRAMMERS: Robert Naumann
 *              David Quintana <gigaherz@gmail.com>
 *              Shriraj Sawant a.k.a SR13 <sr.official@hotmail.com>
 */

#pragma once

extern const GUID CLSID_SysTray;

static inline HICON StoLoadTrayIcon(_In_ HINSTANCE hInstance, _In_ UINT nId)
{
    static const struct
    {
        UINT nId;
        LPCWSTR pszName;
    } Names[] =
    {
        { IDI_VOLUME, L"tray-volume" },
        { IDI_VOLUME1, L"tray-volume" },
        { IDI_VOLUME3, L"tray-volume" },
        { IDI_VOLUME0, L"tray-volume-silent" },
        { IDI_VOLMUTE, L"tray-volume-muted" },
        { IDI_BLUETOOTH, L"tray-bluetooth" },
        { IDI_BATTCAP0, L"tray-battery-0" },
        { IDI_BATTCAP1, L"tray-battery-25" },
        { IDI_BATTCAP2, L"tray-battery-50" },
        { IDI_BATTCAP3, L"tray-battery-75" },
        { IDI_BATTCAP4, L"tray-battery-100" },
        { IDI_BATTCHA0, L"tray-battery-charging" },
        { IDI_BATTCHA1, L"tray-battery-charging" },
        { IDI_BATTCHA2, L"tray-battery-charging" },
        { IDI_BATTCHA3, L"tray-battery-charging" },
        { IDI_BATTCHA4, L"tray-battery-charging" },
    };
    LPCWSTR pszName = NULL;

    for (UINT i = 0; i < _countof(Names) && !pszName; i++)
    {
        if (Names[i].nId == nId)
            pszName = Names[i].pszName;
    }
    return ShellLoadTrayIcon(hInstance, nId, pszName);
}


typedef CWinTraits <
    WS_POPUP | WS_DLGFRAME | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
    WS_EX_LEFT | WS_EX_LTRREADING | WS_EX_RIGHTSCROLLBAR | WS_EX_PALETTEWINDOW
> CMessageWndClass;

class CSysTray :
    public CComCoClass<CSysTray, &CLSID_SysTray>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl<CSysTray, CWindow, CMessageWndClass>,
    public IOleCommandTarget
{
    CComPtr<IOleCommandTarget> pctNetShell;

    // TODO: keep icon handlers here

    DWORD dwServicesEnabled;
    UINT wm_SHELLHOOK;

    static DWORD WINAPI s_SysTrayThreadProc(PVOID param);
    HRESULT SysTrayMessageLoop();
    HRESULT SysTrayThreadProc();
    HRESULT CreateSysTrayThread();
    HRESULT DestroySysTrayWindow();

    HRESULT InitIcons();
    HRESULT ShutdownIcons();
    HRESULT UpdateIcons();
    HRESULT ProcessIconMessage(UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult);

    HRESULT InitNetShell();
    HRESULT ShutdownNetShell();

    VOID GetServicesEnabled();

public:
    HRESULT NotifyIcon(INT code, UINT uId, HICON hIcon, LPCWSTR szTip, DWORD dwstate = 0);

    HWND GetHWnd() { return m_hWnd; }

    VOID EnableService(DWORD dwServiceFlag, BOOL bEnable);
    BOOL IsServiceEnabled(DWORD dwServiceFlag);
    void ConfigurePollTimer();

    static void RunDll(PCSTR Dll, PCSTR Parameters);
    static void RunAccessCpl(PCSTR Parameters);

protected:
    BOOL ProcessWindowMessage(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult, DWORD dwMsgMapID = 0) override;

public:
    CSysTray();
    virtual ~CSysTray();

    // *** IOleCommandTarget methods ***
    virtual HRESULT STDMETHODCALLTYPE QueryStatus(const GUID *pguidCmdGroup, ULONG cCmds, OLECMD prgCmds [], OLECMDTEXT *pCmdText) override;
    virtual HRESULT STDMETHODCALLTYPE Exec(const GUID *pguidCmdGroup, DWORD nCmdID, DWORD nCmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut) override;

    DECLARE_WND_CLASS_EX(_T("SystemTray_Main"), CS_GLOBALCLASS, COLOR_3DFACE)

    DECLARE_REGISTRY_RESOURCEID(IDR_SYSTRAY)
    DECLARE_NOT_AGGREGATABLE(CSysTray)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CSysTray)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
    END_COM_MAP()

};
