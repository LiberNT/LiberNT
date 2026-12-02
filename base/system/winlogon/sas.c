/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Winlogon
 * FILE:            base/system/winlogon/sas.c
 * PURPOSE:         Secure Attention Sequence
 * PROGRAMMERS:     Thomas Weidenmueller (w3seek@users.sourceforge.net)
 *                  Hervé Poussineau (hpoussin@reactos.org)
 *                  Arnav Bhatt (arnavbhatt288@gmail.com)
 * UPDATE HISTORY:
 *                  Created 28/03/2004
 */

/* INCLUDES *****************************************************************/

#include "winlogon.h"

#define WIN32_LEAN_AND_MEAN
#include <aclapi.h>
#include <mmsystem.h>
#include <math.h>
#include <userenv.h>
#include <ndk/setypes.h>
#include <ndk/sefuncs.h>
#include <libernt/desktopready.h>

/* GLOBALS ******************************************************************/

#define WINLOGON_SAS_CLASS L"SAS Window class"
#define WINLOGON_SAS_TITLE L"SAS window"

#define IDHK_CTRL_ALT_DEL   0
#define IDHK_CTRL_SHIFT_ESC 1
#define IDHK_WIN_L          2

// #define EWX_FLAGS_MASK  0x00000014
// #define EWX_ACTION_MASK ~EWX_FLAGS_MASK

// FIXME: At the moment we use this value (select the lowbyte flags and some highbytes ones).
// It should be set such that it makes winlogon accepting only valid flags.
#define EWX_ACTION_MASK 0x5C0F

typedef struct tagLOGOFF_SHUTDOWN_DATA
{
    UINT Flags;
    PWLSESSION Session;
} LOGOFF_SHUTDOWN_DATA, *PLOGOFF_SHUTDOWN_DATA;

static BOOL ExitReactOSInProgress = FALSE;
static UINT ExitWindowsFlags = 0;

LUID LuidNone = {0, 0};

typedef struct tagLOGON_SOUND_DATA
{
    HANDLE UserToken;
    BOOL IsStartup;
} LOGON_SOUND_DATA, *PLOGON_SOUND_DATA;

/* FUNCTIONS ****************************************************************/

static BOOL
StartTaskManager(
    IN OUT PWLSESSION Session)
{
    LPVOID lpEnvironment;
    BOOL ret;

    if (!Session->Gina.Functions.WlxStartApplication)
        return FALSE;

    if (!CreateEnvironmentBlock(
        &lpEnvironment,
        Session->UserToken,
        TRUE))
    {
        return FALSE;
    }

    ret = Session->Gina.Functions.WlxStartApplication(
        Session->Gina.Context,
        L"Default",
        lpEnvironment,
        L"taskmgr.exe");

    DestroyEnvironmentBlock(lpEnvironment);
    return ret;
}

static BOOL
StartSecureAccessibilityHelper(
    IN UINT SpiAction)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 32], Directory[MAX_PATH];
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    HANDLE hToken, hRestricted;
    UINT Length;
    BOOL ret;

    /* Full system path only: this runs on the Winlogon desktop */
    Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    if (Length == 0 || Length >= ARRAYSIZE(Directory) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\sethc.exe", Directory)) ||
        FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" secure %u", Path, SpiAction)))
    {
        return FALSE;
    }

    /* FIXME: SYSTEM without privileges; the identity Windows 11 gives sethc.exe here is unverified */
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &hToken))
        return FALSE;
    ret = CreateRestrictedToken(hToken, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &hRestricted);
    CloseHandle(hToken);
    if (!ret)
    {
        ERR("WL: CreateRestrictedToken() failed with error %lu\n", GetLastError());
        return FALSE;
    }

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpDesktop = L"WinSta0\\Winlogon";
    ret = CreateProcessAsUserW(hRestricted, Path, CommandLine, NULL, NULL, FALSE, 0, NULL, Directory, &StartupInfo,
                               &ProcessInformation);
    CloseHandle(hRestricted);
    if (!ret)
    {
        ERR("WL: Could not start %s on the Winlogon desktop (error %lu)\n", debugstr_w(Path), GetLastError());
        return FALSE;
    }
    CloseHandle(ProcessInformation.hThread);
    CloseHandle(ProcessInformation.hProcess);
    return TRUE;
}

static BOOL
StartAccessibilityHelper(
    IN OUT PWLSESSION Session,
    IN LPARAM lParam)
{
    UINT SpiAction = LOWORD(lParam);
    UINT Request = HIWORD(lParam);
    WCHAR CommandLine[64];
    LPVOID lpEnvironment;
    BOOL ret;

    /* Anyone can post to the SAS window: accept only what win32k sends */
    if ((SpiAction != SPI_SETSTICKYKEYS && SpiAction != SPI_SETMOUSEKEYS &&
         SpiAction != SPI_SETFILTERKEYS && SpiAction != SPI_SETTOGGLEKEYS) ||
        (Request != LN_ACCESS_CONFIRM && Request != LN_ACCESS_SAVE))
    {
        WARN("WL: Ignoring LN_ACCESSIBILITY(0x%lx)\n", (ULONG)lParam);
        return FALSE;
    }
    switch (Session->LogonState)
    {
        case STATE_LOGGED_ON:
            if (Session->UserToken)
                break;
            return FALSE;

        case STATE_LOGGED_OFF:
        case STATE_LOGGED_OFF_SAS:
        case STATE_LOGGED_ON_SAS:
        case STATE_LOCKED:
        case STATE_LOCKED_SAS:
            if (Request == LN_ACCESS_CONFIRM)
                return StartSecureAccessibilityHelper(SpiAction);
            TRACE("WL: LN_ACCESSIBILITY(0x%lx) save dropped on the Winlogon desktop\n", (ULONG)lParam);
            return FALSE;

        default:
            TRACE("WL: LN_ACCESSIBILITY(0x%lx) dropped in state %d\n", (ULONG)lParam, Session->LogonState);
            return FALSE;
    }
    if (!Session->Gina.Functions.WlxStartApplication)
        return FALSE;

    if (FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"sethc.exe %s %u",
                                Request == LN_ACCESS_CONFIRM ? L"confirm" : L"save", SpiAction)))
    {
        return FALSE;
    }
    if (!CreateEnvironmentBlock(&lpEnvironment, Session->UserToken, TRUE))
        return FALSE;

    ret = Session->Gina.Functions.WlxStartApplication(Session->Gina.Context, L"Default", lpEnvironment, CommandLine);
    if (!ret)
        ERR("WL: Could not start %s\n", debugstr_w(CommandLine));

    DestroyEnvironmentBlock(lpEnvironment);
    return ret;
}

static BOOL
StartSystemShell(VOID)
{
    WCHAR Shell[MAX_PATH] = L"explorer.exe";
    WCHAR CommandLine[MAX_PATH];
    DWORD Size = sizeof(Shell) - sizeof(UNICODE_NULL);
    DWORD Type;
    HKEY hKey;
    LPVOID lpEnvironment = NULL;
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    BOOL ret;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0,
                      KEY_QUERY_VALUE,
                      &hKey) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(hKey, L"Shell", NULL, &Type, (LPBYTE)Shell, &Size) != ERROR_SUCCESS ||
            (Type != REG_SZ && Type != REG_EXPAND_SZ) || Size < sizeof(WCHAR))
        {
            StringCchCopyW(Shell, ARRAYSIZE(Shell), L"explorer.exe");
        }
        else
        {
            Shell[Size / sizeof(WCHAR)] = UNICODE_NULL;
        }
        RegCloseKey(hKey);
    }

    Size = ExpandEnvironmentStringsW(Shell, CommandLine, ARRAYSIZE(CommandLine));
    if (!Size || Size > ARRAYSIZE(CommandLine))
        return FALSE;

    if (!CreateEnvironmentBlock(&lpEnvironment, NULL, TRUE))
        lpEnvironment = NULL;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpDesktop = L"WinSta0\\Default";

    ret = CreateProcessW(NULL,
                         CommandLine,
                         NULL,
                         NULL,
                         FALSE,
                         CREATE_UNICODE_ENVIRONMENT,
                         lpEnvironment,
                         NULL,
                         &StartupInfo,
                         &ProcessInformation);
    if (ret)
    {
        CloseHandle(ProcessInformation.hThread);
        CloseHandle(ProcessInformation.hProcess);
    }
    else
    {
        ERR("WL: Failed to restart the shell %s (error %lu)\n", debugstr_w(CommandLine), GetLastError());
    }

    if (lpEnvironment)
        DestroyEnvironmentBlock(lpEnvironment);
    return ret;
}

static HANDLE
CreateUserDesktopReadyEvent(
    _In_ PWLSESSION Session)
{
    HANDLE ReadyEvent;
    BOOL Impersonated = FALSE;

    if (Session->UserToken)
    {
        Impersonated = ImpersonateLoggedOnUser(Session->UserToken);
        if (!Impersonated)
            ERR("WL: Could not impersonate the user for the desktop ready event (error %lu)\n", GetLastError());
    }

    ReadyEvent = CreateEventW(NULL, TRUE, FALSE, REACTOS_USER_DESKTOP_READY_EVENT);
    if (Impersonated && !RevertToSelf())
        ERR("WL: RevertToSelf failed (error %lu)\n", GetLastError());
    if (!ReadyEvent)
    {
        ERR("WL: Could not create the desktop ready event (error %lu)\n", GetLastError());
        return NULL;
    }

    ResetEvent(ReadyEvent);
    return ReadyEvent;
}

static VOID
WaitForUserDesktopReady(
    _In_ HANDLE ReadyEvent)
{
    DWORD Start = GetTickCount();
    DWORD Elapsed;
    DWORD Result;
    MSG Msg;

    for (;;)
    {
        PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        Elapsed = GetTickCount() - Start;
        Result = MsgWaitForMultipleObjects(1,
                                           &ReadyEvent,
                                           FALSE,
                                           Elapsed < REACTOS_USER_DESKTOP_READY_TIMEOUT_MS ?
                                               REACTOS_USER_DESKTOP_READY_TIMEOUT_MS - Elapsed : 0,
                                           QS_SENDMESSAGE);
        if (Result != WAIT_OBJECT_0 + 1)
            break;
    }

    if (Result == WAIT_TIMEOUT)
        WARN("WL: The user desktop was not ready after %lu ms\n", (DWORD)REACTOS_USER_DESKTOP_READY_TIMEOUT_MS);
    else if (Result != WAIT_OBJECT_0)
        ERR("WL: Waiting for the user desktop failed (result %lu, error %lu)\n", Result, GetLastError());
}

static BOOL
IsConsoleBoot(VOID)
{
    PWSTR Options = NULL;
    PWSTR Option;
    PWSTR Next;
    DWORD Size = 0;
    DWORD Type;
    HKEY hKey;
    BOOL Console = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, NULL, &Size) == ERROR_SUCCESS && Type == REG_SZ)
        Options = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + sizeof(WCHAR));
    if (Options != NULL && RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, (LPBYTE)Options, &Size) != ERROR_SUCCESS)
        Options[0] = UNICODE_NULL;
    RegCloseKey(hKey);
    for (Option = Options; Option != NULL && !Console; Option = Next)
    {
        Next = wcschr(Option, L' ');
        if (Next != NULL)
            *Next++ = UNICODE_NULL;
        Console = _wcsicmp(Option, L"CONSOLE") == 0;
    }
    HeapFree(GetProcessHeap(), 0, Options);
    return Console;
}

