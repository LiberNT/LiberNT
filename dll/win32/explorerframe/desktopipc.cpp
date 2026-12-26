#include "precomp.h"
#include <shlwapi.h>
#include <shlwapi_undoc.h>
#include <sddl.h>

#define PROXY_DESKTOP_CLASS L"Proxy Desktop"

BOOL g_SeparateFolders = FALSE;
HWND g_hwndProxyDesktop = NULL;

#define READY_EVENT_NAME_LENGTH 21

// fields indented more are unknown ;P
struct HNFBlock
{
    UINT                cbSize;
    DWORD                       offset4;
    DWORD                       offset8;
    DWORD                       offsetC;
    DWORD                       offset10;
    DWORD                       offset14;
    DWORD                       offset18;
    DWORD                       offset1C;
    DWORD                       offset20;
    DWORD                       offset24;
    DWORD                       offset28;
    DWORD                       offset2C;
    DWORD                       offset30;
    WCHAR               eventName[READY_EVENT_NAME_LENGTH];
    UINT                directoryPidlLength;
    UINT                pidlSize7C;
    UINT                pidlSize80;
    UINT                pathLength;
};

struct BROWSER_THREAD_START
{
    PIE_THREAD_PARAM_BLOCK Parameters;
    PWSTR SlowPath;
    WCHAR ReadyEvent[READY_EVENT_NAME_LENGTH];
};

class CProxyDesktop :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl < CProxyDesktop, CWindow, CFrameWinTraits >
{

public:
    CProxyDesktop(IEThreadParamBlock * parameters)
    {
    }

    virtual ~CProxyDesktop()
    {
    }

    LRESULT OnMessage1037(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        TRACE("Proxy Desktop message 1037.\n");
        bHandled = TRUE;
        return TRUE;
    }

    LRESULT OnOpenNewWindow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        TRACE("Proxy Desktop message 1035 received.\n");
        bHandled = TRUE;
        HANDLE hData = (HANDLE)lParam;
        if (wParam)
            hData = SHMapHandle(hData, (DWORD)wParam, GetCurrentProcessId(), FILE_MAP_ALL_ACCESS, 0);
        if (hData)
            SHOnCWMCommandLine(hData);
        return 0;
    }

    DECLARE_WND_CLASS_EX(PROXY_DESKTOP_CLASS, CS_SAVEBITS | CS_DROPSHADOW, COLOR_3DFACE)

    BEGIN_MSG_MAP(CProxyDesktop)
        MESSAGE_HANDLER(WM_EXPLORER_1037, OnMessage1037)
        MESSAGE_HANDLER(WM_EXPLORER_OPEN_NEW_WINDOW, OnOpenNewWindow)
    END_MSG_MAP()
};

HWND FindShellProxy(LPITEMIDLIST pidl)
{
    /* If there is a proxy desktop in the current process use it */
    if (g_hwndProxyDesktop)
        return g_hwndProxyDesktop;

    /* Try to find the desktop of the main explorer process */
    if (!g_SeparateFolders)
    {
        HWND shell = GetShellWindow();

        if (shell)
        {
            TRACE("Found main desktop.\n");
            return shell;
        }
    }
    else
    {
        TRACE("Separate folders setting enabled. Ignoring main desktop.\n");
    }

    /* The main desktop can't be find so try to see if another process has a proxy desktop */
    HWND proxy = FindWindow(PROXY_DESKTOP_CLASS, NULL);
    if (proxy)
    {
        TRACE("Found proxy desktop.\n");
        return proxy;
    }

    return NULL;
}

