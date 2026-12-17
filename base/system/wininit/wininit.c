/*
 * PROJECT:     LiberNT Windows Start-Up Application
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session 0 start-up: window station, LSA and service control manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <wincon.h>
#include <sddl.h>
#include <ndk/rtlfuncs.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(wininit);

static HANDLE ShutdownRequest;
static HANDLE ShutdownComplete;
static HANDLE ServicesProcess;

static
DWORD
GetWaitToKillServiceTimeout(VOID)
{
    WCHAR Value[16];
    DWORD Size = sizeof(Value);

    if (RegGetValueW(HKEY_LOCAL_MACHINE,
                     L"SYSTEM\\CurrentControlSet\\Control",
                     L"WaitToKillServiceTimeout",
                     RRF_RT_REG_SZ,
                     NULL,
                     Value,
                     &Size) != ERROR_SUCCESS)
    {
        return 20000;
    }
    return wcstoul(Value, NULL, 10);
}

static
DWORD
WINAPI
ShutdownThread(
    _In_ PVOID Parameter)
{
    LPTHREAD_START_ROUTINE CtrlRoutine;
    HANDLE Thread;

    UNREFERENCED_PARAMETER(Parameter);

    for (;;)
    {
        WaitForSingleObject(ShutdownRequest, INFINITE);

        CtrlRoutine = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CtrlRoutine");
        Thread = CtrlRoutine ? CreateRemoteThread(ServicesProcess,
                                                  NULL,
                                                  0,
                                                  CtrlRoutine,
                                                  (PVOID)(ULONG_PTR)CTRL_SHUTDOWN_EVENT,
                                                  0,
                                                  NULL)
                             : NULL;
        if (Thread)
        {
            WaitForSingleObject(Thread, GetWaitToKillServiceTimeout());
            CloseHandle(Thread);
        }
        else
        {
            ERR("WININIT: Could not notify the service control manager (error %lu)\n", GetLastError());
        }

        SetEvent(ShutdownComplete);
    }
    return 0;
}

static
BOOL
CreateShutdownEvents(VOID)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    HANDLE Thread;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)",
                                                              SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor,
                                                              NULL))
    {
        return FALSE;
    }

    ShutdownRequest = CreateEventW(&Attributes, FALSE, FALSE, L"WininitShutdownRequest");
    ShutdownComplete = CreateEventW(&Attributes, FALSE, FALSE, L"WininitShutdownComplete");
    LocalFree(Attributes.lpSecurityDescriptor);
    if (!ShutdownRequest || !ShutdownComplete)
        return FALSE;

    Thread = CreateThread(NULL, 0, ShutdownThread, NULL, 0, NULL);
    if (!Thread)
        return FALSE;
    CloseHandle(Thread);
    return TRUE;
}

/* Session notifications come from win32k, which this session already runs, so services may register them at once. */
static
HANDLE
CreateTermSrvReadyEvent(VOID)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    HANDLE Event;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"O:BAG:SYD:(A;;0x100000;;;WD)(A;;0x100000;;;AC)"
            L"(A;;0x100000;;;S-1-15-3-1024-1864111754-776273317-3666925027-2523908081-3792458206-3582472437-4114419977-1582884857)"
            L"(A;;0x2;;;SY)",
            SDDL_REVISION_1,
            &Attributes.lpSecurityDescriptor,
            NULL))
    {
        return NULL;
    }

    Event = CreateEventW(&Attributes, TRUE, TRUE, L"Global\\TermSrvReadyEvent");
    LocalFree(Attributes.lpSecurityDescriptor);
    return Event;
}

static
HANDLE
StartSystemProcess(
    _In_ PCWSTR ImageName,
    _In_ DWORD ProtectionLevel)
{
    STARTUPINFOEXW StartupInfo = { { sizeof(StartupInfo) } };
    DWORD CreationFlags = DETACHED_PROCESS;
    PROCESS_INFORMATION ProcessInformation;
    DECLSPEC_ALIGN(16) UCHAR AttributeBuffer[128];
    SIZE_T Size = sizeof(AttributeBuffer);
    BOOL Success;

    if (ProtectionLevel != PROTECTION_LEVEL_NONE)
    {
        StartupInfo.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)AttributeBuffer;
        if (!InitializeProcThreadAttributeList(StartupInfo.lpAttributeList, 1, 0, &Size) ||
            !UpdateProcThreadAttribute(StartupInfo.lpAttributeList,
                                       0,
                                       PROC_THREAD_ATTRIBUTE_PROTECTION_LEVEL,
                                       &ProtectionLevel,
                                       sizeof(ProtectionLevel),
                                       NULL,
                                       NULL))
        {
            ERR("WININIT: Failed to set the protection of %ls (error %lu)\n", ImageName, GetLastError());
            return NULL;
        }
        CreationFlags |= CREATE_PROTECTED_PROCESS | EXTENDED_STARTUPINFO_PRESENT;
    }
    else
    {
        StartupInfo.StartupInfo.cb = sizeof(StartupInfo.StartupInfo);
    }

    Success = CreateProcessW(ImageName,
                             NULL,
                             NULL,
                             NULL,
                             FALSE,
                             CreationFlags,
                             NULL,
                             NULL,
                             &StartupInfo.StartupInfo,
                             &ProcessInformation);
    if (!Success)
        ERR("WININIT: Failed to start %ls (error %lu)\n", ImageName, GetLastError());
    if (StartupInfo.lpAttributeList)
        DeleteProcThreadAttributeList(StartupInfo.lpAttributeList);
    if (!Success)
        return NULL;

    CloseHandle(ProcessInformation.hThread);
    return ProcessInformation.hProcess;
}

int
WINAPI
wWinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR lpCmdLine,
    _In_ int nShowCmd)
{
    HANDLE Processes[2];
    HWINSTA WindowStation;
    HDESK Desktop;

    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nShowCmd);

    if (!RegisterLogonProcess(GetCurrentProcessId(), TRUE))
        ERR("WININIT: Could not register as the session logon process\n");

    RtlSetProcessIsCritical(TRUE, NULL, FALSE);

    WindowStation = CreateWindowStationW(L"WinSta0", 0, MAXIMUM_ALLOWED, NULL);
    if (!WindowStation || !SetProcessWindowStation(WindowStation))
    {
        ERR("WININIT: Could not create WinSta0 (error %lu)\n", GetLastError());
    }
    else
    {
        if (!CreateDesktopW(L"Winlogon", NULL, NULL, 0, MAXIMUM_ALLOWED, NULL))
            ERR("WININIT: Could not create the Winlogon desktop (error %lu)\n", GetLastError());
        Desktop = CreateDesktopW(L"Default", NULL, NULL, 0, MAXIMUM_ALLOWED, NULL);
        if (!Desktop || !SetThreadDesktop(Desktop))
            ERR("WININIT: Could not use the Default desktop (error %lu)\n", GetLastError());
    }

    if (!CreateTermSrvReadyEvent())
        ERR("WININIT: Could not create the TermSrvReadyEvent (error %lu)\n", GetLastError());

    Processes[0] = StartSystemProcess(L"services.exe", PROTECTION_LEVEL_WINTCB_LIGHT);
    Processes[1] = StartSystemProcess(L"lsass.exe", PROTECTION_LEVEL_NONE);
    if (!Processes[0] || !Processes[1])
        return 1;

    ServicesProcess = Processes[0];
    if (!CreateShutdownEvents())
        ERR("WININIT: Could not set up the shutdown notification (error %lu)\n", GetLastError());

    WaitForMultipleObjects(ARRAYSIZE(Processes), Processes, TRUE, INFINITE);
    return 0;
}