static VOID CALLBACK
DesktopCompositorExited(
    _In_ PVOID Context,
    _In_ BOOLEAN TimedOut)
{
    UNREFERENCED_PARAMETER(TimedOut);
    ASSERT(WLSession != NULL);
    PostMessageW(WLSession->SASWindow, WL_WM_DWM_EXITED, (WPARAM)Context, 0);
}

static VOID
StopDesktopCompositorWatch(
    _Inout_ PWLSESSION Session)
{
    if (Session->DwmWait != NULL)
    {
        UnregisterWaitEx(Session->DwmWait, INVALID_HANDLE_VALUE);
        Session->DwmWait = NULL;
    }
    if (Session->DwmProcess != NULL)
    {
        CloseHandle(Session->DwmProcess);
        Session->DwmProcess = NULL;
    }
    Session->DwmGeneration++;
}

static BOOL
StartDesktopCompositor(
    _Inout_ PWLSESSION Session,
    _In_opt_ PVOID Environment)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    HANDLE hToken;
    UINT Length;
    BOOL ret;

    ASSERT(Session->UserToken != NULL);
    ASSERT(Session->DwmProcess == NULL);
    ASSERT(Session->DwmWait == NULL);
    if (IsConsoleBoot())
        return FALSE;
    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    if (Length == 0 || Length >= ARRAYSIZE(Path) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\dwm.exe")))
    {
        ERR("WL: Failed to build the desktop compositor path\n");
        return FALSE;
    }
    /* TODO: run the compositor under its own Window Manager account instead of the user's token */
    if (!DuplicateTokenEx(Session->UserToken, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &hToken))
    {
        ERR("WL: DuplicateTokenEx() failed with error %lu\n", GetLastError());
        return FALSE;
    }
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpDesktop = L"WinSta0\\Default";
    ret = CreateProcessAsUserW(hToken,
                               Path,
                               NULL,
                               NULL,
                               NULL,
                               FALSE,
                               CREATE_UNICODE_ENVIRONMENT,
                               Environment,
                               NULL,
                               &StartupInfo,
                               &ProcessInformation);
    CloseHandle(hToken);
    if (!ret)
    {
        ERR("WL: Failed to start the desktop compositor %s (error %lu)\n", debugstr_w(Path), GetLastError());
        return FALSE;
    }
    CloseHandle(ProcessInformation.hThread);
    Session->DwmProcess = ProcessInformation.hProcess;
    Session->DwmGeneration++;
    if (!RegisterWaitForSingleObject(&Session->DwmWait,
                                     Session->DwmProcess,
                                     DesktopCompositorExited,
                                     (PVOID)(ULONG_PTR)Session->DwmGeneration,
                                     INFINITE,
                                     WT_EXECUTEONLYONCE))
    {
        ERR("WL: Failed to watch the desktop compositor (error %lu)\n", GetLastError());
        Session->DwmWait = NULL;
    }
    return TRUE;
}

static VOID
RestartDesktopCompositor(
    _Inout_ PWLSESSION Session)
{
    LPVOID lpEnvironment = NULL;
    BOOLEAN Old;

    if (Session->UserToken == NULL || Session->DwmProcess != NULL)
        return;
    if (!CreateEnvironmentBlock(&lpEnvironment, Session->UserToken, TRUE))
    {
        ERR("WL: CreateEnvironmentBlock() failed with error %lu\n", GetLastError());
        return;
    }
    RtlAdjustPrivilege(SE_ASSIGNPRIMARYTOKEN_PRIVILEGE, TRUE, FALSE, &Old);
    StartDesktopCompositor(Session, lpEnvironment);
    DestroyEnvironmentBlock(lpEnvironment);
}

static BOOL
StartUserShell(
    IN OUT PWLSESSION Session)
{
    LPVOID lpEnvironment = NULL;
    HANDLE ReadyEvent;
    BOOLEAN Old;
    BOOL ret;

    if (!Session->UserToken)
        return StartSystemShell();

    /* Create environment block for the user */
    if (!CreateEnvironmentBlock(&lpEnvironment, Session->UserToken, TRUE))
    {
        WARN("WL: CreateEnvironmentBlock() failed\n");
        return FALSE;
    }

    /* Get privilege */
    /* FIXME: who should do it? winlogon or gina? */
    /* FIXME: reverting to lower privileges after creating user shell? */
    RtlAdjustPrivilege(SE_ASSIGNPRIMARYTOKEN_PRIVILEGE, TRUE, FALSE, &Old);

    if (Session->DwmProcess == NULL)
        StartDesktopCompositor(Session, lpEnvironment);
    ReadyEvent = CreateUserDesktopReadyEvent(Session);
    ret = Session->Gina.Functions.WlxActivateUserShell(
                Session->Gina.Context,
                L"Default",
                NULL, /* FIXME */
                lpEnvironment);
    if (ret && ReadyEvent)
        WaitForUserDesktopReady(ReadyEvent);
    if (ReadyEvent)
        CloseHandle(ReadyEvent);

    DestroyEnvironmentBlock(lpEnvironment);
    return ret;
}

static BOOL
GetWinlogonShell(
    IN HKEY hRootKey,
    OUT PWSTR Shell,
    IN DWORD cchShell)
{
    DWORD Size = (cchShell - 1) * sizeof(WCHAR);
    DWORD Type;
    HKEY hKey;
    LONG rc;

    if (RegOpenKeyExW(hRootKey,
                      L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0,
                      KEY_QUERY_VALUE,
                      &hKey) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    rc = RegQueryValueExW(hKey, L"Shell", NULL, &Type, (LPBYTE)Shell, &Size);
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS || (Type != REG_SZ && Type != REG_EXPAND_SZ) || Size < sizeof(WCHAR))
        return FALSE;

    Shell[Size / sizeof(WCHAR)] = UNICODE_NULL;
    return Shell[0] != UNICODE_NULL;
}

static BOOL
IsAutoRestartShellEnabled(VOID)
{
    DWORD Value = 1;
    DWORD Size = sizeof(Value);
    DWORD Type;
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0,
                      KEY_QUERY_VALUE,
                      &hKey) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(hKey, L"AutoRestartShell", NULL, &Type, (LPBYTE)&Value, &Size) != ERROR_SUCCESS ||
            Type != REG_DWORD)
        {
            Value = 1;
        }
        RegCloseKey(hKey);
    }

    return Value != 0;
}

static BOOL
RestartUserShell(
    IN OUT PWLSESSION Session)
{
    WCHAR Shell[MAX_PATH];
    WCHAR CommandLine[MAX_PATH];
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    LPVOID lpEnvironment = NULL;
    HANDLE hToken = NULL;
    HKEY hKeyUser;
    BOOLEAN Old;
    BOOL Found = FALSE;
    BOOL ret;

    if (!IsAutoRestartShellEnabled())
        return FALSE;

    if (!Session->UserToken)
        return StartSystemShell();

    if (ImpersonateLoggedOnUser(Session->UserToken))
    {
        if (RegOpenCurrentUser(KEY_QUERY_VALUE, &hKeyUser) == ERROR_SUCCESS)
        {
            Found = GetWinlogonShell(hKeyUser, Shell, ARRAYSIZE(Shell));
            RegCloseKey(hKeyUser);
        }
        RevertToSelf();
    }
    if (!Found && !GetWinlogonShell(HKEY_LOCAL_MACHINE, Shell, ARRAYSIZE(Shell)))
        StringCchCopyW(Shell, ARRAYSIZE(Shell), L"explorer.exe");

    if (!ExpandEnvironmentStringsForUserW(Session->UserToken, Shell, CommandLine, ARRAYSIZE(CommandLine)))
    {
        ERR("WL: Failed to expand the shell command line %s (error %lu)\n", debugstr_w(Shell), GetLastError());
        return FALSE;
    }

    if (!DuplicateTokenEx(Session->UserToken, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &hToken))
    {
        ERR("WL: DuplicateTokenEx() failed with error %lu\n", GetLastError());
        return FALSE;
    }

    if (!CreateEnvironmentBlock(&lpEnvironment, Session->UserToken, TRUE))
    {
        ERR("WL: CreateEnvironmentBlock() failed with error %lu\n", GetLastError());
        CloseHandle(hToken);
        return FALSE;
    }

    RtlAdjustPrivilege(SE_ASSIGNPRIMARYTOKEN_PRIVILEGE, TRUE, FALSE, &Old);

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpDesktop = L"WinSta0\\Default";

    ret = CreateProcessAsUserW(hToken,
                               NULL,
                               CommandLine,
                               NULL,
                               NULL,
                               FALSE,
                               CREATE_UNICODE_ENVIRONMENT,
                               lpEnvironment,
                               NULL,
                               &StartupInfo,
                               &ProcessInformation);
    if (ret)
    {
        CloseHandle(ProcessInformation.hThread);
        CloseHandle(ProcessInformation.hProcess);
    }
    else
    {
        ERR("WL: Failed to restart the shell %s (error %lu)\n", debugstr_w(CommandLine), GetLastError());
    }

    DestroyEnvironmentBlock(lpEnvironment);
    CloseHandle(hToken);
    return ret;
}