HANDLE MakeSharedPacket(IEThreadParamBlock * threadParams, LPCWSTR strPath, int dwProcessId, LPCWSTR readyEvent)
{
    HNFBlock* hnfData;
    UINT sharedBlockSize = sizeof(*hnfData);
    UINT directoryPidlLength = 0;
    UINT pidlSize7C = 0;
    UINT pidlSize80 = 0;
    UINT pathLength = 0;
    LPITEMIDLIST pidl80 = threadParams->offset80;

    // Count the total length of the message packet

    // directory PIDL
    if (threadParams->directoryPIDL)
    {
        directoryPidlLength = ILGetSize(threadParams->directoryPIDL);
        sharedBlockSize += directoryPidlLength;
        TRACE("directoryPidlLength=%d\n", directoryPidlLength);
    }

    // another PIDL
    if (threadParams->offset7C)
    {
        pidlSize7C = ILGetSize(threadParams->offset7C);
        sharedBlockSize += pidlSize7C;
        TRACE("pidlSize7C=%d\n", pidlSize7C);
    }

    // This flag indicates the presence of another pidl?
    if (!(threadParams->offset84 & 0x8000))
    {
        if (pidl80)
        {
            pidlSize80 = ILGetSize(pidl80);
            sharedBlockSize += pidlSize80;
            TRACE("pidlSize80=%d\n", pidlSize7C);
        }
    }
    else
    {
        TRACE("pidl80 sent by value = %p\n", pidl80);
        pidlSize80 = 4;
        sharedBlockSize += pidlSize80;
    }

    // The path string
    if (strPath)
    {
        pathLength = 2 * lstrlenW(strPath) + 2;
        sharedBlockSize += pathLength;
        TRACE("pathLength=%d\n", pidlSize7C);
    }

    TRACE("sharedBlockSize=%d\n", sharedBlockSize);

    // Allocate and fill the shared section
    HANDLE hShared = SHAllocShared(0, sharedBlockSize, dwProcessId);
    if (!hShared)
    {
        ERR("Shared section alloc error.\n");
        return 0;
    }

    PBYTE target = (PBYTE) SHLockShared(hShared, dwProcessId);
    if (!target)
    {
        ERR("Shared section lock error. %d\n", GetLastError());
        SHFreeShared(hShared, dwProcessId);
        return 0;
    }

    // Basic information
    hnfData = (HNFBlock*) target;
    hnfData->cbSize = sharedBlockSize;
    hnfData->offset4 = (DWORD) (threadParams->dwFlags);
    hnfData->offset8 = (DWORD) (threadParams->offset8);
    hnfData->offsetC = (DWORD) (threadParams->offset74);
    hnfData->offset10 = (DWORD) (threadParams->offsetD8);
    hnfData->offset14 = (DWORD) (threadParams->offset84);
    hnfData->offset18 = (DWORD) (threadParams->offset88);
    hnfData->offset1C = (DWORD) (threadParams->offset8C);
    hnfData->offset20 = (DWORD) (threadParams->offset90);
    hnfData->offset24 = (DWORD) (threadParams->offset94);
    hnfData->offset28 = (DWORD) (threadParams->offset98);
    hnfData->offset2C = (DWORD) (threadParams->offset9C);
    hnfData->offset30 = (DWORD) (threadParams->offsetA0);
    ZeroMemory(hnfData->eventName, sizeof(hnfData->eventName));
    if (readyEvent)
        StringCchCopyW(hnfData->eventName, _countof(hnfData->eventName), readyEvent);
    hnfData->directoryPidlLength = 0;
    hnfData->pidlSize7C = 0;
    hnfData->pidlSize80 = 0;
    hnfData->pathLength = 0;
    target += sizeof(*hnfData);

    // Copy the directory pidl contents
    if (threadParams->directoryPIDL)
    {
        memcpy(target, threadParams->directoryPIDL, directoryPidlLength);
        target += directoryPidlLength;
        hnfData->directoryPidlLength = directoryPidlLength;
    }

    // Copy the other pidl contents
    if (threadParams->offset7C)
    {
        memcpy(target, threadParams->offset7C, pidlSize7C);
        target += pidlSize7C;
        hnfData->pidlSize7C = pidlSize7C;
    }

    // copy the third pidl
    if (threadParams->offset84 & 0x8000)
    {
        *(LPITEMIDLIST*) target = pidl80;
        target += pidlSize80;
        hnfData->pidlSize80 = pidlSize80;
    }
    else if (pidl80)
    {
        memcpy(target, pidl80, pidlSize80);
        target += pidlSize80;
        hnfData->pidlSize80 = pidlSize80;
    }

    // and finally the path string
    if (strPath)
    {
        memcpy(target, strPath, pathLength);
        hnfData->pathLength = pathLength;
    }

    SHUnlockShared(hnfData);

    return hShared;
}

