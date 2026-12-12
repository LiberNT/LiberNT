/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS system libraries
 * PURPOSE:           System setup
 * FILE:              dll/win32/syssetup/install.c
 * PROGRAMER:         Eric Kohl
 *                    Whindmar Saksit <whindsaks@proton.me>
 */

/* INCLUDES *****************************************************************/

#include "precomp.h"

#define COBJMACROS

#include <io.h>
#include <lmcons.h>
#include <wincon.h>
#include <winnls.h>
#include <winsvc.h>
#include <userenv.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <rpcproxy.h>
#include <ndk/cmfuncs.h>
#include <ndk/exfuncs.h>
#include <ntsecapi.h>
#include <strsafe.h>
#include <umpnpmgr/pnpsetup.h>
#define WIDL_using_Windows_System_Profile
#include <windows.system.profile.h>

#define NDEBUG
#include <debug.h>

//DWORD WINAPI
//CMP_WaitNoPendingInstallEvents(DWORD dwTimeout);

DWORD WINAPI
SetupStartService(LPCWSTR lpServiceName, BOOL bWait);


/* GLOBALS ******************************************************************/

HINF hSysSetupInf = INVALID_HANDLE_VALUE;

/* FUNCTIONS ****************************************************************/

static VOID
FatalError(char *pszFmt,...)
{
    char szBuffer[512];
    va_list ap;

    va_start(ap, pszFmt);
    vsprintf(szBuffer, pszFmt, ap);
    va_end(ap);

    LogItem(NULL, L"Failed");

    strcat(szBuffer, "\nRebooting now!");
    MessageBoxA(NULL,
                szBuffer,
                "LiberNT Setup",
                MB_OK);
}

static HRESULT
CreateShellLink(
    LPCWSTR pszLinkPath,
    LPCWSTR pszCmd,
    LPCWSTR pszArg,
    LPCWSTR pszDir,
    LPCWSTR pszIconPath,
    INT iIconNr,
    LPCWSTR pszComment)
{
    IShellLinkW *psl;
    IPersistFile *ppf;

    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLink, (LPVOID*)&psl);

    if (SUCCEEDED(hr))
    {
        hr = IShellLinkW_SetPath(psl, pszCmd);

        if (pszArg)
            hr = IShellLinkW_SetArguments(psl, pszArg);

        if (pszDir)
            hr = IShellLinkW_SetWorkingDirectory(psl, pszDir);

        if (pszIconPath)
            hr = IShellLinkW_SetIconLocation(psl, pszIconPath, iIconNr);

        if (pszComment)
            hr = IShellLinkW_SetDescription(psl, pszComment);

        hr = IShellLinkW_QueryInterface(psl, &IID_IPersistFile, (LPVOID*)&ppf);

        if (SUCCEEDED(hr))
        {
            hr = IPersistFile_Save(ppf, pszLinkPath, TRUE);
            IPersistFile_Release(ppf);
        }

        IShellLinkW_Release(psl);
    }

    return hr;
}


static BOOL
CreateShortcut(
    LPCWSTR pszFolder,
    LPCWSTR pszName,
    LPCWSTR pszCommand,
    LPCWSTR pszDescription,
    INT iIconNr,
    LPCWSTR pszWorkingDir,
    LPCWSTR pszArgs,
    LPCWSTR pszIconPath)
{
    DWORD dwLen;
    LPWSTR Ptr;
    LPWSTR lpFilePart;
    WCHAR szPath[MAX_PATH];
    WCHAR szWorkingDirBuf[MAX_PATH];

    /* If no working directory is provided, try to compute a default one */
    if (pszWorkingDir == NULL || pszWorkingDir[0] == L'\0')
    {
        if (ExpandEnvironmentStringsW(pszCommand, szPath, ARRAYSIZE(szPath)) == 0)
            wcscpy(szPath, pszCommand);

        dwLen = GetFullPathNameW(szPath,
                                 ARRAYSIZE(szWorkingDirBuf),
                                 szWorkingDirBuf,
                                 &lpFilePart);
        if (dwLen != 0 && dwLen <= ARRAYSIZE(szWorkingDirBuf))
        {
            /* Since those should only be called with (.exe) files,
               lpFilePart has not to be NULL */
            ASSERT(lpFilePart != NULL);

            /* We're only interested in the path. Cut the file name off.
               Also remove the trailing backslash unless the working directory
               is only going to be a drive, i.e. C:\ */
            *(lpFilePart--) = L'\0';
            if (!(lpFilePart - szWorkingDirBuf == 2 &&
                  szWorkingDirBuf[1] == L':' && szWorkingDirBuf[2] == L'\\'))
            {
                *lpFilePart = L'\0';
            }
            pszWorkingDir = szWorkingDirBuf;
        }
    }

    /* If we failed to compute a working directory, just do not use one */
    if (pszWorkingDir && pszWorkingDir[0] == L'\0')
        pszWorkingDir = NULL;

    /* Build the shortcut file name */
    wcscpy(szPath, pszFolder);
    Ptr = PathAddBackslash(szPath);
    wcscpy(Ptr, pszName);

    /* Create the shortcut */
    return SUCCEEDED(CreateShellLink(szPath,
                                     pszCommand,
                                     pszArgs,
                                     pszWorkingDir,
                                     /* Special value to indicate no icon */
                                     (iIconNr != -1 ? pszIconPath : NULL),
                                     iIconNr,
                                     pszDescription));
}


static BOOL
CreateShortcutsFromSection(
    _In_ PITEMSDATA pItemsData,
    _In_ PREGISTRATIONNOTIFY pNotify,
    _In_ HINF hinf,
    _In_ LPWSTR pszSection,
    _In_ LPCWSTR pszFolder)
{
    INFCONTEXT Context;
    DWORD dwFieldCount;
    INT iIconNr;
    WCHAR szCommand[MAX_PATH];
    WCHAR szTarget[MAX_PATH];
    WCHAR szName[MAX_PATH];
    WCHAR szDescription[MAX_PATH];
    WCHAR szDirectory[MAX_PATH];
    WCHAR szArgs[MAX_PATH];
    WCHAR szIcon[MAX_PATH];

    if (!SetupFindFirstLine(hinf, pszSection, NULL, &Context))
        return FALSE;

    do
    {
        pNotify->Progress++;

        SendMessage(pItemsData->hwndDlg, PM_STEP_START, 0, (LPARAM)pNotify);

        dwFieldCount = SetupGetFieldCount(&Context);
        if (dwFieldCount < 3)
            continue;

        if (!SetupGetStringFieldW(&Context, 1, szCommand, ARRAYSIZE(szCommand), NULL))
            continue;

        if (ExpandEnvironmentStringsW(szCommand, szTarget, ARRAYSIZE(szTarget)) == 0 ||
            GetFileAttributesW(szTarget) == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }

        if (!SetupGetStringFieldW(&Context, 2, szName, ARRAYSIZE(szName), NULL))
            continue;

        if (!SetupGetStringFieldW(&Context, 3, szDescription, ARRAYSIZE(szDescription), NULL))
            continue;

        if (dwFieldCount < 4 || !SetupGetIntField(&Context, 4, &iIconNr))
            iIconNr = -1; /* Special value to indicate no icon */

        if (dwFieldCount < 5 || !SetupGetStringFieldW(&Context, 5, szDirectory, ARRAYSIZE(szDirectory), NULL))
            szDirectory[0] = L'\0';

        if (dwFieldCount < 6 || !SetupGetStringFieldW(&Context, 6, szArgs, ARRAYSIZE(szArgs), NULL))
            szArgs[0] = L'\0';

        if (dwFieldCount < 7 || !SetupGetStringFieldW(&Context, 7, szIcon, ARRAYSIZE(szIcon), NULL))
        {
            wcscpy(szIcon, szCommand);
        }
        else if (ExpandEnvironmentStringsW(szIcon, szTarget, ARRAYSIZE(szTarget)) == 0 ||
                 GetFileAttributesW(szTarget) == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }

        wcscat(szName, L".lnk");

        CreateShortcut(pszFolder, szName, szCommand, szDescription, iIconNr, szDirectory, szArgs, szIcon);

        SendMessage(pItemsData->hwndDlg, PM_STEP_END, 0, (LPARAM)pNotify);

    } while (SetupFindNextLine(&Context, &Context));

    return TRUE;
}

