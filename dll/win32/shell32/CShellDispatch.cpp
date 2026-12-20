/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell automation object (Shell.Application)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "prop.h"
#include "winsvc.h"

EXTERN_C DWORD WINAPI SHGetRestriction(LPCWSTR lpSubKey, LPCWSTR lpSubName, LPCWSTR lpValue);

#define SHELL_SAFETY_OPTIONS (INTERFACESAFE_FOR_UNTRUSTED_CALLER | INTERFACESAFE_FOR_UNTRUSTED_DATA)
#define TRAYCMD_WINDOWS_SECURITY 5001

static HRESULT
SendTrayCommand(_In_ UINT Command)
{
    HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);

    if (!hTray || !PostMessageW(hTray, WM_COMMAND, Command, 0))
        return S_FALSE;
    return S_OK;
}

static BOOL
IsMissingArgument(_In_ const VARIANT *pv)
{
    return V_VT(pv) == VT_ERROR && V_ERROR(pv) == DISP_E_PARAMNOTFOUND;
}

static PCWSTR
VariantAsString(_In_ VARIANT *pv, _Inout_ CComVariant &Converted)
{
    if (FAILED(Converted.ChangeType(VT_BSTR, pv)))
        return NULL;
    return V_BSTR(&Converted);
}

static HRESULT
OpenItem(_In_ VARIANT *pvDir, _In_opt_ PCWSTR Verb)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    SHELLEXECUTEINFOW Info = { sizeof(Info) };

    if (VariantToIdlist(pvDir, &Pidl) != S_OK)
        return S_FALSE;

    Info.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_DDEWAIT;
    Info.lpVerb = Verb;
    Info.nShow = SW_SHOW;
    Info.lpIDList = Pidl;
    return ShellExecuteExW(&Info) ? S_OK : S_FALSE;
}

static HRESULT
OpenServiceHandle(_In_ PCWSTR ServiceName, _In_ DWORD Access, _Out_ SC_HANDLE *phService)
{
    SC_HANDLE hManager;
    DWORD Error = ERROR_SUCCESS;

    *phService = NULL;
    hManager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hManager)
        return HRESULT_FROM_WIN32(GetLastError());

    *phService = OpenServiceW(hManager, ServiceName, Access);
    if (!*phService)
        Error = GetLastError();
    CloseServiceHandle(hManager);
    return HRESULT_FROM_WIN32(Error);
}

static BOOL
IsPersistentRequest(_In_ const VARIANT *pv)
{
    return V_VT(pv) == VT_BOOL && V_BOOL(pv) != VARIANT_FALSE;
}