BOOL
SetDefaultLanguage(
    IN PWLSESSION Session)
{
    BOOL ret = FALSE;
    BOOL UserProfile;
    LONG rc;
    HKEY UserKey, hKey = NULL;
    LPCWSTR SubKey, ValueName;
    DWORD dwType, dwSize;
    LPWSTR Value = NULL;
    UNICODE_STRING ValueString;
    NTSTATUS Status;
    LCID Lcid;

    UserProfile = (Session && Session->UserToken);

    if (UserProfile && !ImpersonateLoggedOnUser(Session->UserToken))
    {
        ERR("WL: ImpersonateLoggedOnUser() failed with error %lu\n", GetLastError());
        return FALSE;
        // FIXME: ... or use the default language of the system??
        // UserProfile = FALSE;
    }

    if (UserProfile)
    {
        rc = RegOpenCurrentUser(MAXIMUM_ALLOWED, &UserKey);
        if (rc != ERROR_SUCCESS)
        {
            TRACE("RegOpenCurrentUser() failed with error %lu\n", rc);
            goto cleanup;
        }

        SubKey = L"Control Panel\\International";
        ValueName = L"Locale";
    }
    else
    {
        UserKey = NULL;
        SubKey = L"System\\CurrentControlSet\\Control\\Nls\\Language";
        ValueName = L"Default";
    }

    rc = RegOpenKeyExW(UserKey ? UserKey : HKEY_LOCAL_MACHINE,
                       SubKey,
                       0,
                       KEY_READ,
                       &hKey);

    if (UserKey)
        RegCloseKey(UserKey);

    if (rc != ERROR_SUCCESS)
    {
        TRACE("RegOpenKeyEx() failed with error %lu\n", rc);
        goto cleanup;
    }

    rc = RegQueryValueExW(hKey,
                          ValueName,
                          NULL,
                          &dwType,
                          NULL,
                          &dwSize);
    if (rc != ERROR_SUCCESS)
    {
        TRACE("RegQueryValueEx() failed with error %lu\n", rc);
        goto cleanup;
    }
    else if (dwType != REG_SZ)
    {
        TRACE("Wrong type for %S\\%S registry entry (got 0x%lx, expected 0x%x)\n",
            SubKey, ValueName, dwType, REG_SZ);
        goto cleanup;
    }

    Value = HeapAlloc(GetProcessHeap(), 0, dwSize);
    if (!Value)
    {
        TRACE("HeapAlloc() failed\n");
        goto cleanup;
    }
    rc = RegQueryValueExW(hKey,
                          ValueName,
                          NULL,
                          NULL,
                          (LPBYTE)Value,
                          &dwSize);
    if (rc != ERROR_SUCCESS)
    {
        TRACE("RegQueryValueEx() failed with error %lu\n", rc);
        goto cleanup;
    }

    /* Convert Value to a Lcid */
    ValueString.Length = ValueString.MaximumLength = (USHORT)dwSize;
    ValueString.Buffer = Value;
    Status = RtlUnicodeStringToInteger(&ValueString, 16, (PULONG)&Lcid);
    if (!NT_SUCCESS(Status))
    {
        TRACE("RtlUnicodeStringToInteger() failed with status 0x%08lx\n", Status);
        goto cleanup;
    }

    TRACE("%s language is 0x%08lx\n",
        UserProfile ? "User" : "System", Lcid);
    Status = NtSetDefaultLocale(UserProfile, Lcid);
    if (!NT_SUCCESS(Status))
    {
        TRACE("NtSetDefaultLocale() failed with status 0x%08lx\n", Status);
        goto cleanup;
    }

    ret = TRUE;

cleanup:
    if (Value)
        HeapFree(GetProcessHeap(), 0, Value);

    if (hKey)
        RegCloseKey(hKey);

    if (UserProfile)
        RevertToSelf();

    return ret;
}

BOOL
PlaySoundRoutine(
    IN LPCWSTR FileName,
    IN UINT bLogon,
    IN UINT Flags)
{
    typedef BOOL (WINAPI *PLAYSOUNDW)(LPCWSTR,HMODULE,DWORD);
    typedef UINT (WINAPI *WAVEOUTGETNUMDEVS)(VOID);
    static HMODULE hWinmm;
    PLAYSOUNDW Play;
    WAVEOUTGETNUMDEVS waveOutGetNumDevs;
    UINT NumDevs;
    HMODULE hLibrary;
    BOOL Ret = FALSE;

    hLibrary = hWinmm;
    if (!hLibrary)
    {
        hLibrary = LoadLibraryW(L"winmm.dll");
        if (!hLibrary)
            return FALSE;
        if (InterlockedCompareExchangePointer((PVOID *)&hWinmm, hLibrary, NULL) != NULL)
        {
            FreeLibrary(hLibrary);
            hLibrary = hWinmm;
        }
    }

    waveOutGetNumDevs = (WAVEOUTGETNUMDEVS)GetProcAddress(hLibrary, "waveOutGetNumDevs");
    Play = (PLAYSOUNDW)GetProcAddress(hLibrary, "PlaySoundW");

    _SEH2_TRY
    {
        if (waveOutGetNumDevs)
        {
            NumDevs = waveOutGetNumDevs();
            if (!NumDevs)
            {
                if (!bLogon)
                    Beep(440, 125);
                _SEH2_LEAVE;
            }
        }

        if (Play)
            Ret = Play(FileName, NULL, Flags);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ERR("WL: Exception while playing sound '%S', Status 0x%08lx\n",
            FileName ? FileName : L"(n/a)", _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return Ret;
}

static
DWORD
WINAPI
PlayLogonSoundThread(
    _In_ LPVOID lpParameter)
{
    PLOGON_SOUND_DATA SoundData = (PLOGON_SOUND_DATA)lpParameter;
    SERVICE_STATUS_PROCESS Info;
    DWORD dwSize;
    ULONG Index = 0;
    SC_HANDLE hSCManager, hService;

    /* Open the service manager */
    hSCManager = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCManager)
    {
        ERR("OpenSCManager failed (%x)\n", GetLastError());
        goto Cleanup;
    }

    /* Open the wdmaud service */
    hService = OpenServiceW(hSCManager, L"wdmaud", GENERIC_READ);
    if (!hService)
    {
        /* The service is not installed */
        TRACE("Failed to open wdmaud service (%x)\n", GetLastError());
        CloseServiceHandle(hSCManager);
        goto Cleanup;
    }

    /* Wait for wdmaud to start */
    do
    {
        if (!QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (LPBYTE)&Info, sizeof(SERVICE_STATUS_PROCESS), &dwSize))
        {
            TRACE("QueryServiceStatusEx failed (%x)\n", GetLastError());
            break;
        }

        if (Info.dwCurrentState == SERVICE_RUNNING)
            break;

        Sleep(1000);

    } while (Index++ < 20);

    CloseServiceHandle(hService);
    CloseServiceHandle(hSCManager);

    /* If wdmaud is not running exit */
    if (Info.dwCurrentState != SERVICE_RUNNING)
    {
        WARN("wdmaud has not started!\n");
        goto Cleanup;
    }

    /* Sound subsystem is running. Play logon sound. */
    TRACE("Playing %s sound\n", SoundData->IsStartup ? "startup" : "logon");
    if (SoundData->UserToken && !ImpersonateLoggedOnUser(SoundData->UserToken))
    {
        ERR("ImpersonateLoggedOnUser failed (%x)\n", GetLastError());
    }
    else
    {
        PlaySoundRoutine(SoundData->IsStartup ? L"SystemStart" : L"WindowsLogon",
                         TRUE,
                         SND_ALIAS | SND_NODEFAULT);
        if (SoundData->UserToken)
            RevertToSelf();
    }

Cleanup:
    HeapFree(GetProcessHeap(), 0, SoundData);
    return 0;
}

static
VOID
PlayLogonSound(
    _In_ PWLSESSION Session)
{
    PLOGON_SOUND_DATA SoundData;
    HANDLE hThread;

    SoundData = HeapAlloc(GetProcessHeap(), 0, sizeof(LOGON_SOUND_DATA));
    if (!SoundData)
        return;

    SoundData->UserToken = Session->UserToken;
    SoundData->IsStartup = IsFirstLogon(Session);

    hThread = CreateThread(NULL, 0, PlayLogonSoundThread, SoundData, 0, NULL);
    if (!hThread)
    {
        HeapFree(GetProcessHeap(), 0, SoundData);
        return;
    }
    CloseHandle(hThread);
}

/* A logon accepts the boot unless Winlogon\ReportBootOk is "0" (a boot verification program reports it instead). */
static
VOID
ReportBootOk(VOID)
{
    WCHAR Value[8];
    DWORD Size = sizeof(Value) - sizeof(WCHAR);
    DWORD Type;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        ZeroMemory(Value, sizeof(Value));
        if (RegQueryValueExW(Key, L"ReportBootOk", NULL, &Type, (LPBYTE)Value, &Size) == ERROR_SUCCESS &&
            Type == REG_SZ && Value[0] == L'0')
        {
            RegCloseKey(Key);
            return;
        }
        RegCloseKey(Key);
    }

    if (!NotifyBootConfigStatus(TRUE) && GetLastError() != ERROR_BOOT_ALREADY_ACCEPTED)
        WARN("WL: NotifyBootConfigStatus() failed with error %lu\n", GetLastError());
}

static
VOID
PlayLogoffShutdownSound(
    _In_ PWLSESSION Session,
    _In_ BOOL bShutdown)
{
    if (Session->UserToken && !ImpersonateLoggedOnUser(Session->UserToken))
        return;

    /* NOTE: Logoff and shutdown sounds play synchronously */
    PlaySoundRoutine(bShutdown ? L"SystemExit" : L"WindowsLogoff",
                     FALSE,
                     SND_ALIAS | SND_NODEFAULT);

    if (Session->UserToken)
        RevertToSelf();
}

static
BOOL
PlayEventSound(
    _In_ PWLSESSION Session,
    _In_ LPCWSTR EventName)
{
    BOOL bRet;

    if (Session->UserToken && !ImpersonateLoggedOnUser(Session->UserToken))
        return FALSE;

    bRet = PlaySoundRoutine(EventName, FALSE, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);

    if (Session->UserToken)
        RevertToSelf();

    return bRet;
}

static
VOID
RestoreAllConnections(
    _In_ PWLSESSION Session)
{
    DWORD dRet;
    HANDLE hEnum;
    LPNETRESOURCE lpRes;
    DWORD dSize = 0x1000;
    DWORD dCount = -1;
    LPNETRESOURCE lpCur;
    BOOL UserProfile;

    UserProfile = (Session && Session->UserToken);
    if (!UserProfile)
        return;

    if (!ImpersonateLoggedOnUser(Session->UserToken))
    {
        ERR("WL: ImpersonateLoggedOnUser() failed with error %lu\n", GetLastError());
        return;
    }

    dRet = WNetOpenEnum(RESOURCE_REMEMBERED, RESOURCETYPE_DISK, 0, NULL, &hEnum);
    if (dRet != WN_SUCCESS)
    {
        ERR("Failed to open enumeration: %lu\n", dRet);
        goto quit;
    }

    lpRes = HeapAlloc(GetProcessHeap(), 0, dSize);
    if (!lpRes)
    {
        ERR("Failed to allocate memory\n");
        WNetCloseEnum(hEnum);
        goto quit;
    }

    do
    {
        dSize = 0x1000;
        dCount = -1;

        ZeroMemory(lpRes, dSize);
        dRet = WNetEnumResource(hEnum, &dCount, lpRes, &dSize);
        if (dRet == WN_SUCCESS || dRet == WN_MORE_DATA)
        {
            lpCur = lpRes;
            for (; dCount; dCount--)
            {
                WNetAddConnection(lpCur->lpRemoteName, NULL, lpCur->lpLocalName);
                lpCur++;
            }
        }
    } while (dRet != WN_NO_MORE_ENTRIES);

    HeapFree(GetProcessHeap(), 0, lpRes);
    WNetCloseEnum(hEnum);

quit:
    RevertToSelf();
}

static
VOID
CloseAllConnections(
    _In_ PWLSESSION Session)
{
    if (!Session->UserToken || !ImpersonateLoggedOnUser(Session->UserToken))
        return;
    WNetClearConnections(NULL);
    RevertToSelf();
}

/**
 * @brief
 * Frees the Profile information structure (WLX_PROFILE_V1_0
 * or WLX_PROFILE_V2_0) allocated by the GINA.
 **/
static VOID
FreeWlxProfileInfo(
    _Inout_ PVOID Profile)
{
    PWLX_PROFILE_V2_0 pProfile = (PWLX_PROFILE_V2_0)Profile;

    if (pProfile->dwType != WLX_PROFILE_TYPE_V1_0
     && pProfile->dwType != WLX_PROFILE_TYPE_V2_0)
    {
        ERR("WL: Wrong profile info\n");
        return;
    }

    if (pProfile->pszProfile)
        LocalFree(pProfile->pszProfile);
    if (pProfile->dwType >= WLX_PROFILE_TYPE_V2_0)
    {
        if (pProfile->pszPolicy)
            LocalFree(pProfile->pszPolicy);
        if (pProfile->pszNetworkDefaultUserProfile)
            LocalFree(pProfile->pszNetworkDefaultUserProfile);
        if (pProfile->pszServerName)
            LocalFree(pProfile->pszServerName);
        if (pProfile->pszEnvironment)
            LocalFree(pProfile->pszEnvironment);
    }
}