static BOOL
CreateShortcuts(
    _In_ PITEMSDATA pItemsData,
    _In_ PREGISTRATIONNOTIFY pNotify,
    _In_ HINF hinf,
    _In_ LPCWSTR szSection)
{
    INFCONTEXT Context;
    WCHAR szPath[MAX_PATH];
    WCHAR szFolder[MAX_PATH];
    WCHAR szFolderSection[MAX_PATH];
    INT csidl;

    CoInitialize(NULL);

    if (!SetupFindFirstLine(hinf, szSection, NULL, &Context))
        return FALSE;

    do
    {
        if (SetupGetFieldCount(&Context) < 2)
            continue;

        if (!SetupGetStringFieldW(&Context, 0, szFolderSection, ARRAYSIZE(szFolderSection), NULL))
            continue;

        if (!SetupGetIntField(&Context, 1, &csidl))
            continue;

        if (!SetupGetStringFieldW(&Context, 2, szFolder, ARRAYSIZE(szFolder), NULL))
            continue;

        if (FAILED(SHGetFolderPathAndSubDirW(NULL, csidl|CSIDL_FLAG_CREATE, (HANDLE)-1, SHGFP_TYPE_DEFAULT, szFolder, szPath)))
            continue;

        CreateShortcutsFromSection(pItemsData, pNotify, hinf, szFolderSection, szPath);

    } while (SetupFindNextLine(&Context, &Context));

    CoUninitialize();

    return TRUE;
}

static LONG
CountShortcuts(
    _In_ HINF hinf,
    _In_ LPCWSTR szSection)
{
    INFCONTEXT Context;
    WCHAR szFolderSection[MAX_PATH];
    LONG Steps = 0;

    if (!SetupFindFirstLine(hinf, szSection, NULL, &Context))
        return FALSE;

    do
    {
        if (SetupGetFieldCount(&Context) < 2)
            continue;

        if (!SetupGetStringFieldW(&Context, 0, szFolderSection, ARRAYSIZE(szFolderSection), NULL))
            continue;

        Steps += SetupGetLineCountW(hinf, szFolderSection);
    } while (SetupFindNextLine(&Context, &Context));

    return Steps;
}

VOID
InstallStartMenuItems(
    _In_ PITEMSDATA pItemsData)
{
    HINF hShortcutsInf1 = INVALID_HANDLE_VALUE;
    HINF hShortcutsInf2 = INVALID_HANDLE_VALUE;
    LONG Steps = 0;
    DWORD LastError = 0;
    REGISTRATIONNOTIFY Notify;

    ZeroMemory(&Notify, sizeof(Notify));

    hShortcutsInf1 = SetupOpenInfFileW(L"shortcuts.inf",
                                      NULL,
                                      INF_STYLE_WIN4,
                                      NULL);
    if (hShortcutsInf1 == INVALID_HANDLE_VALUE)
    {
        DPRINT1("Failed to open shortcuts.inf");
        return;
    }

    hShortcutsInf2 = SetupOpenInfFileW(L"rosapps_shortcuts.inf",
                                       NULL,
                                       INF_STYLE_WIN4,
                                       NULL);

    Steps = CountShortcuts(hShortcutsInf1, L"ShortcutFolders");
    if (hShortcutsInf2 != INVALID_HANDLE_VALUE)
        Steps += CountShortcuts(hShortcutsInf2, L"ShortcutFolders");

    SendMessage(pItemsData->hwndDlg, PM_ITEM_START, 1, (LPARAM)Steps);

    if (!CreateShortcuts(pItemsData, &Notify, hShortcutsInf1, L"ShortcutFolders"))
    {
        DPRINT1("CreateShortcuts() failed");
        goto done;
    }

    if (hShortcutsInf2 != INVALID_HANDLE_VALUE)
    {
        if (!CreateShortcuts(pItemsData, &Notify, hShortcutsInf2, L"ShortcutFolders"))
        {
            DPRINT1("CreateShortcuts(rosapps) failed");
            goto done;
        }
    }

done:
    if (hShortcutsInf2 != INVALID_HANDLE_VALUE)
        SetupCloseInfFile(hShortcutsInf2);

    if (hShortcutsInf1 != INVALID_HANDLE_VALUE)
        SetupCloseInfFile(hShortcutsInf1);

    SendMessage(pItemsData->hwndDlg, PM_ITEM_END, 1, LastError);
}

VOID
CreateTempDir(
    IN LPCWSTR VarName)
{
    WCHAR szTempDir[MAX_PATH];
    WCHAR szBuffer[MAX_PATH];
    DWORD dwLength;
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment",
                      0,
                      KEY_QUERY_VALUE,
                      &hKey) != ERROR_SUCCESS)
    {
        FatalError("Error: %lu\n", GetLastError());
        return;
    }

    /* Get temp dir */
    dwLength = sizeof(szBuffer);
    if (RegQueryValueExW(hKey,
                         VarName,
                         NULL,
                         NULL,
                         (LPBYTE)szBuffer,
                         &dwLength) != ERROR_SUCCESS)
    {
        FatalError("Error: %lu\n", GetLastError());
        goto cleanup;
    }

    /* Expand it */
    if (!ExpandEnvironmentStringsW(szBuffer, szTempDir, ARRAYSIZE(szTempDir)))
    {
        FatalError("Error: %lu\n", GetLastError());
        goto cleanup;
    }

    /* Create profiles directory */
    if (!CreateDirectoryW(szTempDir, NULL))
    {
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            FatalError("Error: %lu\n", GetLastError());
            goto cleanup;
        }
    }

cleanup:
    RegCloseKey(hKey);
}

BOOL
InstallSysSetupInfDevices(VOID)
{
    INFCONTEXT InfContext;
    WCHAR szLineBuffer[256];
    DWORD dwLineLength;

    if (!SetupFindFirstLineW(hSysSetupInf,
                            L"DeviceInfsToInstall",
                            NULL,
                            &InfContext))
    {
        return FALSE;
    }

    do
    {
        if (!SetupGetStringFieldW(&InfContext,
                                  0,
                                  szLineBuffer,
                                  ARRAYSIZE(szLineBuffer),
                                  &dwLineLength))
        {
            return FALSE;
        }

        if (!SetupDiInstallClassW(NULL, szLineBuffer, DI_QUIETINSTALL, NULL))
        {
            return FALSE;
        }
    }
    while (SetupFindNextLine(&InfContext, &InfContext));

    return TRUE;
}

BOOL
InstallSysSetupInfComponents(
    _In_ UINT Flags)
{
    INFCONTEXT InfContext;
    WCHAR szNameBuffer[256];
    WCHAR szSectionBuffer[256];
    HINF hComponentInf = INVALID_HANDLE_VALUE;

    if (!SetupFindFirstLineW(hSysSetupInf,
                             L"Infs.Always",
                             NULL,
                             &InfContext))
    {
        DPRINT("No Inf.Always section found\n");
    }
    else
    {
        do
        {
            if (!SetupGetStringFieldW(&InfContext,
                                      1, // Get the component name
                                      szNameBuffer,
                                      ARRAYSIZE(szNameBuffer),
                                      NULL))
            {
                FatalError("Error while trying to get component name\n");
                return FALSE;
            }

            if (!SetupGetStringFieldW(&InfContext,
                                      2, // Get the component install section
                                      szSectionBuffer,
                                      ARRAYSIZE(szSectionBuffer),
                                      NULL))
            {
                FatalError("Error while trying to get component install section\n");
                return FALSE;
            }

            DPRINT("Trying to execute install section '%S' from '%S'\n", szSectionBuffer, szNameBuffer);

            hComponentInf = SetupOpenInfFileW(szNameBuffer,
                                              NULL,
                                              INF_STYLE_WIN4,
                                              NULL);

            if (hComponentInf == INVALID_HANDLE_VALUE)
            {
                FatalError("SetupOpenInfFileW() failed to open '%S' (Error: %lu)\n", szNameBuffer, GetLastError());
                return FALSE;
            }

            if (!SetupInstallFromInfSectionW(NULL,
                                             hComponentInf,
                                             szSectionBuffer,
                                             Flags,
                                             NULL,
                                             NULL,
                                             SP_COPY_NEWER,
                                             SetupDefaultQueueCallbackW,
                                             NULL,
                                             NULL,
                                             NULL))
           {
                FatalError("Error while trying to install : %S (Error: %lu)\n", szNameBuffer, GetLastError());
                SetupCloseInfFile(hComponentInf);
                return FALSE;
           }

           SetupCloseInfFile(hComponentInf);
        }
        while (SetupFindNextLine(&InfContext, &InfContext));
    }

    return TRUE;
}



static HANDLE hWow64Registration = NULL;
static DWORD Wow64RegistrationTimeout;

