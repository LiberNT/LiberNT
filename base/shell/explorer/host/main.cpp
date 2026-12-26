/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explorer process entry: runs the shell, or opens a folder window when a shell already runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <browseui_undoc.h>
#include <inputswitch_undoc.h>

#define WINLOGON_KEY L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"

HINSTANCE hExplorerInstance;
HANDLE hProcessHeap;
HKEY hkExplorer;

static CComModule ExplorerModule;
static CAtlWinModule ExplorerWinModule;

BEGIN_OBJECT_MAP(ExplorerObjects)
END_OBJECT_MAP()

static IShellWindows *g_pShellWindows = NULL;
static DWORD g_dwShellWindowsCookie = 0;

class CShellWindowsClassFactory : public IClassFactory
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory))
        {
            *ppv = static_cast<IClassFactory *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHOD_(ULONG, AddRef)() override
    {
        return 2;
    }

    STDMETHOD_(ULONG, Release)() override
    {
        return 1;
    }

    STDMETHOD(CreateInstance)(IUnknown *pUnkOuter, REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (pUnkOuter)
            return CLASS_E_NOAGGREGATION;
        if (!g_pShellWindows)
            return E_UNEXPECTED;
        return g_pShellWindows->QueryInterface(riid, ppv);
    }

    STDMETHOD(LockServer)(BOOL fLock) override
    {
        return S_OK;
    }
};

static CShellWindowsClassFactory g_ShellWindowsClassFactory;

static VOID
RegisterShellWindows(VOID)
{
    typedef HRESULT (WINAPI *PFN_DLLGETCLASSOBJECT)(REFCLSID, REFIID, LPVOID *);
    HMODULE hShell32 = GetModuleHandleW(L"shell32.dll");
    PFN_DLLGETCLASSOBJECT pfnGetClassObject =
        hShell32 ? (PFN_DLLGETCLASSOBJECT)GetProcAddress(hShell32, "DllGetClassObject") : NULL;
    CComPtr<IClassFactory> pFactory;

    if (!pfnGetClassObject ||
        FAILED(pfnGetClassObject(CLSID_ShellWindows, IID_PPV_ARG(IClassFactory, &pFactory))) ||
        FAILED(pFactory->CreateInstance(NULL, IID_PPV_ARG(IShellWindows, &g_pShellWindows))))
    {
        return;
    }

    if (FAILED(CoRegisterClassObject(CLSID_ShellWindows, &g_ShellWindowsClassFactory, CLSCTX_LOCAL_SERVER,
                                     REGCLS_MULTIPLEUSE, &g_dwShellWindowsCookie)))
    {
        g_pShellWindows->Release();
        g_pShellWindows = NULL;
        g_dwShellWindowsCookie = 0;
    }
}

static VOID
RevokeShellWindows(VOID)
{
    if (g_dwShellWindowsCookie)
    {
        CoRevokeClassObject(g_dwShellWindowsCookie);
        g_dwShellWindowsCookie = 0;
    }
    if (g_pShellWindows)
    {
        g_pShellWindows->Release();
        g_pShellWindows = NULL;
    }
}

static BOOL
ReadShellSetting(HKEY Root, LPWSTR Shell, DWORD Size)
{
    return RegGetValueW(Root, WINLOGON_KEY, L"Shell", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, Shell, &Size) ==
           ERROR_SUCCESS;
}

static BOOL
IsConfiguredShell(VOID)
{
    WCHAR Shell[MAX_PATH], Self[MAX_PATH];
    LPWSTR ShellName, SelfName;
    DWORD Length;

    if (!ReadShellSetting(HKEY_CURRENT_USER, Shell, sizeof(Shell)) &&
        !ReadShellSetting(HKEY_LOCAL_MACHINE, Shell, sizeof(Shell)))
    {
        return TRUE;
    }
    PathRemoveArgsW(Shell);
    PathUnquoteSpacesW(Shell);
    Length = GetModuleFileNameW(NULL, Self, _countof(Self));
    if (Length == 0 || Length >= _countof(Self))
        return TRUE;
    ShellName = PathFindFileNameW(Shell);
    SelfName = PathFindFileNameW(Self);
    PathRemoveExtensionW(ShellName);
    PathRemoveExtensionW(SelfName);
    return !lstrcmpiW(ShellName, SelfName);
}