/**
 * @brief
 * Frees the MPR information structure allocated by the GINA.
 *
 * @note
 * Currently used only in HandleLogon(), but will also be used
 * by WlxChangePasswordNotify(Ex) once implemented.
 **/
static VOID
FreeWlxMprInfo(
    _Inout_ PWLX_MPR_NOTIFY_INFO MprNotifyInfo)
{
    if (MprNotifyInfo->pszUserName)
        LocalFree(MprNotifyInfo->pszUserName);
    if (MprNotifyInfo->pszDomain)
        LocalFree(MprNotifyInfo->pszDomain);
    if (MprNotifyInfo->pszPassword)
    {
        /* Zero out the password buffer before freeing it */
        SIZE_T pwdLen = (wcslen(MprNotifyInfo->pszPassword) + 1) * sizeof(WCHAR);
        SecureZeroMemory(MprNotifyInfo->pszPassword, pwdLen);
        LocalFree(MprNotifyInfo->pszPassword);
    }
    if (MprNotifyInfo->pszOldPassword)
    {
        /* Zero out the password buffer before freeing it */
        SIZE_T pwdLen = (wcslen(MprNotifyInfo->pszOldPassword) + 1) * sizeof(WCHAR);
        SecureZeroMemory(MprNotifyInfo->pszOldPassword, pwdLen);
        LocalFree(MprNotifyInfo->pszOldPassword);
    }
}

static
BOOL
HandleLogon(
    IN OUT PWLSESSION Session)
{
    BOOL ret = FALSE;
    ULONG SessionId = NtCurrentPeb()->SessionId;

    if (!SetTokenInformation(Session->UserToken, TokenSessionId, &SessionId, sizeof(SessionId)))
        ERR("WL: SetTokenInformation(TokenSessionId) failed (error %lu)\n", GetLastError());

    /* Loading personal settings */
    DisplayStatusMessage(Session, Session->WinlogonDesktop, IDS_LOADINGYOURPERSONALSETTINGS);

    Session->hProfileInfo = NULL;
    if (!(Session->Options & WLX_LOGON_OPT_NO_PROFILE))
    {
        HKEY hKey;
        LONG lError;
        BOOL bNoPopups = FALSE;
        PROFILEINFOW ProfileInfo;

        if (Session->Profile == NULL
         || (Session->Profile->dwType != WLX_PROFILE_TYPE_V1_0
          && Session->Profile->dwType != WLX_PROFILE_TYPE_V2_0))
        {
            ERR("WL: Wrong profile\n");
            goto cleanup;
        }

        /* Check whether error messages may be displayed when loading the user profile */
        lError = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                               L"System\\CurrentControlSet\\Control\\Windows",
                               0,
                               KEY_QUERY_VALUE,
                               &hKey);
        if (lError == ERROR_SUCCESS)
        {
            DWORD dwValue, dwType, cbData = sizeof(dwValue);
            lError = RegQueryValueExW(hKey, L"NoPopupsOnBoot", NULL,
                                      &dwType, (PBYTE)&dwValue, &cbData);
            if ((lError == ERROR_SUCCESS) && (dwType == REG_DWORD) && (cbData == sizeof(dwValue)))
                bNoPopups = !!dwValue;

            RegCloseKey(hKey);
        }

        /* Load the user profile */
        ZeroMemory(&ProfileInfo, sizeof(ProfileInfo));
        ProfileInfo.dwSize = sizeof(ProfileInfo);
        if (bNoPopups)
            ProfileInfo.dwFlags |= PI_NOUI;
        ProfileInfo.lpUserName = Session->MprNotifyInfo.pszUserName;
        ProfileInfo.lpProfilePath = Session->Profile->pszProfile;
        if (Session->Profile->dwType >= WLX_PROFILE_TYPE_V2_0)
        {
            ProfileInfo.lpDefaultPath = Session->Profile->pszNetworkDefaultUserProfile;
            ProfileInfo.lpServerName = Session->Profile->pszServerName;
            ProfileInfo.lpPolicyPath = Session->Profile->pszPolicy;
        }

        if (!LoadUserProfileW(Session->UserToken, &ProfileInfo))
        {
            ERR("WL: LoadUserProfileW() failed\n");
            goto cleanup;
        }
        Session->hProfileInfo = ProfileInfo.hProfile;
    }

    /* Cache the username and domain */
    Session->UserName = WlStrDup(Session->MprNotifyInfo.pszUserName);
    Session->Domain = WlStrDup(Session->MprNotifyInfo.pszDomain);

    /* Create environment block for the user */
    if (!CreateUserEnvironment(Session))
    {
        WARN("WL: CreateUserEnvironment() failed\n");
        goto cleanup;
    }

    /* Enable per-user settings */
    DisplayStatusMessage(Session, Session->WinlogonDesktop, IDS_APPLYINGYOURPERSONALSETTINGS);
    UpdatePerUserSystemParameters(0, TRUE);

    /* Set default user language */
    if (!SetDefaultLanguage(Session))
    {
        WARN("WL: SetDefaultLanguage() failed\n");
        goto cleanup;
    }

    /* Allow winsta and desktop access for this session */
    if (!AllowAccessOnSession(Session))
    {
        WARN("WL: AllowAccessOnSession() failed to give winsta & desktop access for this session\n");
        goto cleanup;
    }

    CallNotificationDlls(Session, LogonHandler);

    /* Connect remote resources */
    RestoreAllConnections(Session);

    /* Start the user shell */
    CallNotificationDlls(Session, StartShellHandler);
    if (!StartUserShell(Session))
    {
        //WCHAR StatusMsg[256];
        WARN("WL: WlxActivateUserShell() failed\n");
        //LoadStringW(hAppInstance, IDS_FAILEDACTIVATEUSERSHELL, StatusMsg, ARRAYSIZE(StatusMsg));
        //MessageBoxW(0, StatusMsg, NULL, MB_ICONERROR);
        goto cleanup;
    }
    CallNotificationDlls(Session, PostShellHandler);

    if (!InitializeScreenSaver(Session))
        WARN("WL: Failed to initialize screen saver\n");

    /* Logon has succeeded. Play sound. */
    PlayLogonSound(Session);

    /* NOTE: The logon timestamp has to be set after calling PlayLogonSound
     * to correctly detect the startup event (first logon) */
    SetLogonTimestamp(Session);
    ReportBootOk();
    ret = TRUE;

cleanup:
    if (Session->Profile)
    {
        FreeWlxProfileInfo(Session->Profile);
        LocalFree(Session->Profile);
        Session->Profile = NULL;
    }
    FreeWlxMprInfo(&Session->MprNotifyInfo);
    ZeroMemory(&Session->MprNotifyInfo, sizeof(Session->MprNotifyInfo));

    if (!ret)
    {
        RemoveStatusMessage(Session);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Session->UserName);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Session->Domain);
        Session->UserName = Session->Domain = NULL;

        if (Session->hProfileInfo)
            UnloadUserProfile(Session->UserToken, Session->hProfileInfo);
        Session->hProfileInfo = NULL;

        /* Restore default system parameters */
        UpdatePerUserSystemParameters(0, FALSE);

        // TODO: Remove session access to window station
        // (revert what security.c!AllowAccessOnSession() does).
        SetWindowStationUser(Session->InteractiveWindowStation,
                             &LuidNone, NULL, 0);
        UpdateNamedObjectAccess(Session->UserToken, FALSE);

        /* Switch back to default SYSTEM user */
        CloseHandle(Session->UserToken);
        Session->UserToken = NULL;
        Session->LogonId = LuidNone;
    }
    else // if (ret)
    {
        SwitchDesktop(Session->ApplicationDesktop);
        RemoveStatusMessage(Session);
        Session->LogonState = STATE_LOGGED_ON;
    }
    return ret;
}


static
DWORD
WINAPI
LogoffShutdownThread(
    LPVOID Parameter)
{
    PLOGOFF_SHUTDOWN_DATA LSData = (PLOGOFF_SHUTDOWN_DATA)Parameter;
    HANDLE UserToken = LSData->Session->UserToken;
    DWORD ret = TRUE;
    UINT uFlags;

    if (UserToken && !ImpersonateLoggedOnUser(UserToken))
    {
        ERR("ImpersonateLoggedOnUser() failed with error %lu\n", GetLastError());
        return FALSE;
    }

    // FIXME: To be really fixed: need to check what needs to be kept and what needs to be removed there.
    //
    // uFlags = EWX_INTERNAL_KILL_USER_APPS | (LSData->Flags & EWX_FLAGS_MASK) |
             // ((LSData->Flags & EWX_ACTION_MASK) == EWX_LOGOFF ? EWX_CALLER_WINLOGON_LOGOFF : 0);

    uFlags = EWX_CALLER_WINLOGON |
             (LSData->Flags & (EWX_SHUTDOWN | EWX_REBOOT | EWX_POWEROFF |
                              EWX_FORCE | EWX_FORCEIFHUNG));

    TRACE("In LogoffShutdownThread with uFlags == 0x%x; exit_in_progress == %s\n",
        uFlags, ExitReactOSInProgress ? "TRUE" : "FALSE");

    ExitReactOSInProgress = TRUE;

    /* Close processes of the interactive user */
    if (!ExitWindowsEx(uFlags, 0))
    {
        ERR("Unable to kill user apps, error %lu\n", GetLastError());
        ret = FALSE;
    }

    if (UserToken)
        RevertToSelf();

    return ret;
}