PIE_THREAD_PARAM_BLOCK ParseSharedPacket(HANDLE hData, PWSTR readyEvent, SIZE_T cchReadyEvent, PWSTR *slowPath)
{
    HNFBlock * hnfData;
    PBYTE block;
    int pid;
    PIE_THREAD_PARAM_BLOCK params = NULL;

    *slowPath = NULL;
    if (!hData)
        goto cleanup0;

    pid = GetCurrentProcessId();
    block = (PBYTE) SHLockShared(hData, pid);

    hnfData = (HNFBlock *) block;
    if (!block)
        goto cleanup2;

    if (hnfData->cbSize < sizeof(HNFBlock))
        goto cleanup2;

    StringCchCopyNW(readyEvent, cchReadyEvent, hnfData->eventName, _countof(hnfData->eventName));

    params = SHCreateIETHREADPARAM(0, hnfData->offset8, 0, 0);
    if (!params)
        goto cleanup2;

    params->dwFlags = hnfData->offset4;
    params->offset8 = hnfData->offset8;
    params->offset74 = hnfData->offsetC;
    params->offsetD8 = hnfData->offset10;
    params->offset84 = hnfData->offset14;
    params->offset88 = hnfData->offset18;
    params->offset8C = hnfData->offset1C;
    params->offset90 = hnfData->offset20;
    params->offset94 = hnfData->offset24;
    params->offset98 = hnfData->offset28;
    params->offset9C = hnfData->offset2C;
    params->offsetA0 = hnfData->offset30;

    block += sizeof(*hnfData);
    if (hnfData->directoryPidlLength)
    {
        LPITEMIDLIST pidl = NULL;
        if (*block)
            pidl = ILClone((LPITEMIDLIST) block);
        params->directoryPIDL = pidl;

        block += hnfData->directoryPidlLength;
    }

    if (hnfData->pidlSize7C)
    {
        LPITEMIDLIST pidl = NULL;
        if (*block)
            pidl = ILClone((LPITEMIDLIST) block);
        params->offset7C = pidl;

        block += hnfData->pidlSize80;
    }

    if (hnfData->pidlSize80)
    {
        if (!(params->offset84 & 0x8000))
        {
            params->offset80 = *(LPITEMIDLIST *) block;
        }
        else
        {
            LPITEMIDLIST pidl = NULL;
            if (*block)
                pidl = ILClone((LPITEMIDLIST) block);
            params->offset80 = pidl;
        }

        block += hnfData->pidlSize80;
    }

    if (hnfData->pathLength)
    {
        CComPtr<IShellFolder> psfDesktop;
        PWSTR strPath = (PWSTR) block;

        if (LntIsSlowPath(strPath))
        {
            SHStrDupW(strPath, slowPath);
            goto cleanup2;
        }
        if (FAILED(SHGetDesktopFolder(&psfDesktop)))
        {
            params->directoryPIDL = NULL;
            goto cleanup2;
        }

        if (FAILED(psfDesktop->ParseDisplayName(NULL, NULL, strPath, NULL, &params->directoryPIDL, NULL)))
        {
            params->directoryPIDL = NULL;
            goto cleanup2;
        }
    }

cleanup2:
    SHUnlockShared(hnfData);
    SHFreeShared(hData, pid);

cleanup0:
    if (!params || (!params->directoryPIDL && !*slowPath))
    {
        SHDestroyIETHREADPARAM(params);
        return NULL;
    }

    return params;
}


static void SignalReadyEvent(PCWSTR name)
{
    HANDLE ready;

    if (!name[0])
        return;
    ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!ready)
        return;
    SetEvent(ready);
    CloseHandle(ready);
}

static HANDLE CreateReadyEvent(PWSTR name, SIZE_T cchName)
{
    static LONG s_ReadyCounter;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, FALSE };
    PSECURITY_DESCRIPTOR sd = NULL;
    HANDLE ready;
    DWORD error;

    name[0] = UNICODE_NULL;
    if (FAILED(StringCchPrintfW(name, cchName, L"OFW%08lX%08lX", GetCurrentProcessId(),
                                (DWORD)InterlockedIncrement(&s_ReadyCounter))))
    {
        name[0] = UNICODE_NULL;
        return NULL;
    }
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0x100002;;;WD)S:(ML;;NW;;;LW)",
                                                             SDDL_REVISION_1, &sd, NULL))
    {
        sa.lpSecurityDescriptor = sd;
    }
    ready = CreateEventW(&sa, TRUE, FALSE, name);
    error = GetLastError();
    if (sd)
        LocalFree(sd);
    if (ready && error == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(ready);
        ready = NULL;
    }
    if (!ready)
        name[0] = UNICODE_NULL;
    return ready;
}