static VOID
SignalShellReady(VOID)
{
    static const LPCWSTR Names[] = { L"msgina: ShellReadyEvent", L"Global\\msgina: ShellReadyEvent" };
    HANDLE Event;
    UINT Index;

    for (Index = 0; Index < _countof(Names); Index++)
    {
        Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, Names[Index]);
        if (Event)
        {
            SetEvent(Event);
            CloseHandle(Event);
            return;
        }
    }
}

static BOOL
HideMinimizedWindows(MINIMIZEDMETRICS *Saved)
{
    MINIMIZEDMETRICS Metrics = { sizeof(Metrics) };

    if (!SystemParametersInfoW(SPI_GETMINIMIZEDMETRICS, sizeof(Metrics), &Metrics, 0))
        return FALSE;
    *Saved = Metrics;
    Metrics.iArrange |= ARW_HIDE;
    return SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(Metrics), &Metrics, 0);
}

static INT
RunShell(VOID)
{
    MINIMIZEDMETRICS Minimized = { sizeof(Minimized) };
    ITrayWindow *Tray = NULL;
    HANDLE Desktop;
    BOOL Hidden;
    HRESULT hr;

    hr = OleInitialize(NULL);
    if (FAILED(hr))
        return 1;
    Hidden = HideMinimizedWindows(&Minimized);
    g_TaskbarSettings.Load();
    Autostart_RunMachineOnce();

    if (FAILED(CreateTrayWindow(&Tray)) || !Tray)
    {
        OleUninitialize();
        return 1;
    }
    Tray->AddRef();
    Desktop = DesktopCreateWindow(Tray);
    ShellDDEInit(TRUE);
    RegisterShellWindows();
    SignalShellReady();
    StartInputIndicator();
    Autostart_Begin();

    TrayMessageLoop(Tray);

    RevokeShellWindows();
    ShellDDEInit(FALSE);
    DesktopDestroyShellWindow(Desktop);
    Tray->Release();
    if (Hidden)
        SystemParametersInfoW(SPI_SETMINIMIZEDMETRICS, sizeof(Minimized), &Minimized, 0);
    OleUninitialize();
    return 0;
}

static INT
OpenFolderWindow(VOID)
{
    EXPLORER_CMDLINE_PARSE_RESULTS Results;
    BOOL Opened = FALSE;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ZeroMemory(&Results, sizeof(Results));
    if (SHExplorerParseCmdLine(&Results))
        Opened = SHCreateFromDesktop(&Results);
    ILFree(Results.pidlPath);
    ILFree(Results.pidlRoot);
    if (SUCCEEDED(hr))
        OleUninitialize();
    return Opened ? 0 : 1;
}

INT WINAPI
wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, INT nCmdShow)
{
    INT Result;

    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    /* The shell consumes physical system metrics and must opt out of DPI virtualization before it creates windows */
    if (!IsProcessDPIAware())
        SetProcessDPIAware();
    hExplorerInstance = hInstance;
    hProcessHeap = GetProcessHeap();
    ExplorerModule.Init(ExplorerObjects, hInstance, NULL);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer", 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &hkExplorer, NULL) != ERROR_SUCCESS)
    {
        hkExplorer = NULL;
    }

    if (!GetShellWindow() && IsConfiguredShell())
        Result = RunShell();
    else
        Result = OpenFolderWindow();

    if (hkExplorer)
        RegCloseKey(hkExplorer);
    ExplorerModule.Term();
    return Result;
}