static
NTSTATUS
RunLogoffShutdownThread(
    _In_ PWLSESSION Session,
    _In_opt_ PSECURITY_ATTRIBUTES psa,
    _In_ DWORD wlxAction)
{
    PCSTR pDescName;
    PLOGOFF_SHUTDOWN_DATA LSData;
    HANDLE hThread;
    DWORD dwExitCode;

    /* Validate the action */
    if (WLX_LOGGINGOFF(wlxAction))
    {
        pDescName = "Logoff";
    }
    else if (WLX_SHUTTINGDOWN(wlxAction))
    {
        pDescName = "Shutdown";
    }
    else
    {
        ASSERT(FALSE);
        return STATUS_INVALID_PARAMETER;
    }

    /* Prepare data for the logoff/shutdown thread */
    LSData = HeapAlloc(GetProcessHeap(), 0, sizeof(*LSData));
    if (!LSData)
    {
        ERR("Failed to allocate %s thread data\n", pDescName);
        return STATUS_NO_MEMORY;
    }

    /* Set the flags accordingly */
    if (WLX_LOGGINGOFF(wlxAction))
    {
        LSData->Flags = EWX_LOGOFF;
        if (wlxAction == WLX_SAS_ACTION_FORCE_LOGOFF)
            LSData->Flags |= EWX_FORCE;
    }
    else // if (WLX_SHUTTINGDOWN(wlxAction))
    {
        LSData->Flags = EWX_SHUTDOWN;
        if (wlxAction == WLX_SAS_ACTION_SHUTDOWN_POWER_OFF)
            LSData->Flags |= EWX_POWEROFF;
        else if (wlxAction == WLX_SAS_ACTION_SHUTDOWN_REBOOT)
            LSData->Flags |= EWX_REBOOT;
    }
    LSData->Flags |= ExitWindowsFlags & (EWX_FORCE | EWX_FORCEIFHUNG);

    LSData->Session = Session;

    /* Run the logoff/shutdown thread */
    hThread = CreateThread(psa, 0, LogoffShutdownThread, LSData, 0, NULL);
    if (!hThread)
    {
        ERR("Unable to create %s thread, error %lu\n", pDescName, GetLastError());
        HeapFree(GetProcessHeap(), 0, LSData);
        return STATUS_UNSUCCESSFUL;
    }
    WaitForSingleObject(hThread, INFINITE);
    HeapFree(GetProcessHeap(), 0, LSData);
    if (!GetExitCodeThread(hThread, &dwExitCode))
    {
        ERR("Unable to get %s thread exit code (error %lu)\n", pDescName, GetLastError());
        CloseHandle(hThread);
        return STATUS_UNSUCCESSFUL;
    }
    CloseHandle(hThread);
    if (dwExitCode == 0)
    {
        ERR("%s thread returned failure\n", pDescName);
        return STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}

static
DWORD
WINAPI
KillComProcesses(
    LPVOID Parameter)
{
    HANDLE UserToken = (HANDLE)Parameter;
    DWORD ret = TRUE;

    TRACE("In KillComProcesses\n");

    if (UserToken && !ImpersonateLoggedOnUser(UserToken))
    {
        ERR("ImpersonateLoggedOnUser() failed with error %lu\n", GetLastError());
        return FALSE;
    }

    /* Attempt to kill remaining processes. No notifications needed. */
    if (!ExitWindowsEx(EWX_CALLER_WINLOGON | EWX_NONOTIFY | EWX_FORCE | EWX_LOGOFF, 0))
    {
        ERR("Unable to kill COM apps, error %lu\n", GetLastError());
        ret = FALSE;
    }

    if (UserToken)
        RevertToSelf();

    return ret;
}


static
NTSTATUS
CreateLogoffSecurityAttributes(
    OUT PSECURITY_ATTRIBUTES* ppsa)
{
    /* The following code is not working yet and messy */
    /* Still, it gives some ideas about data types and functions involved and */
    /* required to set up a SECURITY_DESCRIPTOR for a SECURITY_ATTRIBUTES */
    /* instance for a thread, to allow that  thread to ImpersonateLoggedOnUser(). */
    /* Specifically THREAD_SET_THREAD_TOKEN is required. */
    PSECURITY_DESCRIPTOR SecurityDescriptor = NULL;
    PSECURITY_ATTRIBUTES psa = 0;
    BYTE* pMem;
    PACL pACL;
    EXPLICIT_ACCESS Access;
    PSID pEveryoneSID = NULL;
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };

    *ppsa = NULL;

    // Let's first try to enumerate what kind of data we need for this to ever work:
    // 1.  The Winlogon SID, to be able to give it THREAD_SET_THREAD_TOKEN.
    // 2.  The users SID (the user trying to logoff, or rather shut down the system).
    // 3.  At least two EXPLICIT_ACCESS instances:
    // 3.1 One for Winlogon itself, giving it the rights
    //     required to THREAD_SET_THREAD_TOKEN (as it's needed to successfully call
    //     ImpersonateLoggedOnUser).
    // 3.2 One for the user, to allow *that* thread to perform its work.
    // 4.  An ACL to hold the these EXPLICIT_ACCESS ACE's.
    // 5.  A SECURITY_DESCRIPTOR to hold the ACL, and finally.
    // 6.  A SECURITY_ATTRIBUTES instance to pull all of this required stuff
    //     together, to hand it to CreateThread.
    //
    // However, it seems struct LOGOFF_SHUTDOWN_DATA doesn't contain
    // these required SID's, why they'd have to be added.
    // The Winlogon's own SID should probably only be created once,
    // while the user's SID obviously must be created for each new user.
    // Might as well store it when the user logs on?

    if(!AllocateAndInitializeSid(&WorldAuthority,
                                 1,
                                 SECURITY_WORLD_RID,
                                 0, 0, 0, 0, 0, 0, 0,
                                 &pEveryoneSID))
    {
        ERR("Failed to initialize security descriptor for logoff thread!\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* set up the required security attributes to be able to shut down */
    /* To save space and time, allocate a single block of memory holding */
    /* both SECURITY_ATTRIBUTES and SECURITY_DESCRIPTOR */
    pMem = HeapAlloc(GetProcessHeap(),
                     0,
                     sizeof(SECURITY_ATTRIBUTES) +
                     SECURITY_DESCRIPTOR_MIN_LENGTH +
                     sizeof(ACL));
    if (!pMem)
    {
        ERR("Failed to allocate memory for logoff security descriptor!\n");
        return STATUS_NO_MEMORY;
    }

    /* Note that the security descriptor needs to be in _absolute_ format, */
    /* meaning its members must be pointers to other structures, rather */
    /* than the relative format using offsets */
    psa = (PSECURITY_ATTRIBUTES)pMem;
    SecurityDescriptor = (PSECURITY_DESCRIPTOR)(pMem + sizeof(SECURITY_ATTRIBUTES));
    pACL = (PACL)(((PBYTE)SecurityDescriptor) + SECURITY_DESCRIPTOR_MIN_LENGTH);

    // Initialize an EXPLICIT_ACCESS structure for an ACE.
    // The ACE will allow this thread to log off (and shut down the system, currently).
    ZeroMemory(&Access, sizeof(Access));
    Access.grfAccessPermissions = THREAD_SET_THREAD_TOKEN;
    Access.grfAccessMode = SET_ACCESS; // GRANT_ACCESS?
    Access.grfInheritance = NO_INHERITANCE;
    Access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Access.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    Access.Trustee.ptstrName = pEveryoneSID;

    if (SetEntriesInAcl(1, &Access, NULL, &pACL) != ERROR_SUCCESS)
    {
        ERR("Failed to set Access Rights for logoff thread. Logging out will most likely fail.\n");

        HeapFree(GetProcessHeap(), 0, pMem);
        return STATUS_UNSUCCESSFUL;
    }

    if (!InitializeSecurityDescriptor(SecurityDescriptor, SECURITY_DESCRIPTOR_REVISION))
    {
        ERR("Failed to initialize security descriptor for logoff thread!\n");
        HeapFree(GetProcessHeap(), 0, pMem);
        return STATUS_UNSUCCESSFUL;
    }

    if (!SetSecurityDescriptorDacl(SecurityDescriptor,
                                   TRUE,     // bDaclPresent flag
                                   pACL,
                                   FALSE))   // not a default DACL
    {
        ERR("SetSecurityDescriptorDacl Error %lu\n", GetLastError());
        HeapFree(GetProcessHeap(), 0, pMem);
        return STATUS_UNSUCCESSFUL;
    }

    psa->nLength = sizeof(SECURITY_ATTRIBUTES);
    psa->lpSecurityDescriptor = SecurityDescriptor;
    psa->bInheritHandle = FALSE;

    *ppsa = psa;

    return STATUS_SUCCESS;
}

static
VOID
DestroyLogoffSecurityAttributes(
    IN PSECURITY_ATTRIBUTES psa)
{
    if (psa)
    {
        HeapFree(GetProcessHeap(), 0, psa);
    }
}


static
NTSTATUS
HandleLogoff(
    _Inout_ PWLSESSION Session,
    _In_ DWORD wlxAction)
{
    PSECURITY_ATTRIBUTES psa;
    HANDLE hThread;
    NTSTATUS Status;

    StopDesktopCompositorWatch(Session);
    Status = CreateLogoffSecurityAttributes(&psa);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to create Logoff security descriptor. Status 0x%08lx\n", Status);
        return Status;
    }

    /* Run the Logoff thread. Log off as well if we are
     * invoked as part of a shutdown operation. */
    Status = RunLogoffShutdownThread(Session, psa,
                                     WLX_LOGGINGOFF(wlxAction)
                                        ? wlxAction
                                        : WLX_SAS_ACTION_LOGOFF);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to start the Logoff thread, Status 0x%08lx\n", Status);
        DestroyLogoffSecurityAttributes(psa);
        return Status;
    }

    /* Invoke Logoff notifications on the application desktop */
    SwitchDesktop(Session->ApplicationDesktop);
    DisplayStatusMessage(Session, Session->ApplicationDesktop, IDS_LOGGINGOFF);
    CallNotificationDlls(Session, LogoffHandler);
    RemoveStatusMessage(Session);

    /* The remaining Logoff steps run on the Winlogon desktop */
    SwitchDesktop(Session->WinlogonDesktop);

    PlayLogoffShutdownSound(Session, WLX_SHUTTINGDOWN(wlxAction));

    /* Close all user network connections */
    DisplayStatusMessage(Session, Session->WinlogonDesktop, IDS_CLOSINGNETWORKCONNECTIONS);
    CloseAllConnections(Session);
    // TODO: Do any other user-specific network-related cleaning:
    // user-added NetAPI message aliases; user cached credentials (remote login)...

    SetWindowStationUser(Session->InteractiveWindowStation,
                         &LuidNone, NULL, 0);

    /* Kill remaining COM processes that may have been started by logoff scripts */
    hThread = CreateThread(psa, 0, KillComProcesses, (PVOID)Session->UserToken, 0, NULL);
    if (hThread)
    {
        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
    }

    /* We're done with the SECURITY_DESCRIPTOR */
    DestroyLogoffSecurityAttributes(psa);

    DisplayStatusMessage(Session, Session->WinlogonDesktop, IDS_SAVEYOURSETTINGS);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Session->UserName);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Session->Domain);
    Session->UserName = Session->Domain = NULL;

    if (Session->hProfileInfo)
        UnloadUserProfile(Session->UserToken, Session->hProfileInfo);
    Session->hProfileInfo = NULL;

    /* Restore default system parameters */
    UpdatePerUserSystemParameters(0, FALSE);

    // TODO: Remove session access to window station
    // (revert what security.c!AllowAccessOnSession() does).
    UpdateNamedObjectAccess(Session->UserToken, FALSE);

    /* Switch back to default SYSTEM user */
    CloseHandle(Session->UserToken);
    Session->UserToken = NULL;
    Session->LogonId = LuidNone;

    Session->LogonState = STATE_LOGGED_OFF;

    return STATUS_SUCCESS;
}

static
INT_PTR
CALLBACK
ShutdownComputerWindowProc(
    IN HWND hwndDlg,
    IN UINT uMsg,
    IN WPARAM wParam,
    IN LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);

    switch (uMsg)
    {
        case WM_COMMAND:
        {
            switch (LOWORD(wParam))
            {
                case IDC_BTNSHTDOWNCOMPUTER:
                    EndDialog(hwndDlg, IDC_BTNSHTDOWNCOMPUTER);
                    return TRUE;
            }
            break;
        }
        case WM_INITDIALOG:
        {
            /* Remove the Close menu item */
            DeleteMenu(GetSystemMenu(hwndDlg, FALSE), SC_CLOSE, MF_BYCOMMAND);
            return TRUE;
        }
    }
    return FALSE;
}