VOID
StartWow64Registration(VOID)
{
    WCHAR Wow64Dir[MAX_PATH], WindowsDir[MAX_PATH], Rundll32[MAX_PATH], CommandLine[3 * MAX_PATH];
    PROCESS_INFORMATION ProcessInformation;
    STARTUPINFOW StartupInfo;
    LONG Count;

    if (hWow64Registration)
        return;
    if (!GetSystemWow64DirectoryW(Wow64Dir, ARRAYSIZE(Wow64Dir)) ||
        !GetWindowsDirectoryW(WindowsDir, ARRAYSIZE(WindowsDir)))
    {
        return;
    }
    if (FAILED(StringCchPrintfW(Rundll32, ARRAYSIZE(Rundll32), L"%s\\rundll32.exe", Wow64Dir)) ||
        GetFileAttributesW(Rundll32) == INVALID_FILE_ATTRIBUTES ||
        FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine),
                                L"\"%s\" setupapi.dll,InstallHinfSection Wow64Registration 128 %s\\inf\\syssetup.inf",
                                Rundll32, WindowsDir)))
    {
        return;
    }

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(Rundll32, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &StartupInfo, &ProcessInformation))
    {
        DPRINT1("Could not start the 32-bit registration (Error %lu)\n", GetLastError());
        return;
    }
    CloseHandle(ProcessInformation.hThread);
    hWow64Registration = ProcessInformation.hProcess;

    Count = SetupGetLineCountW(hSysSetupInf, L"Wow64RegisterDlls");
    Wow64RegistrationTimeout = 60000 * max(Count, 0);
}

VOID
WaitWow64Registration(VOID)
{
    if (!hWow64Registration)
        return;
    if (WaitForSingleObject(hWow64Registration, Wow64RegistrationTimeout) != WAIT_OBJECT_0)
        DPRINT1("The 32-bit registration did not finish\n");
    CloseHandle(hWow64Registration);
    hWow64Registration = NULL;
}

BOOL
RegisterTypeLibraries(
    _In_ PITEMSDATA pItemsData,
    _In_ PREGISTRATIONNOTIFY pNotify,
    _In_ HINF hinf,
    _In_ LPCWSTR szSection)
{
    INFCONTEXT InfContext;
    BOOL res;
    WCHAR szName[MAX_PATH];
    WCHAR szPath[MAX_PATH];
    INT csidl;
    LPWSTR p;
    HMODULE hmod;
    HRESULT hret;

    /* Begin iterating the entries in the inf section */
    res = SetupFindFirstLine(hinf, szSection, NULL, &InfContext);
    if (!res) return FALSE;

    do
    {
        /* Get the name of the current type library */
        if (!SetupGetStringFieldW(&InfContext, 1, szName, ARRAYSIZE(szName), NULL))
        {
            FatalError("SetupGetStringFieldW failed\n");
            continue;
        }

        if (!SetupGetIntField(&InfContext, 2, &csidl))
            csidl = CSIDL_SYSTEM;

        hret = SHGetFolderPathW(NULL, csidl, NULL, 0, szPath);
        if (FAILED(hret))
        {
            FatalError("SHGetFolderPathW failed hret=0x%lx\n", hret);
            continue;
        }

        p = PathAddBackslash(szPath);
        wcscpy(p, szName);

        if (pItemsData && pNotify)
        {
            pNotify->Progress++;
            pNotify->CurrentItem = szName;

            DPRINT("RegisterTypeLibraries: Start step %ld\n", pNotify->Progress);
            SendMessage(pItemsData->hwndDlg, PM_STEP_START, 0, (LPARAM)pNotify);
        }

        hmod = LoadLibraryW(szPath);
        if (hmod == NULL)
        {
            FatalError("LoadLibraryW failed\n");
            continue;
        }

        __wine_register_resources_module(hmod);

        if (pItemsData && pNotify)
        {
            DPRINT("RegisterTypeLibraries: End step %ld\n", pNotify->Progress);
            SendMessage(pItemsData->hwndDlg, PM_STEP_END, 0, (LPARAM)pNotify);
        }

    } while (SetupFindNextLine(&InfContext, &InfContext));

    return TRUE;
}

static SERVICE_NOTIFYW PnpServiceNotify;

static VOID CALLBACK
PnpServiceStatusChanged(PVOID pParameter)
{
    UNREFERENCED_PARAMETER(pParameter);
}

DWORD
AllowSetupDeviceInstall(VOID)
{
    SC_HANDLE hSCManager, hService;
    SERVICE_STATUS ServiceStatus;
    DWORD Error = ERROR_SUCCESS;

    hSCManager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (hSCManager == NULL)
        return GetLastError();

    hService = OpenServiceW(hSCManager, L"PlugPlay", SERVICE_USER_DEFINED_CONTROL);
    if (hService == NULL)
    {
        Error = GetLastError();
        CloseServiceHandle(hSCManager);
        return Error;
    }

    if (!ControlService(hService, PNP_CONTROL_SETUP_DEVICES_READY, &ServiceStatus))
        Error = GetLastError();

    CloseServiceHandle(hService);
    CloseServiceHandle(hSCManager);
    return Error;
}

static BOOL
EnableUserModePnpManager(VOID)
{
    SC_HANDLE hSCManager = NULL;
    SC_HANDLE hService = NULL;
    SERVICE_STATUS_PROCESS ServiceStatus;
    BOOL bRet = FALSE;
    DWORD BytesNeeded, WaitTime, ErrorCode;

    hSCManager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (hSCManager == NULL)
    {
        DPRINT1("Unable to open the service control manager.\n");
        DPRINT1("Last Error %d\n", GetLastError());
        goto cleanup;
    }

    hService = OpenServiceW(hSCManager,
                            L"PlugPlay",
                            SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_QUERY_STATUS);
    if (hService == NULL)
    {
        DPRINT1("Unable to open PlugPlay service\n");
        goto cleanup;
    }

    bRet = ChangeServiceConfigW(hService,
                                SERVICE_NO_CHANGE,
                                SERVICE_AUTO_START,
                                SERVICE_NO_CHANGE,
                                NULL, NULL, NULL,
                                NULL, NULL, NULL, NULL);
    if (!bRet)
    {
        DPRINT1("Unable to change the service configuration\n");
        goto cleanup;
    }

    bRet = StartServiceW(hService, 0, NULL);
    if (!bRet && (GetLastError() != ERROR_SERVICE_ALREADY_RUNNING))
    {
        DPRINT1("Unable to start service\n");
        goto cleanup;
    }

    PnpServiceNotify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
    PnpServiceNotify.pfnNotifyCallback = PnpServiceStatusChanged;
    NotifyServiceStatusChangeW(hService,
                               SERVICE_NOTIFY_STOPPED | SERVICE_NOTIFY_STOP_PENDING | SERVICE_NOTIFY_RUNNING |
                               SERVICE_NOTIFY_CONTINUE_PENDING | SERVICE_NOTIFY_PAUSE_PENDING | SERVICE_NOTIFY_PAUSED,
                               &PnpServiceNotify);

    while (TRUE)
    {
        bRet = QueryServiceStatusEx(hService,
                                    SC_STATUS_PROCESS_INFO,
                                    (LPBYTE)&ServiceStatus,
                                    sizeof(ServiceStatus),
                                    &BytesNeeded);
        if (!bRet)
        {
            DPRINT1("QueryServiceStatusEx() failed for PlugPlay service (error 0x%x)\n", GetLastError());
            goto cleanup;
        }

        if (ServiceStatus.dwCurrentState != SERVICE_START_PENDING)
            break;

        WaitTime = ServiceStatus.dwWaitHint / 10;
        if (WaitTime < 1000) WaitTime = 1000;
        else if (WaitTime > 10000) WaitTime = 10000;
        SleepEx(WaitTime, TRUE);
    };

    if (ServiceStatus.dwCurrentState != SERVICE_RUNNING)
    {
        bRet = FALSE;
        DPRINT1("Failed to start PlugPlay service\n");
        goto cleanup;
    }

    ErrorCode = AllowSetupDeviceInstall();
    if (ErrorCode != ERROR_SUCCESS)
    {
        DPRINT1("PlugPlay refused the device installation (Error %lu)\n", ErrorCode);
        goto cleanup;
    }

    bRet = TRUE;

cleanup:
    if (hService != NULL)
        CloseServiceHandle(hService);
    if (hSCManager != NULL)
        CloseServiceHandle(hSCManager);
    return bRet;
}

static VOID
DisplayDeviceBootStatus(
    _In_ ULONG Completed,
    _In_ ULONG Total)
{
    WCHAR Phase[256];
    WCHAR Text[272];
    UNICODE_STRING String;

    if (!LoadStringW(hDllInstance, IDS_STATUS_INSTALL_DEV, Phase, ARRAYSIZE(Phase)))
        Phase[0] = UNICODE_NULL;
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s %lu%%\r\n", Phase,
                     Total == 0 ? 0 : Completed >= Total ? 100 : Completed * 100 / Total);
    RtlInitUnicodeString(&String, Text);
    NtDisplayString(&String);
}

