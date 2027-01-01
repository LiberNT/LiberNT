/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The live system's setup exits with success only once it has started the shell
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/syssetup/install.c"
#include <hostkernel32.h>

static BOOL InfOpens, ShellStarts;
static int ShellsStarted, Reboots;

HINSTANCE hDllInstance;
HINF hSysSetupInf;

ULONG __cdecl (DbgPrintEx)(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }
DWORD WINAPI GetLastError(VOID) { return ERROR_GEN_FAILURE; }
UINT WINAPI GetWindowsDirectoryW(LPWSTR Path, UINT Length) { wcscpy(Path, L"C:\\Windows"); return 10; }
DWORD WINAPI GetPrivateProfileStringW(LPCWSTR Section, LPCWSTR Key, LPCWSTR Default, LPWSTR Value, DWORD Length, LPCWSTR File)
{
    wcscpy(Value, wcscmp(Key, L"DefaultThemesOff") ? Default : L"yes");
    return (DWORD)wcslen(Value);
}
LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result) { return ERROR_FILE_NOT_FOUND; }
LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    return ERROR_ACCESS_DENIED;
}
int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Text, int Length) { return 0; }
VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source) { String->Buffer = (PWSTR)Source; }
NTSTATUS NTAPI NtDisplayString(PUNICODE_STRING String) { return STATUS_SUCCESS; }
VOID WINAPIV pSetupDebugPrint(PCWSTR File, INT Line, PCWSTR Tag, PCWSTR Message, ...) {}
int WINAPI MessageBoxA(HWND Window, LPCSTR Text, LPCSTR Caption, UINT Type) { return IDOK; }

HINF WINAPI SetupOpenInfFileW(PCWSTR Name, PCWSTR Class, DWORD Style, PUINT Line)
{
    return InfOpens ? (HINF)1 : INVALID_HANDLE_VALUE;
}
BOOL WINAPI SetupFindFirstLineW(HINF Inf, PCWSTR Section, PCWSTR Key, PINFCONTEXT Context)
{
    return !wcscmp(Section, L"DeviceInfsToInstall");
}
BOOL WINAPI SetupFindNextLine(PINFCONTEXT Context, PINFCONTEXT Next) { return FALSE; }
BOOL WINAPI SetupGetStringFieldW(PINFCONTEXT Context, DWORD Index, PWSTR Text, DWORD Length, PDWORD Required)
{
    wcscpy(Text, L"test.inf");
    return TRUE;
}
BOOL WINAPI SetupDiInstallClassW(HWND Parent, PCWSTR File, DWORD Flags, HSPFILEQ Queue) { return TRUE; }
BOOL WINAPI SetupInstallFromInfSectionW(HWND Owner, HINF Inf, PCWSTR Section, UINT Flags, HKEY Key, PCWSTR Source,
                                        UINT CopyFlags, PSP_FILE_CALLBACK_W Callback, PVOID Context,
                                        HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
    return TRUE;
}
VOID WINAPI SetupCloseInfFile(HINF Inf) {}
HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Window, DWORD Flags) { return INVALID_HANDLE_VALUE; }

SC_HANDLE WINAPI OpenSCManagerW(LPCWSTR Machine, LPCWSTR Database, DWORD Access) { return (SC_HANDLE)1; }
SC_HANDLE WINAPI OpenServiceW(SC_HANDLE Manager, LPCWSTR Name, DWORD Access)
{
    return wcscmp(Name, L"PlugPlay") ? NULL : (SC_HANDLE)2;
}
BOOL WINAPI CloseServiceHandle(SC_HANDLE Handle) { return TRUE; }
BOOL WINAPI ControlService(SC_HANDLE Service, DWORD Control, LPSERVICE_STATUS Status) { return TRUE; }
BOOL WINAPI ChangeServiceConfigW(SC_HANDLE Service, DWORD Type, DWORD Start, DWORD Error, LPCWSTR Path, LPCWSTR Group,
                                 LPDWORD Tag, LPCWSTR Dependencies, LPCWSTR Account, LPCWSTR Password, LPCWSTR Name)
{
    return TRUE;
}
BOOL WINAPI StartServiceW(SC_HANDLE Service, DWORD Count, LPCWSTR *Arguments) { return TRUE; }
DWORD WINAPI NotifyServiceStatusChangeW(SC_HANDLE Service, DWORD Mask, PSERVICE_NOTIFYW Notify) { return ERROR_SUCCESS; }
BOOL WINAPI QueryServiceStatusEx(SC_HANDLE Service, SC_STATUS_TYPE Level, LPBYTE Buffer, DWORD Size, LPDWORD Needed)
{
    ((LPSERVICE_STATUS_PROCESS)Buffer)->dwCurrentState = SERVICE_RUNNING;
    return TRUE;
}
BOOL WINAPI EnumServicesStatusExW(SC_HANDLE Manager, SC_ENUM_TYPE Level, DWORD Type, DWORD State, LPBYTE Services,
                                  DWORD Size, LPDWORD Needed, LPDWORD Returned, LPDWORD Resume, LPCWSTR Group)
{
    return FALSE;
}
DWORD WINAPI CMP_WaitNoPendingInstallEvents(DWORD Timeout) { return WAIT_OBJECT_0; }

VOID InstallLiveCDPrivileges(VOID) {}
VOID EnableVisualTheme(HWND Window, PCWSTR File) {}
BOOL InstallNetworkComponent(PWSTR pszComponentId, BOOL bOffline) { return TRUE; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { return FALSE; }
BOOL WINAPI CreateProcessW(LPCWSTR Application, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessAttributes,
                           LPSECURITY_ATTRIBUTES ThreadAttributes, BOOL Inherit, DWORD Flags, LPVOID Environment,
                           LPCWSTR Directory, LPSTARTUPINFOW StartupInfo, LPPROCESS_INFORMATION Information)
{
    if (!ShellStarts)
        return FALSE;
    ShellsStarted++;
    Information->hProcess = (HANDLE)2;
    Information->hThread = (HANDLE)3;
    return TRUE;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
int WINAPI MessageBoxW(HWND Window, LPCWSTR Text, LPCWSTR Caption, UINT Type) { return IDOK; }
BOOL WINAPI pSetupEnablePrivilege(LPCWSTR Privilege, BOOL Enable) { return TRUE; }
BOOL WINAPI ExitWindowsEx(UINT Flags, DWORD Reason) { Reboots++; return TRUE; }

static DWORD Run(BOOL Install, BOOL Shell)
{
    InfOpens = Install;
    ShellStarts = Shell;
    ShellsStarted = Reboots = 0;
    return InstallLiveCD();
}

int main(void)
{
    HOST_CHECK_MSG(Run(TRUE, TRUE) == ERROR_SUCCESS, "the live setup failed although it started the shell");
    HOST_CHECK_MSG(ShellsStarted == 1, "the live setup did not start the shell");
    HOST_CHECK_MSG(Reboots == 0, "the live setup restarted after starting the shell");
    HOST_CHECK_MSG(Run(FALSE, TRUE) != ERROR_SUCCESS, "the live setup succeeded although its installation failed");
    HOST_CHECK_MSG(ShellsStarted == 0, "the live setup started the shell after its installation failed");
    HOST_CHECK_MSG(Reboots == 1, "the live setup did not restart after its installation failed");
    HOST_CHECK_MSG(Run(TRUE, FALSE) != ERROR_SUCCESS, "the live setup succeeded although the shell did not start");
    HOST_CHECK_MSG(Reboots == 1, "the live setup did not restart when the shell did not start");
    return HOST_CHECK_DONE();
}