static
VOID
UninitializeSAS(
    IN OUT PWLSESSION Session)
{
    if (Session->SASWindow)
    {
        DestroyWindow(Session->SASWindow);
        Session->SASWindow = NULL;
    }
    if (Session->hEndOfScreenSaverThread)
        SetEvent(Session->hEndOfScreenSaverThread);
    UnregisterClassW(WINLOGON_SAS_CLASS, hAppInstance);
}

static
VOID
ShutdownSessionZero(VOID)
{
    HANDLE Request, Complete;

    Request = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Global\\WininitShutdownRequest");
    Complete = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\WininitShutdownComplete");
    if (Request && Complete)
    {
        SetEvent(Request);
        WaitForSingleObject(Complete, INFINITE);
    }
    else
    {
        ERR("WL: Could not reach wininit for the session 0 shutdown (error %lu)\n", GetLastError());
    }

    if (Complete)
        CloseHandle(Complete);
    if (Request)
        CloseHandle(Request);
}

NTSTATUS
HandleShutdown(
    IN OUT PWLSESSION Session,
    IN DWORD wlxAction)
{
    NTSTATUS Status;
    UINT uMsgId;
    BOOLEAN Old;

    /* Display the appropriate shutdown or reboot message */
    if (wlxAction == WLX_SAS_ACTION_SHUTDOWN_REBOOT)
        uMsgId = IDS_REACTOSISRESTARTING;
    else
        uMsgId = IDS_REACTOSISSHUTTINGDOWN;

    // SwitchDesktop(Session->WinlogonDesktop);
    DisplayStatusMessage(Session, Session->WinlogonDesktop, uMsgId);

    if (Session->LogonState != STATE_INIT)
    {
        /* The interactive user has already agreed to log off. */
        ASSERT(Session->Gina.Initialized);
        CallNotificationDlls(Session, ShutdownHandler);
        Session->Gina.Functions.WlxShutdown(Session->Gina.Context, wlxAction);
    }

    /* Setup and LiveCD shells also need a chance to save work or cancel. */
    Status = RunLogoffShutdownThread(Session, NULL, wlxAction);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to start the Shutdown thread, Status 0x%08lx\n", Status);
        return Status;
    }

    if (Session->LogonState == STATE_INIT)
    {
        /* A setup shell has no separate user-logoff phase. */
        CallNotificationDlls(Session, ShutdownHandler);
        if (Session->Gina.Initialized)
            Session->Gina.Functions.WlxShutdown(Session->Gina.Context, wlxAction);
    }

    /* Show again the shutdown message */
    // SwitchDesktop(Session->WinlogonDesktop); // Re-enable if you notice the desktop may have switched to something else.
    DisplayStatusMessage(Session, Session->WinlogonDesktop, uMsgId);

    ShutdownSessionZero();

    /* Destroy SAS window */
    UninitializeSAS(Session);

    /* Now we can shut down NT */
    TRACE("Shutting down NT...\n");
    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &Old);
    if (wlxAction == WLX_SAS_ACTION_SHUTDOWN_REBOOT)
    {
        NtShutdownSystem(ShutdownReboot);
    }
    else
    {
        if (FALSE)
        {
            /* FIXME - only show this dialog if it's a shutdown and the computer doesn't support APM */
            DialogBox(hAppInstance, MAKEINTRESOURCE(IDD_SHUTDOWNCOMPUTER),
                      GetDesktopWindow(), ShutdownComputerWindowProc);
        }
        if (wlxAction == WLX_SAS_ACTION_SHUTDOWN_POWER_OFF)
            NtShutdownSystem(ShutdownPowerOff);
        else // if (wlxAction == WLX_SAS_ACTION_SHUTDOWN)
            NtShutdownSystem(ShutdownNoReboot);
    }
    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, Old, FALSE, &Old);
    return STATUS_SUCCESS;
}

static
VOID
HandleSuspend(
    IN DWORD wlxAction)
{
    BOOLEAN Hibernate = (wlxAction == WLX_SAS_ACTION_SHUTDOWN_HIBERNATE);
    SYSTEM_POWER_CAPABILITIES Capabilities;
    NTSTATUS Status;
    BOOLEAN Old;

    if (!Hibernate &&
        NT_SUCCESS(NtPowerInformation(SystemPowerCapabilities, NULL, 0, &Capabilities, sizeof(Capabilities))) &&
        Capabilities.AoAc)
    {
        DefWindowProcW(GetDesktopWindow(), WM_SYSCOMMAND, SC_MONITORPOWER, 2);
        return;
    }

    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &Old);
    Status = NtInitiatePowerAction(Hibernate ? PowerActionHibernate : PowerActionSleep,
                                   Hibernate ? PowerSystemHibernate : PowerSystemSleeping1,
                                   POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED,
                                   TRUE);
    RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, Old, FALSE, &Old);
    if (!NT_SUCCESS(Status))
        ERR("Power action for SAS action 0x%lx failed, Status 0x%08lx\n", wlxAction, Status);
}

static
VOID
DoGenericAction(
    IN OUT PWLSESSION Session,
    IN DWORD wlxAction)
{
    DWORD dwSignIn;

    switch (wlxAction)
    {
        case WLX_SAS_ACTION_LOGON: /* 0x01 */
            if (Session->LogonState == STATE_LOGGED_OFF_SAS)
            {
                dwSignIn = HandOverConsoleSignIn(Session);
                if (dwSignIn == ERROR_SUCCESS || dwSignIn == ERROR_CANCELLED)
                {
                    CloseHandle(Session->UserToken);
                    Session->UserToken = NULL;
                    Session->LogonState = STATE_LOGGED_OFF;
                    if (dwSignIn == ERROR_SUCCESS)
                        EndConsoleSession();
                    Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
                }
                else if (!HandleLogon(Session))
                {
                    Session->LogonState = STATE_LOGGED_OFF;
                    HandleRemoteLogonDone(Session);
                    Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
                }
                HandleRemoteLogonDone(Session);
            }
            break;
        case WLX_SAS_ACTION_NONE: /* 0x02 */
            if (Session->LogonState == STATE_LOGGED_OFF_SAS)
            {
                Session->LogonState = STATE_LOGGED_OFF;
                HandleRemoteLogonDone(Session);
                Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
            }
            else if (Session->LogonState == STATE_LOGGED_ON_SAS)
            {
                Session->LogonState = STATE_LOGGED_ON;
            }
            else if (Session->LogonState == STATE_LOCKED_SAS)
            {
                Session->LogonState = STATE_LOCKED;
                Session->Gina.Functions.WlxDisplayLockedNotice(Session->Gina.Context);
            }
            break;
        case WLX_SAS_ACTION_LOCK_WKSTA: /* 0x03 */
            if ((Session->LogonState == STATE_LOGGED_ON) ||
                (Session->LogonState == STATE_LOGGED_ON_SAS))
            {
                if (Session->Gina.Functions.WlxIsLockOk(Session->Gina.Context))
                {
                    Session->LogonState = STATE_LOCKED;
                    SwitchDesktop(Session->WinlogonDesktop);
                    ReplyMessage(TRUE);
                    /* We may be on the Logged-On SAS dialog, in which case
                     * we need to close it if the lock action came via Win-L */
                    CloseAllDialogWindows();
                    CallNotificationDlls(Session, LockHandler);
                    Session->Gina.Functions.WlxDisplayLockedNotice(Session->Gina.Context);
                }
            }
            break;
        case WLX_SAS_ACTION_LOGOFF: /* 0x04 */
        case WLX_SAS_ACTION_SHUTDOWN: /* 0x05 */
        case WLX_SAS_ACTION_FORCE_LOGOFF: /* 0x09 */
        case WLX_SAS_ACTION_SHUTDOWN_POWER_OFF: /* 0x0a */
        case WLX_SAS_ACTION_SHUTDOWN_REBOOT: /* 0x0b */
            if ((Session->LogonState != STATE_INIT) &&
                (Session->LogonState != STATE_LOGGED_OFF) &&
                (Session->LogonState != STATE_LOGGED_OFF_SAS) &&
                (Session->LogonState != STATE_SHUT_DOWN))
            {
                ASSERT((Session->LogonState == STATE_LOGGED_ON) ||
                       (Session->LogonState == STATE_LOGGED_ON_SAS) ||
                       (Session->LogonState == STATE_LOCKED) ||
                       (Session->LogonState == STATE_LOCKED_SAS));

                if (!Session->Gina.Functions.WlxIsLogoffOk(Session->Gina.Context))
                    break;
                if (!NT_SUCCESS(HandleLogoff(Session, wlxAction)))
                {
                    RemoveStatusMessage(Session);
                    break;
                }
                Session->Gina.Functions.WlxLogoff(Session->Gina.Context);
            }
            if (WLX_SHUTTINGDOWN(wlxAction))
            {
                if (!NT_SUCCESS(HandleShutdown(Session, wlxAction)))
                {
                    RemoveStatusMessage(Session);
                    if (Session->LogonState == STATE_INIT)
                        SwitchDesktop(Session->ApplicationDesktop);
                    else
                    {
                        Session->LogonState = STATE_LOGGED_OFF;
                        Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
                    }
                }
            }
            else
            {
                RemoveStatusMessage(Session);
                Session->LogonState = STATE_LOGGED_OFF;
                EndRemoteOnlySession();
                Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
            }
            break;
        case WLX_SAS_ACTION_TASKLIST: /* 0x07 */
            if ((Session->LogonState == STATE_LOGGED_ON) ||
                (Session->LogonState == STATE_LOGGED_ON_SAS))
            {
                /* Start a Task-Manager instance on the application desktop.
                 * If the user pressed Ctrl-Shift-Esc while being on the
                 * Logged-On SAS dialog (on the Winlogon desktop), stay there. */
                StartTaskManager(Session);
            }
            break;
        case WLX_SAS_ACTION_SHUTDOWN_SLEEP: /* 0x0c */
        case WLX_SAS_ACTION_SHUTDOWN_SLEEP2: /* 0x0d */
        case WLX_SAS_ACTION_SHUTDOWN_HIBERNATE: /* 0x0e */
            HandleSuspend(wlxAction);
            DoGenericAction(Session, WLX_SAS_ACTION_NONE);
            break;
        case WLX_SAS_ACTION_UNLOCK_WKSTA: /* 0x08 */
            if ((Session->LogonState == STATE_LOCKED) ||
                (Session->LogonState == STATE_LOCKED_SAS))
            {
                SwitchDesktop(Session->ApplicationDesktop);
                CallNotificationDlls(Session, UnlockHandler);
                RemoveStatusMessage(Session);
                Session->LogonState = STATE_LOGGED_ON;
                HandleConsoleSignIn(Session);
            }
            break;
        default:
            WARN("Unknown SAS action 0x%lx\n", wlxAction);
    }
}