static BOOL
QueryDeviceInstallProgress(
    _Out_ PULONG InstalledDevices,
    _Out_ PULONG TotalDevices)
{
    HDEVINFO DeviceInfoSet;
    SP_DEVINFO_DATA DeviceInfoData;
    WCHAR ClassName[MAX_PATH];
    WCHAR DeviceInstanceId[MAX_DEVICE_ID_LEN];
    DWORD RequiredSize;
    DWORD Error;
    DWORD Index;

    *InstalledDevices = 0;
    *TotalDevices = 0;
    DeviceInfoSet = SetupDiGetClassDevsW(NULL,
                                         NULL,
                                         NULL,
                                         DIGCF_ALLCLASSES);
    if (DeviceInfoSet == INVALID_HANDLE_VALUE)
        return FALSE;

    DeviceInfoData.cbSize = sizeof(DeviceInfoData);
    for (Index = 0;
         SetupDiEnumDeviceInfo(DeviceInfoSet, Index, &DeviceInfoData);
         ++Index)
    {
        if (SetupDiGetDeviceInstanceIdW(DeviceInfoSet,
                                        &DeviceInfoData,
                                        DeviceInstanceId,
                                        ARRAYSIZE(DeviceInstanceId),
                                        NULL) &&
            !lstrcmpiW(DeviceInstanceId, L"HTREE\\ROOT\\0"))
        {
            continue;
        }

        ++*TotalDevices;
        if (SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet,
                                              &DeviceInfoData,
                                              SPDRP_CLASS,
                                              NULL,
                                              (PBYTE)ClassName,
                                              sizeof(ClassName),
                                              &RequiredSize))
        {
            ++*InstalledDevices;
        }
    }

    Error = GetLastError();
    SetupDiDestroyDeviceInfoList(DeviceInfoSet);
    return Error == ERROR_NO_MORE_ITEMS;
}

static DWORD
WaitForDeviceInstall(
    _In_ BOOL ShowStatus,
    _Out_ PULONG InstalledDevices,
    _Out_ PULONG TotalDevices)
{
    ULONG LastInstalled = (ULONG)-1;
    ULONG LastTotal = (ULONG)-1;
    DWORD WaitResult;

    *InstalledDevices = 0;
    *TotalDevices = 0;
    do
    {
        if (QueryDeviceInstallProgress(InstalledDevices, TotalDevices) &&
            (*InstalledDevices != LastInstalled || *TotalDevices != LastTotal))
        {
            if (ShowStatus)
                DisplayDeviceBootStatus(*InstalledDevices, *TotalDevices);
            LastInstalled = *InstalledDevices;
            LastTotal = *TotalDevices;
        }

        WaitResult = CMP_WaitNoPendingInstallEvents(150);
    } while (WaitResult == WAIT_TIMEOUT);

    if (WaitResult == WAIT_OBJECT_0 &&
        QueryDeviceInstallProgress(InstalledDevices, TotalDevices))
    {
        if (ShowStatus)
            DisplayDeviceBootStatus(*InstalledDevices, *TotalDevices);
    }

    return WaitResult;
}

static LONG
ReadRegSzKey(
    IN HKEY hKey,
    IN LPCWSTR pszKey,
    OUT LPWSTR* pValue)
{
    LONG rc;
    DWORD dwType;
    DWORD cbData = 0;
    LPWSTR pwszValue;

    if (!pValue)
        return ERROR_INVALID_PARAMETER;

    *pValue = NULL;
    rc = RegQueryValueExW(hKey, pszKey, NULL, &dwType, NULL, &cbData);
    if (rc != ERROR_SUCCESS)
        return rc;
    if (dwType != REG_SZ)
        return ERROR_FILE_NOT_FOUND;
    pwszValue = HeapAlloc(GetProcessHeap(), 0, cbData + sizeof(WCHAR));
    if (!pwszValue)
        return ERROR_NOT_ENOUGH_MEMORY;
    rc = RegQueryValueExW(hKey, pszKey, NULL, NULL, (LPBYTE)pwszValue, &cbData);
    if (rc != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, pwszValue);
        return rc;
    }
    /* NULL-terminate the string */
    pwszValue[cbData / sizeof(WCHAR)] = '\0';

    *pValue = pwszValue;
    return ERROR_SUCCESS;
}

static BOOL
IsConsoleBoot(VOID)
{
    HKEY hControlKey = NULL;
    LPWSTR pwszSystemStartOptions = NULL;
    LPWSTR pwszCurrentOption, pwszNextOption; /* Pointers into SystemStartOptions */
    BOOL bConsoleBoot = FALSE;
    LONG rc;

    rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                       L"SYSTEM\\CurrentControlSet\\Control",
                       0,
                       KEY_QUERY_VALUE,
                       &hControlKey);
    if (rc != ERROR_SUCCESS)
        goto cleanup;

    rc = ReadRegSzKey(hControlKey, L"SystemStartOptions", &pwszSystemStartOptions);
    if (rc != ERROR_SUCCESS)
        goto cleanup;

    /* Check for CONSOLE switch in SystemStartOptions */
    pwszCurrentOption = pwszSystemStartOptions;
    while (pwszCurrentOption)
    {
        pwszNextOption = wcschr(pwszCurrentOption, L' ');
        if (pwszNextOption)
            *pwszNextOption = L'\0';
        if (_wcsicmp(pwszCurrentOption, L"CONSOLE") == 0)
        {
            DPRINT("Found %S. Switching to console boot\n", pwszCurrentOption);
            bConsoleBoot = TRUE;
            goto cleanup;
        }
        pwszCurrentOption = pwszNextOption ? pwszNextOption + 1 : NULL;
    }

cleanup:
    if (hControlKey != NULL)
        RegCloseKey(hControlKey);
    if (pwszSystemStartOptions)
        HeapFree(GetProcessHeap(), 0, pwszSystemStartOptions);
    return bConsoleBoot;
}

static VOID
PreprocessUnattend(VOID)
{
    WCHAR szPath[MAX_PATH];
    WCHAR szValue[MAX_PATH];
    BOOL bDefaultThemesOff;

    /* See also userinit/livecd.c!RunLiveCD() */
    GetWindowsDirectoryW(szPath, _countof(szPath));
    wcscat(szPath, L"\\unattend.inf");

    /*
     * Apply initial default theming
     */

    /* Check whether to use the classic theme (TRUE) instead of the default theme */
    bDefaultThemesOff = FALSE;
    if (GetPrivateProfileStringW(L"Shell", L"DefaultThemesOff", L"no", szValue, _countof(szValue), szPath) && *szValue)
        bDefaultThemesOff = (_wcsicmp(szValue, L"yes") == 0);

    if (!bDefaultThemesOff)
    {
        /* Retrieve an optional .theme (or .msstyles) override, defaulting to Aero */
        if (!GetPrivateProfileStringW(L"Shell", L"CustomDefaultThemeFile",
                                      L"%WINDIR%\\Resources\\Themes\\Aero\\aero.msstyles",
                                      szValue, _countof(szValue), szPath) || !*szValue)
            bDefaultThemesOff = TRUE; // Invalid override: fall back to the classic theme.
    }

    /* Enable the chosen theme, or use the classic theme */
    EnableVisualTheme(NULL, bDefaultThemesOff ? NULL : szValue);
}

static BOOL
CommonInstall(VOID)
{
    ULONG InstalledDevices = 0;
    ULONG TotalDevices = 0;
    BOOL ShowStatus = !IsConsoleBoot();
    BOOL bResult = FALSE;

    if (ShowStatus)
        DisplayDeviceBootStatus(0, 0);

    hSysSetupInf = SetupOpenInfFileW(L"syssetup.inf",
                                     NULL,
                                     INF_STYLE_WIN4,
                                     NULL);
    if (hSysSetupInf == INVALID_HANDLE_VALUE)
    {
        FatalError("SetupOpenInfFileW() failed to open 'syssetup.inf' (Error: %lu)\n", GetLastError());
        goto Exit;
    }

    if (!InstallSysSetupInfDevices())
    {
        FatalError("InstallSysSetupInfDevices() failed!\n");
        goto Exit;
    }

    if (!InstallSysSetupInfComponents(SPINST_ALL & ~SPINST_REGSVR))
    {
        FatalError("InstallSysSetupInfComponents() failed!\n");
        goto Exit;
    }

    if (!EnableUserModePnpManager())
    {
        FatalError("EnableUserModePnpManager() failed!\n");
        goto Exit;
    }

    if (WaitForDeviceInstall(ShowStatus,
                             &InstalledDevices,
                             &TotalDevices) != WAIT_OBJECT_0)
    {
        FatalError("CMP_WaitNoPendingInstallEvents() failed!\n");
        goto Exit;
    }

    bResult = TRUE;

Exit:
    if (bResult == FALSE)
    {
        if (hSysSetupInf != INVALID_HANDLE_VALUE)
            SetupCloseInfFile(hSysSetupInf);

    }

    return bResult;
}