static HRESULT
ChangeServiceState(_In_ PCWSTR ServiceName, _In_ BOOL Start, _In_ BOOL Persistent)
{
    SERVICE_STATUS Status;
    SC_HANDLE hService;
    DWORD Access;
    DWORD Error;
    HRESULT hr;
    BOOL Done;

    Access = Start ? SERVICE_START : SERVICE_STOP;
    if (Persistent)
        Access |= SERVICE_CHANGE_CONFIG;

    hr = OpenServiceHandle(ServiceName, Access, &hService);
    if (FAILED(hr))
        return hr;
    ASSERT(hService);

    if (Start)
        Done = StartServiceW(hService, 0, NULL);
    else
        Done = ControlService(hService, SERVICE_CONTROL_STOP, &Status);
    Error = Done ? ERROR_SUCCESS : GetLastError();

    if (Done)
        hr = S_OK;
    else if (Error == (Start ? ERROR_SERVICE_ALREADY_RUNNING : ERROR_SERVICE_NOT_ACTIVE))
        hr = S_FALSE;
    else
        hr = HRESULT_FROM_WIN32(Error);

    if (SUCCEEDED(hr) && Persistent)
    {
        ChangeServiceConfigW(hService, SERVICE_NO_CHANGE, Start ? SERVICE_AUTO_START : SERVICE_DEMAND_START,
                             SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    }

    CloseServiceHandle(hService);
    return hr;
}

static HRESULT
ReportServiceResult(_In_ HRESULT hr, _Out_ VARIANT *pSuccess)
{
    V_VT(pSuccess) = VT_BOOL;
    V_BOOL(pSuccess) = hr == S_OK ? VARIANT_TRUE : VARIANT_FALSE;
    return hr == S_OK ? S_OK : S_FALSE;
}

CShellDispatch::CShellDispatch() :
    m_SafetyOptions(0)
{
}

HRESULT CShellDispatch::Initialize()
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::get_Application(IDispatch **ppid)
{
    if (!ppid)
        return E_INVALIDARG;

    *ppid = static_cast<IDispatch *>(this);
    AddRef();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::get_Parent(IDispatch **ppid)
{
    if (!ppid)
        return S_OK;

    *ppid = static_cast<IDispatch *>(this);
    AddRef();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::NameSpace(VARIANT vDir, Folder **ppsdf)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComVariant Number;
    VARIANT *pDir;
    HRESULT hr;

    if (!ppsdf)
        return E_POINTER;
    *ppsdf = NULL;

    pDir = VariantDerefVariant(&vDir);
    if (V_VT(pDir) == VT_I2)
    {
        hr = Number.ChangeType(VT_I4, pDir);
        if (FAILED(hr))
            return hr;
        pDir = &Number;
    }

    if (FAILED(VariantToIdlist(pDir, &Pidl)))
        return S_FALSE;

    return CFolder::CreateInstance(Pidl, NULL, IID_PPV_ARG(Folder, ppsdf));
}

HRESULT STDMETHODCALLTYPE CShellDispatch::BrowseForFolder(LONG Hwnd, BSTR Title, LONG Options, VARIANT RootFolder, Folder **ppsdf)
{
    CComHeapPtr<ITEMIDLIST> Root;
    CComHeapPtr<ITEMIDLIST> Selection;
    BROWSEINFOW Info = { };

    if (!ppsdf)
        return E_POINTER;
    *ppsdf = NULL;

    Info.hwndOwner = static_cast<HWND>(LongToHandle(Hwnd));
    Info.lpszTitle = Title;
    Info.ulFlags = Options | BIF_NEWDIALOGSTYLE;
    if (!IsMissingArgument(&RootFolder) && VariantToIdlist(&RootFolder, &Root) == S_OK)
        Info.pidlRoot = Root;

    Selection.Attach(SHBrowseForFolderW(&Info));
    if (!Selection)
        return S_FALSE;

    return CFolder::CreateInstance(Selection, static_cast<IDispatch *>(this), IID_PPV_ARG(Folder, ppsdf));
}

HRESULT STDMETHODCALLTYPE CShellDispatch::Windows(IDispatch **ppid)
{
    return CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, IID_PPV_ARG(IDispatch, ppid));
}

HRESULT STDMETHODCALLTYPE CShellDispatch::Open(VARIANT vDir)
{
    return OpenItem(&vDir, NULL);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::Explore(VARIANT vDir)
{
    return OpenItem(&vDir, L"explore");
}

HRESULT STDMETHODCALLTYPE CShellDispatch::MinimizeAll()
{
    return SendTrayCommand(TRAYCMD_MINIMIZE_ALL);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::UndoMinimizeALL()
{
    return SendTrayCommand(TRAYCMD_RESTORE_ALL);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::FileRun()
{
    return SendTrayCommand(TRAYCMD_RUN_DIALOG);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::CascadeWindows()
{
    return SendTrayCommand(TRAYCMD_CASCADE);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::TileVertically()
{
    return SendTrayCommand(TRAYCMD_TILE_V);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::TileHorizontally()
{
    return SendTrayCommand(TRAYCMD_TILE_H);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ShutdownWindows()
{
    ExitWindowsDialog(NULL);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::Suspend()
{
    return SendTrayCommand(TRAYCMD_SUSPEND);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::EjectPC()
{
    return SendTrayCommand(TRAYCMD_EJECT);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::SetTime()
{
    return SendTrayCommand(TRAYCMD_DATE_AND_TIME);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::TrayProperties()
{
    return SendTrayCommand(TRAYCMD_TASKBAR_PROPERTIES);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::Help()
{
    return SendTrayCommand(TRAYCMD_HELP_AND_SUPPORT);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::FindFiles()
{
    return SendTrayCommand(TRAYCMD_SEARCH_FILES);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::FindComputer()
{
    return SendTrayCommand(TRAYCMD_SEARCH_COMPUTERS);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::RefreshMenu()
{
    C_ASSERT(FCIDM_CABINET_REFRESH == TRAYCMD_REFRESH_MENU);
    return SendTrayCommand(TRAYCMD_REFRESH_MENU);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ControlPanelItem(BSTR bstrDir)
{
    if (!bstrDir)
        return E_INVALIDARG;

    ShellExecuteW(NULL, NULL, bstrDir, NULL, NULL, SW_SHOWNORMAL);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::IsRestricted(BSTR Group, BSTR Restriction, LONG *plRestrictValue)
{
    if (!plRestrictValue)
        return E_INVALIDARG;

    *plRestrictValue = SHGetRestriction(NULL, Group, Restriction);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ShellExecute(BSTR File, VARIANT vArgs, VARIANT vDir, VARIANT vOperation, VARIANT vShow)
{
    CComVariant Args, Directory, Operation, Show;
    INT ShowCommand = SW_SHOW;
    HINSTANCE hResult;

    if (SUCCEEDED(Show.ChangeType(VT_I4, &vShow)))
        ShowCommand = V_I4(&Show);

    hResult = ShellExecuteW(NULL, VariantAsString(&vOperation, Operation), File,
                            VariantAsString(&vArgs, Args), VariantAsString(&vDir, Directory), ShowCommand);
    return reinterpret_cast<ULONG_PTR>(hResult) > 32 ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::FindPrinter(BSTR Name, BSTR Location, BSTR Model)
{
    /* TODO: open the printer search of the directory service */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::GetSystemInformation(BSTR Name, VARIANT *pv)
{
    static const struct
    {
        PCWSTR Name;
        DWORD OsFeature;
    } OsQueries[] =
    {
        { L"IsOS_Professional", OS_PROFESSIONAL },
        { L"IsOS_Personal", OS_HOME },
        { L"IsOS_DomainMember", OS_DOMAINMEMBER },
    };
    SIZE_T i;

    if (!Name || !pv)
        return E_INVALIDARG;

    if (!_wcsicmp(Name, L"ProcessorArchitecture"))
    {
        SYSTEM_INFO Info;

        GetSystemInfo(&Info);
        V_VT(pv) = VT_I4;
        V_I4(pv) = Info.wProcessorArchitecture;
        return S_OK;
    }

    if (!_wcsicmp(Name, L"ProcessorSpeed"))
    {
        DWORD Speed;
        DWORD Size = sizeof(Speed);

        V_VT(pv) = VT_EMPTY;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Hardware\\Description\\System\\CentralProcessor\\0", L"~MHz",
                         RRF_RT_REG_DWORD, NULL, &Speed, &Size) != ERROR_SUCCESS)
        {
            return S_FALSE;
        }
        V_VT(pv) = VT_I4;
        V_I4(pv) = Speed;
        return S_OK;
    }

    if (!_wcsicmp(Name, L"PhysicalMemoryInstalled"))
    {
        MEMORYSTATUSEX Memory = { sizeof(Memory) };

        GlobalMemoryStatusEx(&Memory);
        V_VT(pv) = VT_UI8;
        V_UI8(pv) = Memory.ullTotalPhys;
        return S_OK;
    }

    for (i = 0; i < _countof(OsQueries); i++)
    {
        if (!_wcsicmp(Name, OsQueries[i].Name))
        {
            V_VT(pv) = VT_BOOL;
            V_BOOL(pv) = IsOS(OsQueries[i].OsFeature) ? VARIANT_TRUE : VARIANT_FALSE;
            return S_OK;
        }
    }

    /* TODO: DirectoryServiceAvailable, DoubleClickTime and ProcessorLevel */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ServiceStart(BSTR ServiceName, VARIANT Persistent, VARIANT *pSuccess)
{
    if (!pSuccess)
        return E_INVALIDARG;

    return ReportServiceResult(ChangeServiceState(ServiceName, TRUE, IsPersistentRequest(&Persistent)), pSuccess);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ServiceStop(BSTR ServiceName, VARIANT Persistent, VARIANT *pSuccess)
{
    if (!pSuccess)
        return E_INVALIDARG;

    return ReportServiceResult(ChangeServiceState(ServiceName, FALSE, IsPersistentRequest(&Persistent)), pSuccess);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::IsServiceRunning(BSTR ServiceName, VARIANT *pRunning)
{
    SERVICE_STATUS_PROCESS Status;
    SC_HANDLE hService;
    DWORD Needed;

    if (!pRunning)
        return E_INVALIDARG;

    V_VT(pRunning) = VT_BOOL;
    V_BOOL(pRunning) = VARIANT_FALSE;

    if (!ServiceName || FAILED(OpenServiceHandle(ServiceName, SERVICE_QUERY_STATUS, &hService)))
        return S_OK;
    ASSERT(hService);

    if (QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE *>(&Status),
                             sizeof(Status), &Needed) &&
        Status.dwCurrentState == SERVICE_RUNNING)
    {
        V_BOOL(pRunning) = VARIANT_TRUE;
    }

    CloseServiceHandle(hService);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::CanStartStopService(BSTR ServiceName, VARIANT *pCanStartStop)
{
    SC_HANDLE hService;
    HRESULT hr;

    if (!pCanStartStop)
        return E_INVALIDARG;

    hr = OpenServiceHandle(ServiceName, SERVICE_START | SERVICE_STOP, &hService);
    if (SUCCEEDED(hr))
        CloseServiceHandle(hService);

    V_VT(pCanStartStop) = VT_BOOL;
    V_BOOL(pCanStartStop) = hr == S_OK ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ShowBrowserBar(BSTR bstrClsid, VARIANT bShow, VARIANT *pSuccess)
{
    /* TODO: show or hide the explorer bar of the active browser window */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::AddToRecent(VARIANT varFile, BSTR bstrCategory)
{
    CComHeapPtr<ITEMIDLIST> Pidl;

    if (VariantToIdlist(&varFile, &Pidl) != S_OK)
        return S_FALSE;

    SHAddToRecentDocs(SHARD_PIDL, Pidl);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::WindowsSecurity()
{
    return SendTrayCommand(TRAYCMD_WINDOWS_SECURITY);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ToggleDesktop()
{
    return SendTrayCommand(TRAYCMD_TOGGLE_DESKTOP);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::ExplorerPolicy(BSTR bstrPolicyName, VARIANT *pValue)
{
    /* TODO: read the named Explorer policy value */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::GetSetting(LONG lSetting, VARIANT_BOOL *pResult)
{
    SHELLSTATE State = { };
    BOOL Value;

    if (!pResult)
        return E_INVALIDARG;

    SHGetSetSettings(&State, lSetting, FALSE);
    switch (lSetting)
    {
        case SSF_SHOWALLOBJECTS:
            Value = State.fShowAllObjects;
            break;
        case SSF_SHOWEXTENSIONS:
            Value = State.fShowExtensions;
            break;
        case SSF_SHOWSYSFILES:
            Value = State.fShowSysFiles;
            break;
        case SSF_DONTPRETTYPATH:
            Value = State.fDontPrettyPath;
            break;
        case SSF_NOCONFIRMRECYCLE:
            Value = State.fNoConfirmRecycle;
            break;
        case SSF_SHOWSUPERHIDDEN:
            Value = State.fShowSuperHidden;
            break;
        case SSF_SEPPROCESS:
            Value = State.fSepProcess;
            break;
        case SSF_STARTPANELON:
            Value = State.fStartPanelOn;
            break;
        case SSF_SERVERADMINUI:
            Value = IsOS(OS_SERVERADMINUI);
            break;
        default:
            *pResult = VARIANT_FALSE;
            return S_FALSE;
    }

    *pResult = Value ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::WindowSwitcher()
{
    /* TODO: show the task switcher */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::SearchCommand()
{
    return SendTrayCommand(TRAYCMD_SEARCH_FILES);
}

HRESULT STDMETHODCALLTYPE CShellDispatch::GetInterfaceSafetyOptions(REFIID riid, DWORD *pdwSupportedOptions, DWORD *pdwEnabledOptions)
{
    if (!pdwSupportedOptions || !pdwEnabledOptions)
        return E_POINTER;

    if (!IsEqualIID(riid, IID_IDispatch))
    {
        *pdwSupportedOptions = 0;
        *pdwEnabledOptions = 0;
        return E_NOINTERFACE;
    }

    *pdwSupportedOptions = SHELL_SAFETY_OPTIONS;
    *pdwEnabledOptions = m_SafetyOptions;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::SetInterfaceSafetyOptions(REFIID riid, DWORD dwOptionSetMask, DWORD dwEnabledOptions)
{
    if (!IsEqualIID(riid, IID_IDispatch))
        return E_NOINTERFACE;

    if (dwOptionSetMask & ~SHELL_SAFETY_OPTIONS)
        return E_FAIL;

    m_SafetyOptions = (m_SafetyOptions & ~dwOptionSetMask) | (dwEnabledOptions & dwOptionSetMask);
    ASSERT((m_SafetyOptions & ~SHELL_SAFETY_OPTIONS) == 0);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::SetSite(IUnknown *pUnkSite)
{
    m_Site = pUnkSite;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellDispatch::GetSite(REFIID riid, void **ppvSite)
{
    if (!ppvSite)
        return E_POINTER;

    *ppvSite = NULL;
    if (!m_Site)
        return E_FAIL;

    return m_Site->QueryInterface(riid, ppvSite);
}

HRESULT WINAPI CShellDispatch_Constructor(REFIID riid, LPVOID *ppvOut)
{
    return ShellObjectCreatorInit<CShellDispatch>(riid, ppvOut);
}
