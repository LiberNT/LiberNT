/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that connecting to the console session fails when its user cannot be queried
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/services/rdpserver/broker.c"
#include <hostcheck.h>
#include <hostkernel32.h>

unsigned int HostChecks, HostCheckFailures;

#define CONSOLE_SESSION 1
#define REMOTE_SESSION 2
#define WINLOGON_ID(Session) (100 + (Session))
#define WINLOGON_PROCESS(Session) ((HANDLE)(ULONG_PTR)(0x1000 + (Session)))
#define WINLOGON_PIPE(Session) ((HANDLE)(ULONG_PTR)(0x2000 + (Session)))
#define SM_PORT ((HANDLE)(ULONG_PTR)0x3000)
#define SNAPSHOT ((HANDLE)(ULONG_PTR)0x4000)

static DWORD LastError, QueryError, Stopped, Attached, Ended, Waited, OpenHandles;
static BOOL ConsoleHasUser;

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI WTSGetActiveConsoleSessionId(void) { return CONSOLE_SESSION; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { HOST_CHECK(Section == &TableLock); }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { HOST_CHECK(Section == &TableLock); }

BOOL SessionStateUserSid(DWORD Session, BYTE *Sid)
{
    HOST_CHECK(Session == CONSOLE_SESSION);
    Sid[0] = 1;
    if (ConsoleHasUser)
        return TRUE;
    SetLastError(QueryError);
    return FALSE;
}

HANDLE WINAPI CreateToolhelp32Snapshot(DWORD Flags, DWORD ProcessId)
{
    HOST_CHECK(Flags == TH32CS_SNAPPROCESS && ProcessId == 0);
    OpenHandles++;
    return SNAPSHOT;
}

BOOL WINAPI Process32FirstW(HANDLE Snapshot, LPPROCESSENTRY32W Entry)
{
    HOST_CHECK(Snapshot == SNAPSHOT);
    Entry->th32ProcessID = WINLOGON_ID(REMOTE_SESSION);
    lstrcpyW(Entry->szExeFile, L"winlogon.exe");
    return TRUE;
}

BOOL WINAPI Process32NextW(HANDLE Snapshot, LPPROCESSENTRY32W Entry)
{
    HOST_CHECK(Snapshot == SNAPSHOT);
    if (Entry->th32ProcessID == WINLOGON_ID(CONSOLE_SESSION))
        return FALSE;
    Entry->th32ProcessID = WINLOGON_ID(CONSOLE_SESSION);
    return TRUE;
}

BOOL WINAPI ProcessIdToSessionId(DWORD ProcessId, DWORD *Session)
{
    *Session = ProcessId - WINLOGON_ID(0);
    return TRUE;
}

HANDLE WINAPI OpenProcess(DWORD Access, BOOL Inherit, DWORD ProcessId)
{
    (void)Access;
    HOST_CHECK(!Inherit);
    OpenHandles++;
    return WINLOGON_PROCESS(ProcessId - WINLOGON_ID(0));
}

BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token)
{
    HOST_CHECK(Access == TOKEN_QUERY);
    OpenHandles++;
    *Token = Process;
    return TRUE;
}

BOOL WINAPI GetTokenInformation(HANDLE Token, TOKEN_INFORMATION_CLASS Class, LPVOID Buffer, DWORD Size, PDWORD Length)
{
    (void)Token;
    HOST_CHECK(Class == TokenUser && Size >= sizeof(TOKEN_USER));
    ((TOKEN_USER *)Buffer)->User.Sid = Buffer;
    *Length = sizeof(TOKEN_USER);
    return TRUE;
}

BOOL WINAPI IsWellKnownSid(PSID Sid, WELL_KNOWN_SID_TYPE Type)
{
    (void)Sid;
    return Type == WinLocalSystemSid;
}

BOOL WINAPI QueryFullProcessImageNameW(HANDLE Process, DWORD Flags, LPWSTR Path, PDWORD Length)
{
    (void)Process;
    HOST_CHECK(Flags == 0);
    lstrcpyW(Path, L"C:\\Windows\\System32\\winlogon.exe");
    *Length = lstrlenW(Path);
    return TRUE;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    DWORD Session = Name[lstrlenW(Name) - 1] - L'0';

    (void)Security;
    (void)Template;
    HOST_CHECK(Access == (GENERIC_READ | GENERIC_WRITE) && Share == 0 && Disposition == OPEN_EXISTING);
    HOST_CHECK(Flags == (SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION));
    HOST_CHECK(Session == CONSOLE_SESSION || Session == REMOTE_SESSION);
    OpenHandles++;
    return WINLOGON_PIPE(Session);
}