static VOID
StartServiceAccountServices(VOID)
{
    LPENUM_SERVICE_STATUS_PROCESSW pServices = NULL;
    LPQUERY_SERVICE_CONFIGW pConfig = NULL;
    SC_HANDLE hManager, hService;
    DWORD dwBytesNeeded = 0, dwCount = 0, dwResume = 0, dwConfigSize = 0, i;
    BOOL bConfig;

    hManager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (hManager == NULL)
        return;

    EnumServicesStatusExW(hManager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_INACTIVE,
                          NULL, 0, &dwBytesNeeded, &dwCount, &dwResume, NULL);
    if (GetLastError() != ERROR_MORE_DATA)
        goto done;

    pServices = HeapAlloc(GetProcessHeap(), 0, dwBytesNeeded);
    if (pServices == NULL)
        goto done;

    dwResume = 0;
    if (!EnumServicesStatusExW(hManager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_INACTIVE,
                               (LPBYTE)pServices, dwBytesNeeded, &dwBytesNeeded, &dwCount, &dwResume, NULL))
    {
        goto done;
    }

    for (i = 0; i < dwCount; i++)
    {
        hService = OpenServiceW(hManager, pServices[i].lpServiceName, SERVICE_QUERY_CONFIG | SERVICE_START);
        if (hService == NULL)
            continue;

        bConfig = QueryServiceConfigW(hService, pConfig, dwConfigSize, &dwBytesNeeded);
        if (!bConfig && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
        {
            if (pConfig != NULL)
                HeapFree(GetProcessHeap(), 0, pConfig);
            dwConfigSize = dwBytesNeeded;
            pConfig = HeapAlloc(GetProcessHeap(), 0, dwConfigSize);
            if (pConfig == NULL)
                dwConfigSize = 0;
            else
                bConfig = QueryServiceConfigW(hService, pConfig, dwConfigSize, &dwBytesNeeded);
        }

        if (bConfig &&
            pConfig->dwStartType == SERVICE_AUTO_START &&
            pConfig->lpServiceStartName != NULL &&
            (_wcsicmp(pConfig->lpServiceStartName, L"NT AUTHORITY\\LocalService") == 0 ||
             _wcsicmp(pConfig->lpServiceStartName, L"NT AUTHORITY\\NetworkService") == 0))
        {
            StartServiceW(hService, 0, NULL);
        }

        CloseServiceHandle(hService);
    }

done:
    if (pConfig != NULL)
        HeapFree(GetProcessHeap(), 0, pConfig);
    if (pServices != NULL)
        HeapFree(GetProcessHeap(), 0, pServices);
    CloseServiceHandle(hManager);
}

static VOID CALLBACK
SpoolerStatusChanged(
    _In_ PVOID pParameter)
{
    PSERVICE_NOTIFYW pNotify = pParameter;

    *(PBOOL)pNotify->pContext = TRUE;
}

static BOOL
WaitForSpooler(VOID)
{
    SC_HANDLE hManager;
    SC_HANDLE hService;
    SERVICE_NOTIFYW Notify;
    BOOL bNotified = FALSE;
    BOOL bRunning = FALSE;
    DWORD dwError;

    hManager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (hManager == NULL)
        return FALSE;

    hService = OpenServiceW(hManager, L"Spooler", SERVICE_START | SERVICE_QUERY_STATUS);
    if (hService == NULL)
    {
        CloseServiceHandle(hManager);
        return FALSE;
    }

    if (StartServiceW(hService, 0, NULL) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING)
    {
        ZeroMemory(&Notify, sizeof(Notify));
        Notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
        Notify.pfnNotifyCallback = SpoolerStatusChanged;
        Notify.pContext = &bNotified;

        dwError = NotifyServiceStatusChangeW(hService, SERVICE_NOTIFY_RUNNING | SERVICE_NOTIFY_STOPPED, &Notify);
        while (dwError == ERROR_SUCCESS && !bNotified)
            SleepEx(INFINITE, TRUE);

        bRunning = bNotified && Notify.ServiceStatus.dwCurrentState == SERVICE_RUNNING;
    }

    CloseServiceHandle(hService);
    CloseServiceHandle(hManager);
    return bRunning;
}

static VOID
InstallPrinters(VOID)
{
    VOID (WINAPI *pPrintUIEntryW)(HWND, HINSTANCE, PCWSTR, DWORD);
    HMODULE hPrintUI;

    if (!WaitForSpooler())
    {
        DPRINT1("The print spooler is not running, no printer is installed\n");
        return;
    }

    hPrintUI = LoadLibraryW(L"printui.dll");
    if (hPrintUI == NULL)
        return;

    pPrintUIEntryW = (PVOID)GetProcAddress(hPrintUI, "PrintUIEntryW");
    if (pPrintUIEntryW != NULL)
    {
        pPrintUIEntryW(NULL, NULL,
                       L"/if /q /b \"LiberNT Print to File\" /f lntprint.inf /r FILE: /m \"LiberNT Print to File\"",
                       SW_HIDE);
    }

    FreeLibrary(hPrintUI);
}

static
BOOL
GetPreinstallUserName(
    _Out_writes_(cchUserName) PWSTR UserName,
    _In_ DWORD cchUserName)
{
    HKEY hKey;
    DWORD cbData = (cchUserName - 1) * sizeof(WCHAR);
    DWORD dwType;
    LONG Error;

    ZeroMemory(UserName, cchUserName * sizeof(WCHAR));
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                          0,
                          KEY_QUERY_VALUE,
                          &hKey);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    Error = RegQueryValueExW(hKey, L"DefaultUserName", NULL, &dwType, (PBYTE)UserName, &cbData);
    RegCloseKey(hKey);
    if (Error != ERROR_SUCCESS || dwType != REG_SZ)
    {
        UserName[0] = UNICODE_NULL;
        return FALSE;
    }

    return UserName[0] != UNICODE_NULL;
}

VOID
CreateMachineGuid(VOID)
{
    RPC_WSTR UuidString;
    UUID Uuid;
    HKEY hKey;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            L"SOFTWARE\\Microsoft\\Cryptography",
                            0,
                            NULL,
                            0,
                            KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                            NULL,
                            &hKey,
                            NULL);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Cannot open the Cryptography key (error %ld)\n", Error);
        return;
    }

    Error = RegQueryValueExW(hKey, L"MachineGuid", NULL, NULL, NULL, NULL);
    if (Error == ERROR_FILE_NOT_FOUND &&
        UuidCreate(&Uuid) == RPC_S_OK &&
        UuidToStringW(&Uuid, &UuidString) == RPC_S_OK)
    {
        Error = RegSetValueExW(hKey,
                               L"MachineGuid",
                               0,
                               REG_SZ,
                               (PBYTE)UuidString,
                               (DWORD)((wcslen((PCWSTR)UuidString) + 1) * sizeof(WCHAR)));
        RpcStringFreeW(&UuidString);
    }
    if (Error != ERROR_SUCCESS)
        DPRINT1("Cannot create the machine GUID (error %ld)\n", Error);

    RegCloseKey(hKey);
}

#define SYSTEM_ID_SEED_BYTES 32
#define SYSTEM_ID_SEED_VARIABLE L"SystemIdentificationSeed"
#define SYSTEM_ID_SEED_VENDOR L"{8af810c6-b3f8-47db-b467-966847f996dc}"

static
DWORD
ReadFirmwareSystemIdSeed(
    _Out_writes_bytes_(SYSTEM_ID_SEED_BYTES) PBYTE Seed,
    _In_ BOOL AllowCreate)
{
    DWORD Length;

    Length = GetFirmwareEnvironmentVariableExW(SYSTEM_ID_SEED_VARIABLE,
                                               SYSTEM_ID_SEED_VENDOR,
                                               Seed,
                                               SYSTEM_ID_SEED_BYTES,
                                               NULL);
    if (Length == SYSTEM_ID_SEED_BYTES)
        return ERROR_SUCCESS;
    if (Length != 0)
        return ERROR_INVALID_DATA;
    if (GetLastError() != ERROR_ENVVAR_NOT_FOUND || !AllowCreate)
        return GetLastError();

    if (!RtlGenRandom(Seed, SYSTEM_ID_SEED_BYTES) ||
        !SetFirmwareEnvironmentVariableExW(SYSTEM_ID_SEED_VARIABLE,
                                           SYSTEM_ID_SEED_VENDOR,
                                           Seed,
                                           SYSTEM_ID_SEED_BYTES,
                                           VARIABLE_ATTRIBUTE_NON_VOLATILE |
                                           VARIABLE_ATTRIBUTE_BOOTSERVICE_ACCESS |
                                           VARIABLE_ATTRIBUTE_RUNTIME_ACCESS))
    {
        return GetLastError();
    }

    return ERROR_SUCCESS;
}