static
VOID
DispatchSAS(
    IN OUT PWLSESSION Session,
    IN DWORD dwSasType)
{
    DWORD wlxAction = WLX_SAS_ACTION_NONE;
    PSID LogonSid = NULL; /* FIXME */
    BOOL bSecure = TRUE;

    switch (dwSasType)
    {
        case WLX_SAS_TYPE_CTRL_ALT_DEL:
            switch (Session->LogonState)
            {
                case STATE_INIT:
                    Session->LogonState = STATE_LOGGED_OFF;
                    RemoveStatusMessage(Session);
                    Session->Gina.Functions.WlxDisplaySASNotice(Session->Gina.Context);
                    return;

                case STATE_LOGGED_OFF:
                    Session->LogonState = STATE_LOGGED_OFF_SAS;

                    CloseAllDialogWindows();

                    Session->Options = 0;

                    wlxAction = (DWORD)Session->Gina.Functions.WlxLoggedOutSAS(
                        Session->Gina.Context,
                        Session->SASAction,
                        &Session->LogonId,
                        LogonSid,
                        &Session->Options,
                        &Session->UserToken,
                        &Session->MprNotifyInfo,
                        (PVOID*)&Session->Profile);
                    break;

                case STATE_LOGGED_OFF_SAS:
                    /* Ignore SAS if we are already in an SAS state */
                    return;

                case STATE_LOGGED_ON:
                    Session->LogonState = STATE_LOGGED_ON_SAS;
                    SwitchDesktop(Session->WinlogonDesktop);
                    wlxAction = (DWORD)Session->Gina.Functions.WlxLoggedOnSAS(Session->Gina.Context, dwSasType, NULL);
                    if ((wlxAction == WLX_SAS_ACTION_NONE) ||
                        (wlxAction == WLX_SAS_ACTION_TASKLIST))
                    {
                        /*
                         * If the user canceled (WLX_SAS_ACTION_NONE) the
                         * Logged-On SAS dialog, or clicked on the Task-Manager
                         * button (WLX_SAS_ACTION_TASKLIST), switch back to
                         * the application desktop and return to log-on state.
                         * In the latter case, the Task-Manager is launched
                         * by DoGenericAction(WLX_SAS_ACTION_TASKLIST), which
                         * doesn't automatically do the switch back, because
                         * the user may have also pressed on Ctrl-Shift-Esc
                         * to start it while being on the Logged-On SAS dialog
                         * and wanting to stay there.
                         */
                        SwitchDesktop(Session->ApplicationDesktop);
                        Session->LogonState = STATE_LOGGED_ON;
                    }
                    break;

                case STATE_LOGGED_ON_SAS:
                    /* Ignore SAS if we are already in an SAS state */
                    return;

                case STATE_LOCKED:
                    Session->LogonState = STATE_LOCKED_SAS;

                    CloseAllDialogWindows();

                    wlxAction = (DWORD)Session->Gina.Functions.WlxWkstaLockedSAS(Session->Gina.Context, dwSasType);
                    break;

                case STATE_LOCKED_SAS:
                    /* Ignore SAS if we are already in an SAS state */
                    return;

                default:
                    return;
            }
            break;

        case WLX_SAS_TYPE_AUTHENTICATED:
            if (Session->LogonState != STATE_LOGGED_OFF)
            {
                HandleRemoteLogonDone(Session);
                return;
            }
            Session->LogonState = STATE_LOGGED_OFF_SAS;
            CloseAllDialogWindows();
            Session->Options = 0;
            wlxAction = (DWORD)Session->Gina.Functions.WlxLoggedOutSAS(Session->Gina.Context,
                                                                       WLX_SAS_TYPE_AUTHENTICATED,
                                                                       &Session->LogonId,
                                                                       LogonSid,
                                                                       &Session->Options,
                                                                       &Session->UserToken,
                                                                       &Session->MprNotifyInfo,
                                                                       (PVOID*)&Session->Profile);
            if (wlxAction != WLX_SAS_ACTION_LOGON && wlxAction != WLX_SAS_ACTION_NONE)
                HandleRemoteLogonDone(Session);
            break;

        case WLX_SAS_TYPE_TIMEOUT:
            return;

        case WLX_SAS_TYPE_SCRNSVR_TIMEOUT:
            if (!Session->Gina.Functions.WlxScreenSaverNotify(Session->Gina.Context, &bSecure))
            {
                /* Skip start of screen saver */
                SetEvent(Session->hEndOfScreenSaver);
            }
            else
            {
                StartScreenSaver(Session);
                if (bSecure)
                {
                    wlxAction = WLX_SAS_ACTION_LOCK_WKSTA;
//                    DoGenericAction(Session, WLX_SAS_ACTION_LOCK_WKSTA);
                }
            }
            break;

        case WLX_SAS_TYPE_SCRNSVR_ACTIVITY:
            SetEvent(Session->hUserActivity);
            break;
    }

    DoGenericAction(Session, wlxAction);

    if (dwSasType != WLX_SAS_TYPE_CTRL_ALT_DEL)
        return;

    if (Session->LogonState == STATE_LOGGED_ON_SAS)
    {
        SwitchDesktop(Session->ApplicationDesktop);
        Session->LogonState = STATE_LOGGED_ON;
    }
    else if (Session->LogonState == STATE_LOCKED_SAS)
    {
        Session->LogonState = STATE_LOCKED;
        Session->Gina.Functions.WlxDisplayLockedNotice(Session->Gina.Context);
    }
}

static
BOOL
RegisterHotKeys(
    IN PWLSESSION Session,
    IN HWND hwndSAS)
{
    /* Register Ctrl+Alt+Del hotkey */
    if (!RegisterHotKey(hwndSAS, IDHK_CTRL_ALT_DEL, MOD_CONTROL | MOD_ALT, VK_DELETE))
    {
        ERR("WL: Unable to register Ctrl+Alt+Del hotkey\n");
        return FALSE;
    }

    /* Register Ctrl+Shift+Esc "Task Manager" hotkey (optional) */
    Session->TaskManHotkey = RegisterHotKey(hwndSAS, IDHK_CTRL_SHIFT_ESC, MOD_CONTROL | MOD_SHIFT, VK_ESCAPE);
    if (!Session->TaskManHotkey)
        WARN("WL: Unable to register Ctrl+Shift+Esc hotkey\n");

    /* Register Win+L "Lock Workstation" hotkey (optional) */
    Session->LockWkStaHotkey = RegisterHotKey(hwndSAS, IDHK_WIN_L, MOD_WIN, 'L');
    if (!Session->LockWkStaHotkey)
        WARN("WL: Unable to register Win+L hotkey\n");

    return TRUE;
}

static
BOOL
UnregisterHotKeys(
    IN PWLSESSION Session,
    IN HWND hwndSAS)
{
    /* Unregister the hotkeys */
    UnregisterHotKey(hwndSAS, IDHK_CTRL_ALT_DEL);

    if (Session->TaskManHotkey)
        UnregisterHotKey(hwndSAS, IDHK_CTRL_SHIFT_ESC);

    if (Session->LockWkStaHotkey)
        UnregisterHotKey(hwndSAS, IDHK_WIN_L);

    return TRUE;
}

/* FIXME: Placeholder ToggleKeys tones; the Windows 11 frequencies and duration are unmeasured */
#define TOGGLE_TONE_ON_HZ      880
#define TOGGLE_TONE_OFF_HZ     440
#define TOGGLE_TONE_MS         100
#define TOGGLE_TONE_RATE       22050
#define TOGGLE_TONE_FADE_MS    5

typedef struct _TONE_WAVE
{
    DWORD Riff;
    DWORD RiffSize;
    DWORD Wave;
    DWORD Fmt;
    DWORD FmtSize;
    PCMWAVEFORMAT Format;
    DWORD Data;
    DWORD DataSize;
    SHORT Samples[TOGGLE_TONE_RATE * TOGGLE_TONE_MS / 1000];
} TONE_WAVE;

C_ASSERT(FIELD_OFFSET(TONE_WAVE, Samples) == 44);

static TONE_WAVE ToneOn, ToneOff;
static BOOL TonesBuilt;

static VOID
BuildTone(
    _Out_ TONE_WAVE *Tone,
    _In_ UINT Frequency)
{
    const double Pi = 3.14159265358979323846;
    const UINT Count = ARRAYSIZE(Tone->Samples);
    const UINT Fade = TOGGLE_TONE_RATE * TOGGLE_TONE_FADE_MS / 1000;
    UINT i;

    Tone->Riff = 0x46464952;
    Tone->RiffSize = FIELD_OFFSET(TONE_WAVE, Samples) + sizeof(Tone->Samples) - 8;
    Tone->Wave = 0x45564157;
    Tone->Fmt = 0x20746D66;
    Tone->FmtSize = sizeof(PCMWAVEFORMAT);
    Tone->Format.wf.wFormatTag = WAVE_FORMAT_PCM;
    Tone->Format.wf.nChannels = 1;
    Tone->Format.wf.nSamplesPerSec = TOGGLE_TONE_RATE;
    Tone->Format.wf.nAvgBytesPerSec = TOGGLE_TONE_RATE * sizeof(SHORT);
    Tone->Format.wf.nBlockAlign = sizeof(SHORT);
    Tone->Format.wBitsPerSample = 16;
    Tone->Data = 0x61746164;
    Tone->DataSize = sizeof(Tone->Samples);

    for (i = 0; i < Count; i++)
    {
        double Gain = 0.4;

        if (i < Fade)
            Gain *= (double)i / Fade;
        else if (i >= Count - Fade)
            Gain *= (double)(Count - 1 - i) / Fade;
        Tone->Samples[i] = (SHORT)(Gain * 32767.0 * sin(2.0 * Pi * Frequency * i / TOGGLE_TONE_RATE));
    }
}

static VOID
PlayToggleTone(
    _In_ BOOL bOn)
{
    if (!TonesBuilt)
    {
        BuildTone(&ToneOn, TOGGLE_TONE_ON_HZ);
        BuildTone(&ToneOff, TOGGLE_TONE_OFF_HZ);
        TonesBuilt = TRUE;
    }

    if (!PlaySoundRoutine((LPCWSTR)(bOn ? &ToneOn : &ToneOff), TRUE, SND_MEMORY | SND_ASYNC | SND_NODEFAULT))
        Beep(bOn ? TOGGLE_TONE_ON_HZ : TOGGLE_TONE_OFF_HZ, TOGGLE_TONE_MS);
}

static
BOOL
HandleMessageBeep(
    _In_ PWLSESSION Session,
    _In_ UINT uType)
{
    LPWSTR EventName;

    switch (uType)
    {
        case 0xFFFFFFFF:
            EventName = NULL;
            break;
        case MB_OK:
            EventName = L"SystemDefault";
            break;
        case MB_ICONASTERISK:
            EventName = L"SystemAsterisk";
            break;
        case MB_ICONEXCLAMATION:
            EventName = L"SystemExclamation";
            break;
        case MB_ICONHAND:
            EventName = L"SystemHand";
            break;
        case MB_ICONQUESTION:
            EventName = L"SystemQuestion";
            break;
        default:
            WARN("Unhandled type %d\n", uType);
            EventName = L"SystemDefault";
    }

    return PlayEventSound(Session, EventName);
}