static void WaitForReadyEvent(HANDLE ready, HANDLE process)
{
    HANDLE handles[2] = { ready, process };
    APTTYPE apartment;
    APTTYPEQUALIFIER qualifier;
    DWORD index;
    MSG msg;

    /* The new window calls into the shell's CLSID_ShellWindows object, which can live in this apartment */
    if (SUCCEEDED(CoGetApartmentType(&apartment, &qualifier)) &&
        (apartment == APTTYPE_STA || apartment == APTTYPE_MAINSTA))
    {
        CoWaitForMultipleHandles(COWAIT_DEFAULT, INFINITE, _countof(handles), handles, &index);
    }

    for (;;)
    {
        DWORD wait = MsgWaitForMultipleObjects(_countof(handles), handles, FALSE, INFINITE, QS_SENDMESSAGE);
        if (wait != WAIT_OBJECT_0 + _countof(handles))
            return;
        PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
}

static HRESULT ExplorerMessageLoop(IEThreadParamBlock * parameters, PCWSTR readyEvent, PCWSTR slowPath)
{
    HRESULT hResult;

    // Tell the thread ref we are using it.
    if (parameters && parameters->pExplorerInstance)
        parameters->pExplorerInstance->AddRef();

    /* Handle /select parameter */
    PUITEMID_CHILD pidlSelect = NULL;
    if ((parameters->dwFlags & SH_EXPLORER_CMDLINE_FLAG_SELECT) &&
        (ILGetNext(parameters->directoryPIDL) != NULL))
    {
        pidlSelect = ILClone(ILFindLastID(parameters->directoryPIDL));
        ILRemoveLastID(parameters->directoryPIDL);
    }

    hResult = Cabinet_RunWindow(parameters->directoryPIDL, pidlSelect, parameters->offset8,
                                readyEvent[0] ? readyEvent : NULL, slowPath,
                                (parameters->dwFlags & SH_EXPLORER_CMDLINE_FLAG_SELECT) != 0);
    SignalReadyEvent(readyEvent);

    if (pidlSelect != NULL)
        ILFree(pidlSelect);

    // Tell the thread ref we are not using it anymore.
    if (parameters && parameters->pExplorerInstance)
        parameters->pExplorerInstance->Release();

    return hResult;
}

static DWORD WINAPI BrowserThreadProc(LPVOID lpThreadParameter)
{
    BROWSER_THREAD_START *start = (BROWSER_THREAD_START *) lpThreadParameter;
    IEThreadParamBlock * parameters = start->Parameters;

    OleInitialize(NULL);
    ExplorerMessageLoop(parameters, start->ReadyEvent, start->SlowPath);

    /* Destroying the parameters releases the thread reference */
    SHDestroyIETHREADPARAM(parameters);
    CoTaskMemFree(start->SlowPath);
    LocalFree(start);

    /* Wake up the proxy desktop thread so it can check whether the last browser thread exited */
    /* Use PostMessage in order to force GetMessage to return and check if all browser windows have exited */
    PostMessageW(FindShellProxy(NULL), WM_EXPLORER_1037, 0, 0);

    OleUninitialize();

    return 0;
}

/*************************************************************************
* SHCreateIETHREADPARAM		[BROWSEUI.123]
*/
extern "C" IEThreadParamBlock *WINAPI SHCreateIETHREADPARAM(
    long param8, long paramC, IUnknown *param10, IUnknown *param14)
{
    IEThreadParamBlock                      *result;

    TRACE("SHCreateIETHREADPARAM\n");

    result = (IEThreadParamBlock *) LocalAlloc(LMEM_ZEROINIT, sizeof(*result));
    if (result == NULL)
        return NULL;
    result->offset0 = param8;
    result->offset8 = paramC;
    result->offsetC = param10;
    if (param10 != NULL)
        param10->AddRef();
    result->offset14 = param14;
    if (param14 != NULL)
        param14->AddRef();
    return result;
}

/*************************************************************************
* SHCloneIETHREADPARAM			[BROWSEUI.124]
*/
extern "C" IEThreadParamBlock *WINAPI SHCloneIETHREADPARAM(IEThreadParamBlock *param)
{
    IEThreadParamBlock                      *result;

    TRACE("SHCloneIETHREADPARAM\n");

    result = (IEThreadParamBlock *) LocalAlloc(LMEM_FIXED, sizeof(*result));
    if (result == NULL)
        return NULL;
    *result = *param;
    if (result->directoryPIDL != NULL)
        result->directoryPIDL = ILClone(result->directoryPIDL);
    if (result->offset7C != NULL)
        result->offset7C = ILClone(result->offset7C);
    if (result->offset80 != NULL)
        result->offset80 = ILClone(result->offset80);
    if (result->offset70 != NULL)
        result->offset70->AddRef();
#if 0
    if (result->offsetC != NULL)
        result->offsetC->Method2C();
#endif
    return result;
}

/*************************************************************************
* SHDestroyIETHREADPARAM		[BROWSEUI.126]
*/
extern "C" void WINAPI SHDestroyIETHREADPARAM(IEThreadParamBlock *param)
{
    TRACE("SHDestroyIETHREADPARAM\n");

    if (param == NULL)
        return;
    if (param->directoryPIDL != NULL)
        ILFree(param->directoryPIDL);
    if (param->offset7C != NULL)
        ILFree(param->offset7C);
    if ((param->dwFlags & 0x80000) == 0 && param->offset80 != NULL)
        ILFree(param->offset80);
    if (param->offset14 != NULL)
        param->offset14->Release();
    if (param->offset70 != NULL)
        param->offset70->Release();
    if (param->offset78 != NULL)
        param->offset78->Release();
    if (param->offsetC != NULL)
        param->offsetC->Release();
    if (param->pExplorerInstance != NULL)
        param->pExplorerInstance->Release();
    LocalFree(param);
}

static HRESULT StartBrowserThread(PIE_THREAD_PARAM_BLOCK parameters, PCWSTR readyEvent, PCWSTR slowPath)
{
    BROWSER_THREAD_START *start;
    HANDLE threadHandle;
    DWORD threadID;

    start = (BROWSER_THREAD_START *) LocalAlloc(LMEM_ZEROINIT, sizeof(*start));
    if (start)
    {
        if (readyEvent)
            StringCchCopyW(start->ReadyEvent, _countof(start->ReadyEvent), readyEvent);
        if (slowPath)
            SHStrDupW(slowPath, &start->SlowPath);
        if (!slowPath || start->SlowPath)
            start->Parameters = SHCloneIETHREADPARAM(parameters);
    }
    if (!start || !start->Parameters)
    {
        if (readyEvent)
            SignalReadyEvent(readyEvent);
        if (start)
        {
            CoTaskMemFree(start->SlowPath);
            LocalFree(start);
        }
        return E_OUTOFMEMORY;
    }

    SHGetInstanceExplorer(&(start->Parameters->pExplorerInstance));
    threadHandle = CreateThread(NULL, 0x10000, BrowserThreadProc, start, 0, &threadID);
    if (threadHandle != NULL)
    {
        CloseHandle(threadHandle);
        return S_OK;
    }
    SignalReadyEvent(start->ReadyEvent);
    SHDestroyIETHREADPARAM(start->Parameters);
    CoTaskMemFree(start->SlowPath);
    LocalFree(start);
    return E_FAIL;
}

/*************************************************************************
* SHOnCWMCommandLine			[BROWSEUI.127]
*/
extern "C" BOOL WINAPI SHOnCWMCommandLine(HANDLE hSharedInfo)
{
    TRACE("SHOnCWMCommandLine\n");

    WCHAR readyEvent[READY_EVENT_NAME_LENGTH] = { 0 };
    PWSTR slowPath;
    PIE_THREAD_PARAM_BLOCK params = ParseSharedPacket(hSharedInfo, readyEvent, _countof(readyEvent), &slowPath);

    if (params)
    {
        HRESULT hr = StartBrowserThread(params, readyEvent, slowPath);
        CoTaskMemFree(slowPath);
        return hr;
    }

    SignalReadyEvent(readyEvent);
    SHDestroyIETHREADPARAM(params);

    return FALSE;
}

/*************************************************************************
* SHOpenFolderWindow			[BROWSEUI.102]
* see SHOpenNewFrame below for remarks
*/
extern "C" HRESULT WINAPI SHOpenFolderWindow(PIE_THREAD_PARAM_BLOCK parameters)
{
    // Only try to convert the pidl when it is going to be printed
    if (TRACE_ON(browseui))
    {
        WCHAR debugStr[MAX_PATH + 2] = { 0 };
        if (!ILGetDisplayName(parameters->directoryPIDL, debugStr))
        {
            debugStr[0] = UNICODE_NULL;
        }
        TRACE("SHOpenFolderWindow %p(%S)\n", parameters->directoryPIDL, debugStr);
    }

    return StartBrowserThread(parameters, NULL, NULL);
}

// 75FA56C1h
// (pidl, 0, -1, 1)
// this function should handle creating a new process if needed, but I'm leaving that out for now
// this function always opens a new window - it does NOT check for duplicates
/*************************************************************************
* SHOpenNewFrame				[BROWSEUI.103]
*/
extern "C" HRESULT WINAPI SHOpenNewFrame(LPITEMIDLIST pidl, IUnknown *paramC, long param10, DWORD dwFlags)
{
    IEThreadParamBlock                      *parameters;

    TRACE("SHOpenNewFrame\n");

    parameters = SHCreateIETHREADPARAM(0, 1, paramC, NULL);
    if (parameters == NULL)
    {
        ILFree(pidl);
        return E_OUTOFMEMORY;
    }
    if (paramC != NULL)
        parameters->offset10 = param10;
    parameters->directoryPIDL = pidl;
    parameters->dwFlags = dwFlags;

    HRESULT hr = SHOpenFolderWindow(parameters);

    SHDestroyIETHREADPARAM(parameters);

    return hr;
}

/*************************************************************************
* SHCreateFromDesktop			[BROWSEUI.106]
* parameter is a FolderInfo
*/
BOOL WINAPI SHCreateFromDesktop(_In_ PEXPLORER_CMDLINE_PARSE_RESULTS parseResults)
{
    TRACE("SHCreateFromDesktop\n");

    IEThreadParamBlock * parameters = SHCreateIETHREADPARAM(0, 0, 0, 0);
    if (!parameters)
        return FALSE;

    PCWSTR strPath = NULL;
    if (parseResults->dwFlags & SH_EXPLORER_CMDLINE_FLAG_STRING)
    {
        if (parseResults->pidlPath)
        {
            WARN("strPath and pidlPath are both assigned. This shouldn't happen.\n");
        }

        strPath = parseResults->strPath;
    }

    parameters->dwFlags = parseResults->dwFlags;
    parameters->offset8 = parseResults->nCmdShow;

    LPITEMIDLIST pidl = parseResults->pidlPath ? ILClone(parseResults->pidlPath) : NULL;
    PCWSTR slowPath = !pidl && strPath && LntIsSlowPath(strPath) ? strPath : NULL;
    if (!pidl && !slowPath && parseResults->dwFlags & SH_EXPLORER_CMDLINE_FLAG_STRING)
    {
        if (parseResults->strPath && parseResults->strPath[0])
        {
            pidl = ILCreateFromPathW(parseResults->strPath);
        }
    }

    if (!(parseResults->dwFlags & SH_EXPLORER_CMDLINE_FLAG_SELECT) && !parseResults->pidlRoot)
    {
        SHELLEXECUTEINFOW sei = { sizeof(sei) };
        SHFILEINFOW sfi = { 0 };

        sei.nShow = parseResults->nCmdShow ? parseResults->nCmdShow : SW_SHOWNORMAL;
        if (pidl)
        {
            sfi.dwAttributes = SFGAO_FOLDER;
            if (SHGetFileInfoW((PCWSTR)pidl, 0, &sfi, sizeof(sfi), SHGFI_PIDL | SHGFI_ATTRIBUTES | SHGFI_ATTR_SPECIFIED) &&
                !(sfi.dwAttributes & SFGAO_FOLDER))
            {
                sei.fMask = SEE_MASK_INVOKEIDLIST;
                sei.lpIDList = pidl;
            }
        }
        else if (strPath && (UrlIsW(strPath, URLIS_URL) || !StrCmpNIW(strPath, L"shell:", 6) || !StrCmpNW(strPath, L"::{", 3)))
        {
            sei.lpFile = strPath;
        }

        if (sei.lpIDList || sei.lpFile)
        {
            BOOL bRet = ShellExecuteExW(&sei);
            ILFree(pidl);
            SHDestroyIETHREADPARAM(parameters);
            return bRet;
        }
    }

    // HACK! This shouldn't happen! SHExplorerParseCmdLine needs fixing.
    if (!pidl && !slowPath)
    {
        SHGetFolderLocation(NULL, CSIDL_PERSONAL, NULL, NULL, &pidl);
    }

    parameters->directoryPIDL = pidl;

    // Try to find the owner of the idlist, if we aren't running /SEPARATE
    HWND desktop = NULL;
    if (!(parseResults->dwFlags & SH_EXPLORER_CMDLINE_FLAG_SEPARATE))
        desktop = FindShellProxy(parameters->directoryPIDL);

    // If found, ask it to open the new window
    if (desktop)
    {
        TRACE("Found desktop hwnd=%p\n", desktop);

        DWORD dwProcessId;
        HANDLE hProcess = NULL;
        HANDLE hReady = NULL;
        WCHAR readyEvent[READY_EVENT_NAME_LENGTH] = { 0 };

        DWORD dwDesktopThread = GetWindowThreadProcessId(desktop, &dwProcessId);
        AllowSetForegroundWindow(dwProcessId);
        if (dwDesktopThread != GetCurrentThreadId())
            hProcess = OpenProcess(SYNCHRONIZE, FALSE, dwProcessId);
        if (hProcess)
            hReady = CreateReadyEvent(readyEvent, _countof(readyEvent));

        BOOL bSent = FALSE;
        HANDLE hShared = MakeSharedPacket(parameters, strPath, dwProcessId, readyEvent);
        if (hShared)
        {
            TRACE("Sending open message...\n");

            bSent = PostMessageW(desktop, WM_EXPLORER_OPEN_NEW_WINDOW, 0, (LPARAM) hShared);
            if (!bSent)
                SHFreeShared(hShared, dwProcessId);
        }
        else
        {
            /* The shell may run at a higher integrity level, which this process cannot open */
            DWORD dwOwnProcessId = GetCurrentProcessId();
            hShared = MakeSharedPacket(parameters, strPath, dwOwnProcessId, readyEvent);
            if (hShared)
            {
                bSent = SendMessageTimeoutW(desktop, WM_EXPLORER_OPEN_NEW_WINDOW, dwOwnProcessId, (LPARAM)hShared,
                                            SMTO_ABORTIFHUNG, 10000, NULL) != 0;
                SHFreeShared(hShared, dwOwnProcessId);
            }
        }

        if (bSent && hReady)
            WaitForReadyEvent(hReady, hProcess);
        if (hReady)
            CloseHandle(hReady);
        if (hProcess)
            CloseHandle(hProcess);
        SHDestroyIETHREADPARAM(parameters);
        return bSent;
    }

    TRACE("Desktop not found or separate flag requested.\n");

    // Else, start our own message loop!
    HRESULT hr = CoInitialize(NULL);
    CProxyDesktop * proxy = new CProxyDesktop(parameters);
    if (proxy)
    {
        g_hwndProxyDesktop = proxy->Create(0);
        if (g_hwndProxyDesktop)
            ChangeWindowMessageFilterEx(g_hwndProxyDesktop, WM_EXPLORER_OPEN_NEW_WINDOW, MSGFLT_ALLOW, NULL);

        LONG refCount;
        CComPtr<IUnknown> thread;
        if (SHCreateThreadRef(&refCount, &thread) >= 0)
        {
            SHSetInstanceExplorer(thread);
            if (strPath && !slowPath)
                parameters->directoryPIDL = ILCreateFromPath(strPath);
            StartBrowserThread(parameters, NULL, slowPath);
            parameters = NULL;
            thread.Release();
        }

        MSG Msg;
        while (GetMessageW(&Msg, 0, 0, 0) && refCount)
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }

        DestroyWindow(g_hwndProxyDesktop);

        delete proxy;
    }

    if (SUCCEEDED(hr))
        CoUninitialize();

    SHDestroyIETHREADPARAM(parameters);

    return TRUE;
}