VOID
CreateSystemIdSeed(
    _In_ BOOL AllowFirmwareWrite)
{
    BYTE Seed[SYSTEM_ID_SEED_BYTES];
    DWORD Source = SystemIdentificationSource_Registry;
    HKEY hKey;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            L"SOFTWARE\\LiberNT\\SystemIdentification",
                            0,
                            NULL,
                            0,
                            KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                            NULL,
                            &hKey,
                            NULL);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Cannot open the system identification key (error %ld)\n", Error);
        return;
    }

    if (RegQueryValueExW(hKey, L"Seed", NULL, NULL, NULL, NULL) != ERROR_FILE_NOT_FOUND)
    {
        RegCloseKey(hKey);
        return;
    }

    /* TODO: Take the TPM source (endorsement key) first when a TPM is present; UEFI is used instead. */
    if (pSetupEnablePrivilege(SE_SYSTEM_ENVIRONMENT_NAME, TRUE))
    {
        Error = ReadFirmwareSystemIdSeed(Seed, AllowFirmwareWrite);
        if (Error == ERROR_SUCCESS)
            Source = SystemIdentificationSource_Uefi;
        else
            DPRINT1("No firmware system identification seed (error %ld)\n", Error);
        pSetupEnablePrivilege(SE_SYSTEM_ENVIRONMENT_NAME, FALSE);
    }

    if (Source == SystemIdentificationSource_Registry && !RtlGenRandom(Seed, sizeof(Seed)))
    {
        DPRINT1("Cannot generate the system identification seed\n");
        RegCloseKey(hKey);
        return;
    }

    Error = RegSetValueExW(hKey, L"Source", 0, REG_DWORD, (PBYTE)&Source, sizeof(Source));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(hKey, L"Seed", 0, REG_BINARY, Seed, sizeof(Seed));
    if (Error != ERROR_SUCCESS)
        DPRINT1("Cannot store the system identification seed (error %ld)\n", Error);

    SecureZeroMemory(Seed, sizeof(Seed));
    RegCloseKey(hKey);
}

static
VOID
ScheduleFirstBootSetup(VOID)
{
    WCHAR Path[MAX_PATH];
    HKEY hKey;
    LONG Error;
    UINT Length;

    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    if (Length == 0 || Length + wcslen(L"\\oobe\\oobe.exe") >= ARRAYSIZE(Path))
        return;
    wcscat(Path, L"\\oobe\\oobe.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        return;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                            0,
                            NULL,
                            0,
                            KEY_SET_VALUE,
                            NULL,
                            &hKey,
                            NULL);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Could not schedule the first-boot setup (error %ld)\n", Error);
        return;
    }

    RegSetValueExW(hKey, L"OOBE", 0, REG_SZ, (PBYTE)Path, (DWORD)((wcslen(Path) + 1) * sizeof(WCHAR)));
    RegCloseKey(hKey);
}

static
LONG
EndSystemSetup(VOID)
{
    HKEY hKey;
    DWORD dwValue = 0;
    LONG Error;

    Error = RegFlushKey(HKEY_LOCAL_MACHINE);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", 0, KEY_SET_VALUE, &hKey);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = RegSetValueExW(hKey, L"SystemSetupInProgress", 0, REG_DWORD, (PBYTE)&dwValue, sizeof(dwValue));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(hKey, L"SetupType", 0, REG_DWORD, (PBYTE)&dwValue, sizeof(dwValue));
    if (Error == ERROR_SUCCESS)
        Error = RegFlushKey(hKey);
    RegCloseKey(hKey);

    return Error;
}

static
VOID
LoadSystemProfile(VOID)
{
    PROFILEINFOW ProfileInfo;
    HANDLE hToken;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_DUPLICATE, &hToken))
        return;

    ZeroMemory(&ProfileInfo, sizeof(ProfileInfo));
    ProfileInfo.dwSize = sizeof(ProfileInfo);
    ProfileInfo.dwFlags = PI_NOUI;
    ProfileInfo.lpUserName = L"SYSTEM";
    if (LoadUserProfileW(hToken, &ProfileInfo))
        RegCloseKey(ProfileInfo.hProfile);
    else
        DPRINT1("LoadUserProfileW() for the system account failed (Error %lu)\n", GetLastError());

    CloseHandle(hToken);
}

static
DWORD
InstallLiveCD(VOID)
{
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    LPVOID lpEnvironment;
    HANDLE hToken = NULL;
    BOOL bRes;
    WCHAR UserName[UNLEN + 1];
    WCHAR ComputerName[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD cchComputerName = ARRAYSIZE(ComputerName);
    ITEMSDATA ItemsData = { NULL };
    REGISTRATIONNOTIFY Notify;
    BOOL bPreinstall;
    NTSTATUS Status;

    PreprocessUnattend();
    InitializeProgramFilesDir();
    if (!CommonInstall())
        goto error;
    CreateMachineGuid();

    bPreinstall = GetPreinstallUserName(UserName, ARRAYSIZE(UserName));
    CreateSystemIdSeed(bPreinstall);
    if (bPreinstall)
    {
        if (!InitializeProfiles())
            goto error;
        InitializeDefaultUserLocale();
        if (SaveDefaultUserHive() != ERROR_SUCCESS || !CopySystemProfile(0))
            goto error;
        LoadSystemProfile();
        if (!GetComputerNameW(ComputerName, &cchComputerName))
            goto error;
        Status = SetAccountsDomainSid(NULL, ComputerName);
        if (!NT_SUCCESS(Status))
            goto error;
        ZeroMemory(&Notify, sizeof(Notify));
        InstallSecurity(&ItemsData, &Notify);
    }
    else
    {
        InstallLiveCDPrivileges();
    }

    /* Install the TCP/IP protocol driver */
    bRes = InstallNetworkComponent(L"MS_TCPIP", FALSE);
    if (!bRes && GetLastError() != ERROR_FILE_NOT_FOUND)
    {
        DPRINT("InstallNetworkComponent() failed with error 0x%lx\n", GetLastError());
    }
    else
    {
        /* Start the TCP/IP protocol driver */
        SetupStartService(L"Tcpip", FALSE);
        SetupStartService(L"Dhcp", FALSE);
        SetupStartService(L"Dnscache", FALSE);
    }

    /* Register components */
    _SEH2_TRY
    {
        if (!SetupInstallFromInfSectionW(NULL,
                                         hSysSetupInf, L"RegistrationLiveCD",
                                         SPINST_ALL,
                                         0, NULL, 0, NULL, NULL, NULL, NULL))
        {
            DPRINT1("SetupInstallFromInfSectionW failed!\n");
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        DPRINT1("Catching exception\n");
    }
    _SEH2_END;

    SetupCloseInfFile(hSysSetupInf);

    StartServiceAccountServices();
    InstallPrinters();

    if (bPreinstall)
    {
        Status = CreateTargetAccount(UserName, L"");
        if (!NT_SUCCESS(Status) && Status != STATUS_USER_EXISTS)
            goto error;
        ScheduleFirstBootSetup();
        if (EndSystemSetup() != ERROR_SUCCESS)
            goto error;
        return 0;
    }

    /* Run the shell with a fresh system environment, as winlogon does for
     * a shell without a user token: ours was inherited from SMSS before it
     * wrote the per-boot variables such as PROCESSOR_IDENTIFIER. */
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &hToken) ||
        !CreateEnvironmentBlock(&lpEnvironment, hToken, TRUE))
        lpEnvironment = NULL;
    if (hToken)
        CloseHandle(hToken);

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    bRes = CreateProcessW(L"userinit.exe",
                          NULL,
                          NULL,
                          NULL,
                          FALSE,
                          CREATE_UNICODE_ENVIRONMENT,
                          lpEnvironment,
                          NULL,
                          &StartupInfo,
                          &ProcessInformation);
    if (lpEnvironment)
        DestroyEnvironmentBlock(lpEnvironment);
    if (!bRes)
        goto error;

    CloseHandle(ProcessInformation.hThread);
    CloseHandle(ProcessInformation.hProcess);

    return 0;

error:
    MessageBoxW(
        NULL,
        L"Failed to load LiveCD! You can shutdown your computer, or press ENTER to reboot.",
        L"LiberNT LiveCD",
        MB_OK);
    if (!pSetupEnablePrivilege(SE_SHUTDOWN_NAME, TRUE))
        DPRINT1("pSetupEnablePrivilege(SE_SHUTDOWN_NAME) failed (Error %lu)\n", GetLastError());
    ExitWindowsEx(EWX_REBOOT, 0);
    return 0;
}