static
LRESULT
CALLBACK
SASWindowProc(
    IN HWND hwndDlg,
    IN UINT uMsg,
    IN WPARAM wParam,
    IN LPARAM lParam)
{
    PWLSESSION Session = (PWLSESSION)GetWindowLongPtr(hwndDlg, GWLP_USERDATA);

    switch (uMsg)
    {
        case WM_HOTKEY:
        {
            switch (wParam)
            {
                case IDHK_CTRL_ALT_DEL:
                {
                    TRACE("SAS: CONTROL+ALT+DELETE\n");
                    if (!Session->Gina.UseCtrlAltDelete)
                        break;
                    PostMessageW(Session->SASWindow, WLX_WM_SAS, WLX_SAS_TYPE_CTRL_ALT_DEL, 0);
                    return TRUE;
                }
                case IDHK_CTRL_SHIFT_ESC:
                {
                    TRACE("SAS: CONTROL+SHIFT+ESCAPE\n");
                    DoGenericAction(Session, WLX_SAS_ACTION_TASKLIST);
                    return TRUE;
                }
                case IDHK_WIN_L:
                {
                    TRACE("SAS: WIN+L\n");
                    PostMessageW(Session->SASWindow, WM_LOGONNOTIFY, LN_LOCK_WORKSTATION, 0);
                    return TRUE;
                }
            }
            break;
        }
        case WM_CREATE:
        {
            /* Get the session pointer from the create data */
            Session = (PWLSESSION)((LPCREATESTRUCT)lParam)->lpCreateParams;

            /* Save the Session pointer */
            SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, (LONG_PTR)Session);
            if (GetSetupType())
                return TRUE;
            return RegisterHotKeys(Session, hwndDlg);
        }
        case WM_DESTROY:
        {
            if (!GetSetupType())
                UnregisterHotKeys(Session, hwndDlg);
            PostQuitMessage(0);
            return TRUE;
        }
        case WM_SETTINGCHANGE:
        {
            UINT uiAction = (UINT)wParam;
            if (uiAction == SPI_SETSCREENSAVETIMEOUT
             || uiAction == SPI_SETSCREENSAVEACTIVE)
            {
                SetEvent(Session->hScreenSaverParametersChanged);
            }
            return TRUE;
        }
        case WLX_WM_REMOTE_CONSOLE:
        {
            return HandleRemoteConsoleMessage(Session, (struct _REMOTE_CONSOLE_MESSAGE *)lParam);
        }
        case WLX_WM_REMOTE_END:
        {
            if (Session->LogonState == STATE_LOGGED_OFF)
                EndConsoleSession();
            return TRUE;
        }
        case WLX_WM_REMOTE_CONTENTION:
        {
            ResolveRemoteContention(Session);
            return TRUE;
        }
        case WLX_WM_REMOTE_LOCKED:
        {
            if (Session->LogonState == STATE_LOCKED)
                Session->Gina.Functions.WlxDisplayLockedNotice(Session->Gina.Context);
            return TRUE;
        }
        case WM_LOGONNOTIFY:
        {
            switch(wParam)
            {
                case LN_MESSAGE_BEEP:
                {
                    return HandleMessageBeep(Session, lParam);
                }
                case LN_SHELL_EXITED:
                {
                    /* lParam is the exit code */
                    if (lParam != 1 &&
                        Session->LogonState != STATE_LOGGED_OFF &&
                        Session->LogonState != STATE_LOGGED_OFF_SAS)
                    {
                        SetTimer(hwndDlg, 1, 1000, NULL);
                    }
                    break;
                }
                case LN_START_SCREENSAVE:
                {
                    DispatchSAS(Session, WLX_SAS_TYPE_SCRNSVR_TIMEOUT);
                    break;
                }
                case LN_ACCESSIBILITY:
                {
                    if (LOWORD(lParam) == SPI_SETTOGGLEKEYS &&
                        (HIWORD(lParam) == LN_ACCESS_TONE_ON || HIWORD(lParam) == LN_ACCESS_TONE_OFF))
                    {
                        PlayToggleTone(HIWORD(lParam) == LN_ACCESS_TONE_ON);
                    }
                    else
                    {
                        StartAccessibilityHelper(Session, lParam);
                    }
                    break;
                }
                case LN_LOCK_WORKSTATION:
                {
                    DoGenericAction(Session, WLX_SAS_ACTION_LOCK_WKSTA);
                    break;
                }
                case LN_LOGOFF:
                {
                    UINT Flags = (UINT)lParam;
                    UINT Action = Flags & EWX_ACTION_MASK;
                    DWORD wlxAction;

                    TRACE("\tFlags : 0x%lx\n", lParam);

                    /*
                     * Our caller (USERSRV) should have added the shutdown flag
                     * when setting also poweroff or reboot.
                     */
                    if ((Action & (EWX_POWEROFF | EWX_REBOOT)) && !(Action & EWX_SHUTDOWN))
                    {
                        ERR("Missing EWX_SHUTDOWN flag for poweroff or reboot; action 0x%x\n", Action);
                        return STATUS_INVALID_PARAMETER;
                    }

                    // INVESTIGATE: Our HandleLogoff/HandleShutdown may instead
                    // take an EWX_* flags combination to determine what to do
                    // more precisely.
                    /* Map EWX_* flags to WLX_* actions and check for any unhandled flag */
                    if (Action & EWX_POWEROFF)
                    {
                        wlxAction = WLX_SAS_ACTION_SHUTDOWN_POWER_OFF;
                        Action &= ~(EWX_SHUTDOWN | EWX_POWEROFF);
                    }
                    else if (Action & EWX_REBOOT)
                    {
                        wlxAction = WLX_SAS_ACTION_SHUTDOWN_REBOOT;
                        Action &= ~(EWX_SHUTDOWN | EWX_REBOOT);
                    }
                    else if (Action & EWX_SHUTDOWN)
                    {
                        wlxAction = WLX_SAS_ACTION_SHUTDOWN;
                        Action &= ~EWX_SHUTDOWN;
                    }
                    else // EWX_LOGOFF
                    {
                        if (Action & EWX_FORCE)
                            wlxAction = WLX_SAS_ACTION_FORCE_LOGOFF;
                        else
                            wlxAction = WLX_SAS_ACTION_LOGOFF;
                        Action &= ~(EWX_LOGOFF | EWX_FORCE);
                    }
                    Action &= ~EWX_FORCE;
                    if (Action)
                        ERR("Unhandled EWX_* action flags: 0x%x\n", Action);

                    TRACE("In LN_LOGOFF, exit_in_progress == %s\n",
                        ExitReactOSInProgress ? "TRUE" : "FALSE");

                    /*
                     * In case a parallel shutdown request is done (while we are
                     * being to shut down) and it was not done by Winlogon itself,
                     * then just stop here.
                     */
#if 0
// This code is commented at the moment (even if it's correct) because
// our log-offs do not really work: the shell is restarted, no app is killed
// etc... and as a result you just get explorer opening "My Documents". And
// if you try now a shut down, it won't work because winlogon thinks it is
// still in the middle of a shutdown.
// Maybe we also need to reset ExitReactOSInProgress somewhere else??
                    if (ExitReactOSInProgress && (lParam & EWX_CALLER_WINLOGON) == 0)
                    {
                        break;
                    }
#endif
                    /* Now do the shutdown action proper */
                    ExitWindowsFlags = Flags & (EWX_FORCE | EWX_FORCEIFHUNG);
                    DoGenericAction(Session, wlxAction);
                    ExitWindowsFlags = 0;
                    return 1;
                }
                case LN_LOGOFF_CANCELED:
                {
                    ERR("Logoff canceled! Before: exit_in_progress == %s; After: FALSE\n",
                        ExitReactOSInProgress ? "TRUE" : "FALSE");

                    ExitReactOSInProgress = FALSE;
                    TerminateSystemShutdown();
                    return 1;
                }
                default:
                {
                    ERR("WM_LOGONNOTIFY case %d is unimplemented\n", wParam);
                }
            }
            return 0;
        }
        case WM_TIMER:
        {
            if (wParam == 1)
            {
                KillTimer(hwndDlg, 1);
                RestartUserShell(Session);
            }
            else if (wParam == 2)
            {
                KillTimer(hwndDlg, 2);
                if (Session->LogonState != STATE_LOGGED_OFF &&
                    Session->LogonState != STATE_LOGGED_OFF_SAS)
                {
                    RestartDesktopCompositor(Session);
                }
            }
            break;
        }
        case WL_WM_DWM_EXITED:
        {
            if ((ULONG)wParam == Session->DwmGeneration && Session->DwmProcess != NULL)
            {
                StopDesktopCompositorWatch(Session);
                /* TODO: INFO_NEEDED: the Windows limit on repeated compositor restarts */
                if (Session->LogonState != STATE_LOGGED_OFF &&
                    Session->LogonState != STATE_LOGGED_OFF_SAS)
                {
                    SetTimer(hwndDlg, 2, 1000, NULL);
                }
            }
            return TRUE;
        }
        case WLX_WM_SAS:
        {
            DispatchSAS(Session, (DWORD)wParam);
            return TRUE;
        }
        case WL_WM_SETUP_DONE:
        {
            RegisterHotKeys(Session, hwndDlg);
            if (!StartRemoteConsole(Session))
                TRACE("WL: No remote console for this session\n");
            SwitchDesktop(Session->WinlogonDesktop);
            PostMessageW(hwndDlg, WLX_WM_SAS, WLX_SAS_TYPE_CTRL_ALT_DEL, 0);
            return TRUE;
        }
    }

    return DefWindowProc(hwndDlg, uMsg, wParam, lParam);
}

BOOL
InitializeSAS(
    IN OUT PWLSESSION Session)
{
    WNDCLASSEXW swc;
    BOOL ret = FALSE;

    if (!SwitchDesktop(Session->WinlogonDesktop))
    {
        ERR("WL: Failed to switch to winlogon desktop\n");
        goto cleanup;
    }

    /* Register SAS window class */
    swc.cbSize = sizeof(WNDCLASSEXW);
    swc.style = CS_SAVEBITS;
    swc.lpfnWndProc = SASWindowProc;
    swc.cbClsExtra = 0;
    swc.cbWndExtra = 0;
    swc.hInstance = hAppInstance;
    swc.hIcon = NULL;
    swc.hCursor = NULL;
    swc.hbrBackground = NULL;
    swc.lpszMenuName = NULL;
    swc.lpszClassName = WINLOGON_SAS_CLASS;
    swc.hIconSm = NULL;
    if (RegisterClassExW(&swc) == 0)
    {
        ERR("WL: Failed to register SAS window class\n");
        goto cleanup;
    }

    /* Create invisible SAS window */
    Session->SASWindow = CreateWindowExW(
        0,
        WINLOGON_SAS_CLASS,
        WINLOGON_SAS_TITLE,
        WS_POPUP,
        0, 0, 0, 0, 0, 0,
        hAppInstance, Session);
    if (!Session->SASWindow)
    {
        ERR("WL: Failed to create SAS window\n");
        goto cleanup;
    }

    /* Register SAS window to receive SAS notifications */
    if (!SetLogonNotifyWindow(Session->SASWindow))
    {
        ERR("WL: Failed to register SAS window\n");
        goto cleanup;
    }

    if (!SetDefaultLanguage(NULL))
        return FALSE;

    ret = TRUE;

cleanup:
    if (!ret)
        UninitializeSAS(Session);
    return ret;
}