BOOL WINAPI GetNamedPipeServerProcessId(HANDLE Pipe, PULONG ProcessId)
{
    *ProcessId = WINLOGON_ID((ULONG)((ULONG_PTR)Pipe - 0x2000));
    return TRUE;
}

BOOL WINAPI SetNamedPipeHandleState(HANDLE Pipe, LPDWORD Mode, LPDWORD Count, LPDWORD Timeout)
{
    (void)Pipe;
    HOST_CHECK(*Mode == PIPE_READMODE_MESSAGE && Count == NULL && Timeout == NULL);
    return TRUE;
}

BOOL WINAPI WriteFile(HANDLE File, LPCVOID Buffer, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    const REMOTE_CONSOLE_MESSAGE *Message = Buffer;

    HOST_CHECK(Size == sizeof(*Message) && Overlapped == NULL);
    if (Message->Code == REMOTE_CONSOLE_END)
    {
        HOST_CHECK(File == WINLOGON_PIPE(CONSOLE_SESSION) && Stopped == 0 && Attached == 0);
        Ended++;
    }
    else
    {
        HOST_CHECK(Message->Code == REMOTE_CONSOLE_ATTACH && File == WINLOGON_PIPE(REMOTE_SESSION) && Stopped == 1);
        Attached++;
    }
    *Written = Size;
    return TRUE;
}

BOOL WINAPI ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    (void)File;
    (void)Overlapped;
    ((REMOTE_CONSOLE_MESSAGE *)Buffer)->Status = ERROR_SUCCESS;
    *Read = Size;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    HOST_CHECK(Handle == WINLOGON_PROCESS(CONSOLE_SESSION) && Milliseconds == 15000);
    HOST_CHECK(Ended == 1 && Stopped == 0);
    Waited++;
    return WAIT_OBJECT_0;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle != NULL && OpenHandles != 0);
    OpenHandles--;
    return TRUE;
}

NTSTATUS NTAPI SmConnectToSm(PUNICODE_STRING Name, HANDLE Port, DWORD ImageType, PHANDLE SmPort)
{
    HOST_CHECK(Name == NULL && Port == NULL && ImageType == 0);
    OpenHandles++;
    *SmPort = SM_PORT;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SmStopCsr(HANDLE Port, ULONG Session)
{
    HOST_CHECK(Port == SM_PORT && Session == CONSOLE_SESSION && Waited == 1);
    Stopped++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    HOST_CHECK(Handle == SM_PORT);
    OpenHandles--;
    return STATUS_SUCCESS;
}

static void TestLog(const char *Format, ...) { (void)Format; }

static DWORD Connect(BOOL HasUser, DWORD Error)
{
    DWORD Status;

    ConsoleHasUser = HasUser;
    QueryError = Error;
    LastError = ERROR_SUCCESS;
    Stopped = Attached = Ended = Waited = 0;
    Status = ConnectSessionTo(REMOTE_SESSION, CONSOLE_SESSION);
    HOST_CHECK(OpenHandles == 0);
    return Status;
}

static void CheckDenied(BOOL HasUser, DWORD Error)
{
    HOST_CHECK(Connect(HasUser, Error) == ERROR_ACCESS_DENIED);
    HOST_CHECK(Ended == 0 && Waited == 0 && Stopped == 0 && Attached == 0);
}

int main(void)
{
    Log = TestLog;
    HOST_CHECK(Connect(FALSE, ERROR_NO_SUCH_LOGON_SESSION) == ERROR_SUCCESS);
    HOST_CHECK(Ended == 1 && Waited == 1 && Stopped == 1 && Attached == 1);

    CheckDenied(TRUE, ERROR_SUCCESS);
    CheckDenied(FALSE, ERROR_FILE_NOT_FOUND);
    CheckDenied(FALSE, ERROR_BAD_PIPE);
    CheckDenied(FALSE, ERROR_PIPE_BUSY);

    HOST_CHECK(ConnectSessionTo(CONSOLE_SESSION, CONSOLE_SESSION) == ERROR_NOT_SUPPORTED);
    HOST_CHECK(ConnectSessionTo(CONSOLE_SESSION, REMOTE_SESSION) == ERROR_NOT_SUPPORTED);
    HOST_CHECK(Ended == 0 && Stopped == 0 && Attached == 0);
    return HOST_CHECK_DONE();
}