BOOL
InitializeProgramFilesDir(VOID)
{
    LONG Error;
    HKEY hKey;
    DWORD dwLength;
    WCHAR szProgramFilesDirPath[MAX_PATH];
    WCHAR szCommonFilesDirPath[MAX_PATH];
    WCHAR szBuffer[MAX_PATH];
#ifdef _WIN64
    WCHAR szNativeProgramFilesDirPath[MAX_PATH];
    WCHAR szNativeCommonFilesDirPath[MAX_PATH];
#endif

    /* Load 'Program Files' location */
    if (!LoadStringW(hDllInstance,
                     IDS_PROGRAMFILES,
                     szBuffer,
                     ARRAYSIZE(szBuffer)))
    {
        DPRINT1("Error: %lu\n", GetLastError());
        return FALSE;
    }

    if (!LoadStringW(hDllInstance,
                     IDS_COMMONFILES,
                     szCommonFilesDirPath,
                     ARRAYSIZE(szCommonFilesDirPath)))
    {
        DPRINT1("Warning: %lu\n", GetLastError());
    }

    /* Expand it */
    if (!ExpandEnvironmentStringsW(szBuffer,
                                   szProgramFilesDirPath,
                                   ARRAYSIZE(szProgramFilesDirPath)))
    {
        DPRINT1("Error: %lu\n", GetLastError());
        return FALSE;
    }

    wcscpy(szBuffer, szProgramFilesDirPath);
    wcscat(szBuffer, L"\\");
    wcscat(szBuffer, szCommonFilesDirPath);

    if (!ExpandEnvironmentStringsW(szBuffer,
                                   szCommonFilesDirPath,
                                   ARRAYSIZE(szCommonFilesDirPath)))
    {
        DPRINT1("Warning: %lu\n", GetLastError());
    }

    /* Store it */
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                          0,
                          KEY_SET_VALUE,
                          &hKey);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Error: %lu\n", Error);
        return FALSE;
    }

    dwLength = (wcslen(szProgramFilesDirPath) + 1) * sizeof(WCHAR);
    Error = RegSetValueExW(hKey,
                           L"ProgramFilesDir",
                           0,
                           REG_SZ,
                           (LPBYTE)szProgramFilesDirPath,
                           dwLength);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Error: %lu\n", Error);
        RegCloseKey(hKey);
        return FALSE;
    }

    dwLength = (wcslen(szCommonFilesDirPath) + 1) * sizeof(WCHAR);
    Error = RegSetValueExW(hKey,
                           L"CommonFilesDir",
                           0,
                           REG_SZ,
                           (LPBYTE)szCommonFilesDirPath,
                           dwLength);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Warning: %lu\n", Error);
    }

    RegCloseKey(hKey);

    /* Create directory */
    // FIXME: Security!
    if (!CreateDirectoryW(szProgramFilesDirPath, NULL))
    {
        if (GetLastError() != ERROR_ALREADY_EXISTS &&
            GetFileAttributesW(szProgramFilesDirPath) == INVALID_FILE_ATTRIBUTES)
        {
            DPRINT1("Error: %lu\n", GetLastError());
            return FALSE;
        }
    }

    /* Create directory */
    // FIXME: Security!
    if (!CreateDirectoryW(szCommonFilesDirPath, NULL))
    {
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            DPRINT1("Warning: %lu\n", GetLastError());
            // return FALSE;
        }
    }

#ifdef _WIN64
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                          0,
                          KEY_SET_VALUE,
                          &hKey);
    if (Error == ERROR_SUCCESS)
    {
        dwLength = (wcslen(szProgramFilesDirPath) + 1) * sizeof(WCHAR);
        Error = RegSetValueExW(hKey,
                               L"ProgramW6432Dir",
                               0,
                               REG_SZ,
                               (LPBYTE)szProgramFilesDirPath,
                               dwLength);
        if (Error != ERROR_SUCCESS)
        {
            DPRINT1("Warning: %lu\n", Error);
        }

        dwLength = (wcslen(szCommonFilesDirPath) + 1) * sizeof(WCHAR);
        Error = RegSetValueExW(hKey,
                               L"CommonW6432Dir",
                               0,
                               REG_SZ,
                               (LPBYTE)szCommonFilesDirPath,
                               dwLength);
        if (Error != ERROR_SUCCESS)
        {
            DPRINT1("Warning: %lu\n", Error);
        }

        RegCloseKey(hKey);
    }
    else
    {
        DPRINT1("Warning: %lu\n", Error);
    }

    if (!LoadStringW(hDllInstance,
                     IDS_COMMONFILES,
                     szBuffer,
                     ARRAYSIZE(szBuffer)))
    {
        DPRINT1("Warning: %lu\n", GetLastError());
        return TRUE;
    }

    wcscpy(szNativeProgramFilesDirPath, szProgramFilesDirPath);
    wcscpy(szNativeCommonFilesDirPath, szCommonFilesDirPath);
    wcscat(szProgramFilesDirPath, L" (x86)");
    wcscpy(szCommonFilesDirPath, szProgramFilesDirPath);
    wcscat(szCommonFilesDirPath, L"\\");
    wcscat(szCommonFilesDirPath, szBuffer);

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            L"SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion",
                            0,
                            NULL,
                            0,
                            KEY_SET_VALUE,
                            NULL,
                            &hKey,
                            NULL);
    if (Error == ERROR_SUCCESS)
    {
        const struct
        {
            PCWSTR Name;
            PCWSTR Value;
        } Values[] =
        {
            { L"ProgramFilesDir", szProgramFilesDirPath },
            { L"CommonFilesDir", szCommonFilesDirPath },
            { L"ProgramFilesDir (x86)", szProgramFilesDirPath },
            { L"CommonFilesDir (x86)", szCommonFilesDirPath },
            { L"ProgramW6432Dir", szNativeProgramFilesDirPath },
            { L"CommonW6432Dir", szNativeCommonFilesDirPath },
        };
        ULONG Index;

        for (Index = 0; Index < ARRAYSIZE(Values); Index++)
        {
            dwLength = (wcslen(Values[Index].Value) + 1) * sizeof(WCHAR);
            Error = RegSetValueExW(hKey, Values[Index].Name, 0, REG_SZ, (LPBYTE)Values[Index].Value, dwLength);
            if (Error != ERROR_SUCCESS)
                DPRINT1("Warning: %lu\n", Error);
        }
        RegCloseKey(hKey);
    }
    else
    {
        DPRINT1("Warning: %lu\n", Error);
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                          0,
                          KEY_SET_VALUE,
                          &hKey);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Warning: %lu\n", Error);
        return TRUE;
    }

    dwLength = (wcslen(szProgramFilesDirPath) + 1) * sizeof(WCHAR);
    Error = RegSetValueExW(hKey,
                           L"ProgramFilesDir (x86)",
                           0,
                           REG_SZ,
                           (LPBYTE)szProgramFilesDirPath,
                           dwLength);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Warning: %lu\n", Error);
    }

    dwLength = (wcslen(szCommonFilesDirPath) + 1) * sizeof(WCHAR);
    Error = RegSetValueExW(hKey,
                           L"CommonFilesDir (x86)",
                           0,
                           REG_SZ,
                           (LPBYTE)szCommonFilesDirPath,
                           dwLength);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Warning: %lu\n", Error);
    }

    RegCloseKey(hKey);

    if (!CreateDirectoryW(szProgramFilesDirPath, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        DPRINT1("Warning: %lu\n", GetLastError());
    }

    if (!CreateDirectoryW(szCommonFilesDirPath, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        DPRINT1("Warning: %lu\n", GetLastError());
    }
#endif

    return TRUE;
}


VOID
InitializeDefaultUserLocale(VOID)
{
    WCHAR szBuffer[80];
    PWSTR ptr;
    HKEY hLocaleKey;
    DWORD ret;
    DWORD dwSize;
    LCID lcid;
    INT i;

    struct {LCTYPE LCType; PWSTR pValue;} LocaleData[] = {
        /* Number */
        {LOCALE_SDECIMAL, L"sDecimal"},
        {LOCALE_STHOUSAND, L"sThousand"},
        {LOCALE_SNEGATIVESIGN, L"sNegativeSign"},
        {LOCALE_SPOSITIVESIGN, L"sPositiveSign"},
        {LOCALE_SGROUPING, L"sGrouping"},
        {LOCALE_SLIST, L"sList"},
        {LOCALE_SNATIVEDIGITS, L"sNativeDigits"},
        {LOCALE_INEGNUMBER, L"iNegNumber"},
        {LOCALE_IDIGITS, L"iDigits"},
        {LOCALE_ILZERO, L"iLZero"},
        {LOCALE_IMEASURE, L"iMeasure"},
        {LOCALE_IDIGITSUBSTITUTION, L"NumShape"},

        /* Currency */
        {LOCALE_SCURRENCY, L"sCurrency"},
        {LOCALE_SMONDECIMALSEP, L"sMonDecimalSep"},
        {LOCALE_SMONTHOUSANDSEP, L"sMonThousandSep"},
        {LOCALE_SMONGROUPING, L"sMonGrouping"},
        {LOCALE_ICURRENCY, L"iCurrency"},
        {LOCALE_INEGCURR, L"iNegCurr"},
        {LOCALE_ICURRDIGITS, L"iCurrDigits"},

        /* Time */
        {LOCALE_STIMEFORMAT, L"sTimeFormat"},
        {LOCALE_STIME, L"sTime"},
        {LOCALE_S1159, L"s1159"},
        {LOCALE_S2359, L"s2359"},
        {LOCALE_ITIME, L"iTime"},
        {LOCALE_ITIMEMARKPOSN, L"iTimePrefix"},
        {LOCALE_ITLZERO, L"iTLZero"},

        /* Date */
        {LOCALE_SLONGDATE, L"sLongDate"},
        {LOCALE_SSHORTDATE, L"sShortDate"},
        {LOCALE_SDATE, L"sDate"},
        {LOCALE_IFIRSTDAYOFWEEK, L"iFirstDayOfWeek"},
        {LOCALE_IFIRSTWEEKOFYEAR, L"iFirstWeekOfYear"},
        {LOCALE_IDATE, L"iDate"},
        {LOCALE_ICALENDARTYPE, L"iCalendarType"},

        /* Misc */
        {LOCALE_SCOUNTRY, L"sCountry"},
        {LOCALE_SABBREVLANGNAME, L"sLanguage"},
        {LOCALE_ICOUNTRY, L"iCountry"},
        {0, NULL}};

    ret = RegOpenKeyExW(HKEY_USERS,
                        L".DEFAULT\\Control Panel\\International",
                        0,
                        KEY_READ | KEY_WRITE,
                        &hLocaleKey);
    if (ret != ERROR_SUCCESS)
    {
        return;
    }

    dwSize = 9 * sizeof(WCHAR);
    ret = RegQueryValueExW(hLocaleKey,
                           L"Locale",
                           NULL,
                           NULL,
                           (PBYTE)szBuffer,
                           &dwSize);
    if (ret != ERROR_SUCCESS)
        goto done;

    lcid = (LCID)wcstoul(szBuffer, &ptr, 16);
    if (lcid == 0)
        goto done;

    i = 0;
    while (LocaleData[i].pValue != NULL)
    {
        if (GetLocaleInfoW(lcid,
                           LocaleData[i].LCType | LOCALE_NOUSEROVERRIDE,
                           szBuffer,
                           ARRAYSIZE(szBuffer)))
        {
            RegSetValueExW(hLocaleKey,
                           LocaleData[i].pValue,
                           0,
                           REG_SZ,
                           (PBYTE)szBuffer,
                           (wcslen(szBuffer) + 1) * sizeof(WCHAR));
        }

        i++;
    }

done:
    RegCloseKey(hLocaleKey);
}


DWORD
SaveDefaultUserHive(VOID)
{
    WCHAR szDefaultUserHive[MAX_PATH];
    HKEY hUserKey = NULL;
    DWORD cchSize;
    DWORD dwError;

    DPRINT("SaveDefaultUserHive()\n");

    cchSize = ARRAYSIZE(szDefaultUserHive);
    GetDefaultUserProfileDirectoryW(szDefaultUserHive, &cchSize);

    wcscat(szDefaultUserHive, L"\\ntuser.dat");

    dwError = RegOpenKeyExW(HKEY_USERS,
                            L".DEFAULT",
                            0,
                            KEY_READ,
                            &hUserKey);
    if (dwError != ERROR_SUCCESS)
    {
        DPRINT1("RegOpenKeyExW() failed (Error %lu)\n", dwError);
        return dwError;
    }

    if (!pSetupEnablePrivilege(SE_BACKUP_NAME, TRUE))
        DPRINT1("pSetupEnablePrivilege(SE_BACKUP_NAME) failed (Error %lu)\n", GetLastError());

    /* Save the Default hive */
    dwError = RegSaveKeyExW(hUserKey,
                            szDefaultUserHive,
                            NULL,
                            REG_STANDARD_FORMAT);
    if (dwError == ERROR_ALREADY_EXISTS)
    {
        WCHAR szBackupHive[MAX_PATH];

        /* Build the backup hive file name by replacing the extension */
        wcscpy(szBackupHive, szDefaultUserHive);
        wcscpy(&szBackupHive[wcslen(szBackupHive) - 4], L".bak");

        /* Back up the existing default user hive by renaming it, replacing any possible existing old backup */
        if (!MoveFileExW(szDefaultUserHive,
                         szBackupHive,
                         MOVEFILE_REPLACE_EXISTING))
        {
            dwError = GetLastError();
            DPRINT1("Failed to create a default-user hive backup '%S', MoveFileExW failed (Error %lu)\n",
                    szBackupHive, dwError);
        }
        else
        {
            /* The backup has been done, retry saving the Default hive */
            dwError = RegSaveKeyExW(hUserKey,
                                    szDefaultUserHive,
                                    NULL,
                                    REG_STANDARD_FORMAT);
        }
    }
    if (dwError != ERROR_SUCCESS)
    {
        DPRINT1("RegSaveKeyExW() failed (Error %lu)\n", dwError);
    }

    pSetupEnablePrivilege(SE_BACKUP_NAME, FALSE);

    RegCloseKey(hUserKey);

    if (dwError == ERROR_SUCCESS)
    {
        DWORD Attributes = GetFileAttributesW(szDefaultUserHive);

        if (Attributes == INVALID_FILE_ATTRIBUTES ||
            (!(Attributes & FILE_ATTRIBUTE_HIDDEN) &&
             !SetFileAttributesW(szDefaultUserHive,
                                 (Attributes & ~FILE_ATTRIBUTE_NORMAL) | FILE_ATTRIBUTE_HIDDEN)))
        {
            DPRINT1("Could not hide the default user hive (Error %lu)\n", GetLastError());
        }
    }

    return dwError;
}



/*
 * Standard Windows-compatible export, which dispatches
 * to either 'InstallTargetSystem' or 'InstallLiveCD'.
 */
INT
WINAPI
InstallWindowsNt(INT argc, WCHAR** argv)
{
    INT i;
    PWSTR p;

    for (i = 0; i < argc; ++i)
    {
        p = argv[i];
        if (*p == L'-')
        {
            p++;

            // NOTE: On Windows, "mini" means "minimal UI", and can be used
            // in addition to "newsetup"; these options are not exclusive.
            if (_wcsicmp(p, L"target") == 0)
                return (INT)InstallTargetSystem();
            else if (_wcsicmp(p, L"mini") == 0)
                return (INT)InstallLiveCD();

            /* Add support for other switches */
        }
    }

    return 0;
}


/*
 * @unimplemented
 */
DWORD WINAPI
SetupChangeFontSize(
    IN HANDLE hWnd,
    IN LPCWSTR lpszFontSize)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/*
 * @unimplemented
 */
DWORD WINAPI
SetupChangeLocaleEx(HWND hWnd,
                    LCID Lcid,
                    LPCWSTR lpSrcRootPath,
                    char Unknown,
                    DWORD dwUnused1,
                    DWORD dwUnused2)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/*
 * @implemented
 */
DWORD WINAPI
SetupChangeLocale(HWND hWnd, LCID Lcid)
{
    return SetupChangeLocaleEx(hWnd, Lcid, NULL, 0, 0, 0);
}


DWORD
WINAPI
SetupStartService(
    LPCWSTR lpServiceName,
    BOOL bWait)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    DWORD dwError = ERROR_SUCCESS;

    hManager = OpenSCManagerW(NULL,
                              NULL,
                              SC_MANAGER_ALL_ACCESS);
    if (hManager == NULL)
    {
        dwError = GetLastError();
        goto done;
    }

    hService = OpenServiceW(hManager,
                            lpServiceName,
                            SERVICE_START);
    if (hService == NULL)
    {
        dwError = GetLastError();
        goto done;
    }

    if (!StartService(hService, 0, NULL))
    {
        dwError = GetLastError();
        goto done;
    }

done:
    if (hService != NULL)
        CloseServiceHandle(hService);

    if (hManager != NULL)
        CloseServiceHandle(hManager);

    return dwError;
}
