/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The launcher's settings file and PowerShell 7 process when the launcher is interrupted or ended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define wmain LauncherMain
#include "base/applications/cmdutils/powershell/powershell.c"
#include "base/applications/cmdutils/powershell/pscmdline.c"
#include "base/applications/cmdutils/powershell/pssettings.c"

#define SETTINGS_FILE ((HANDLE)0x10)
#define JOB ((HANDLE)0x20)
#define PWSH_PROCESS ((HANDLE)0x30)
#define PWSH_THREAD ((HANDLE)0x40)

static unsigned Checks, Failures;

#define CHECK(Condition, Text) \
    do \
    { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            printf("%s:%d: %s: %s\n", __FILE__, __LINE__, Case, Text); \
        } \
    } while (0)

static const char *Case;
static PHANDLER_ROUTINE Handler;
static BOOLEAN FileExists, Created, JobExists, LockHeld, CloseWaits;
static BOOLEAN CloseOnCreate, CloseOnWait, BreakOnWait, FailJob, FailJobStart;
static ULONG Starts, JobStarts;
static DWORD JobLimits;
static HANDLE *JobList;
static jmp_buf Ended;

static void
Interrupt(DWORD Type)
{
    if (!Handler || !Handler(Type))
        longjmp(Ended, 1);
}

BOOL WINAPI SetConsoleCtrlHandler(PHANDLER_ROUTINE Routine, BOOL Add)
{
    CHECK(Add && Routine, "the handler was removed");
    Handler = Routine;
    return TRUE;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    CHECK(!LockHeld, "the lock was taken while held");
    LockHeld = TRUE;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    CHECK(LockHeld, "the lock was released while free");
    LockHeld = FALSE;
    if (CloseWaits)
    {
        CloseWaits = FALSE;
        Interrupt(CTRL_CLOSE_EVENT);
    }
}

BOOL ConStreamInit(PCON_STREAM Stream, HANDLE Handle, CON_STREAM_MODE Mode, UINT CodePage)
{
    return TRUE;
}

INT ConResPuts(PCON_STREAM Stream, UINT Id)
{
    CHECK(FALSE, "a message was printed");
    return 0;
}

INT ConResPrintf(PCON_STREAM Stream, UINT Id, ...)
{
    CHECK(FALSE, "a message was printed");
    return 0;
}

LPWSTR WINAPI GetCommandLineW(VOID)
{
    return L"powershell.exe -Command x";
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    return malloc(Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    free(Memory);
    return TRUE;
}

HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    return NULL;
}

DWORD WINAPI GetLastError(VOID)
{
    return ERROR_ACCESS_DENIED;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    return ERROR_ACCESS_DENIED;
}

LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    static const WCHAR Pwsh[] = L"C:\\p\\pwsh.exe";

    if (!SubKey || !wcsstr(SubKey, L"App Paths"))
        return ERROR_FILE_NOT_FOUND;
    memcpy(Data, Pwsh, sizeof(Pwsh));
    return ERROR_SUCCESS;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    return FILE_ATTRIBUTE_ARCHIVE;
}

BOOL WINAPI SetFileAttributesW(LPCWSTR Path, DWORD Attributes)
{
    return TRUE;
}

DWORD WINAPI GetTempPathW(DWORD Length, LPWSTR Path)
{
    wcscpy(Path, L"C:\\t\\");
    return 5;
}

DWORD WINAPI GetCurrentProcessId(VOID)
{
    return 4;
}

DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Value, DWORD Size)
{
    return 0;
}

HANDLE WINAPI CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attributes, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    if (Disposition != CREATE_NEW)
        return INVALID_HANDLE_VALUE;
    CHECK(Handler != NULL, "the settings file was created before the launcher handles Ctrl+C");
    CHECK(!FileExists, "a second settings file was created");
    FileExists = Created = TRUE;
    return SETTINGS_FILE;
}

BOOL WINAPI WriteFile(HANDLE File, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    CHECK(File == SETTINGS_FILE, "wrong file");
    *Written = Size;
    if (CloseOnCreate)
    {
        if (LockHeld)
            CloseWaits = TRUE;
        else
            Interrupt(CTRL_CLOSE_EVENT);
    }
    return TRUE;
}

BOOL WINAPI DeleteFileW(LPCWSTR Path)
{
    CHECK(FileExists, "a file that does not exist was deleted");
    FileExists = FALSE;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    CHECK(Handle != JOB || Starts == 0, "the job was closed while the launcher runs");
    return TRUE;
}

HANDLE WINAPI CreateJobObjectW(LPSECURITY_ATTRIBUTES Attributes, LPCWSTR Name)
{
    if (FailJob)
        return NULL;
    JobExists = TRUE;
    return JOB;
}

BOOL WINAPI SetInformationJobObject(HANDLE Job, JOBOBJECTINFOCLASS Class, LPVOID Information, DWORD Length)
{
    CHECK(Job == JOB && Class == JobObjectExtendedLimitInformation, "wrong job information");
    JobLimits = ((JOBOBJECT_EXTENDED_LIMIT_INFORMATION *)Information)->BasicLimitInformation.LimitFlags;
    return TRUE;
}

BOOL WINAPI InitializeProcThreadAttributeList(LPPROC_THREAD_ATTRIBUTE_LIST List, DWORD Count, DWORD Flags, PSIZE_T Size)
{
    *Size = 64;
    return List != NULL;
}

BOOL WINAPI UpdateProcThreadAttribute(LPPROC_THREAD_ATTRIBUTE_LIST List, DWORD Flags, DWORD_PTR Attribute, PVOID Value,
                                      SIZE_T Size, PVOID Previous, PSIZE_T ReturnSize)
{
    if (Attribute == PROC_THREAD_ATTRIBUTE_JOB_LIST && Size == sizeof(HANDLE))
        JobList = Value;
    return TRUE;
}

VOID WINAPI DeleteProcThreadAttributeList(LPPROC_THREAD_ATTRIBUTE_LIST List)
{
}

VOID WINAPI GetStartupInfoW(LPSTARTUPINFOW StartupInfo)
{
    memset(StartupInfo, 0, sizeof(*StartupInfo));
    StartupInfo->cb = sizeof(*StartupInfo);
}

HANDLE WINAPI GetStdHandle(DWORD Which)
{
    return NULL;
}

BOOL WINAPI CreateProcessW(LPCWSTR Program, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessAttributes,
                           LPSECURITY_ATTRIBUTES ThreadAttributes, BOOL Inherit, DWORD Flags, LPVOID Environment,
                           LPCWSTR Folder, LPSTARTUPINFOW StartupInfo, LPPROCESS_INFORMATION ProcessInformation)
{
    BOOLEAN InJob = (Flags & EXTENDED_STARTUPINFO_PRESENT) && JobList && *JobList == JOB;

    CHECK(FileExists, "PowerShell started without its settings file");
    if (InJob && FailJobStart)
        return FALSE;
    CHECK(InJob == (JobExists && !FailJobStart), "PowerShell is not in the launcher's job");
    CHECK(!InJob || JobLimits == (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK),
          "the job does not end PowerShell alone");
    Starts++;
    JobStarts += InJob;
    ProcessInformation->hProcess = PWSH_PROCESS;
    ProcessInformation->hThread = PWSH_THREAD;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    CHECK(Handle == PWSH_PROCESS && Timeout == INFINITE, "wrong wait");
    if (BreakOnWait)
    {
        Interrupt(CTRL_C_EVENT);
        CHECK(FileExists, "Ctrl+C took the settings file from PowerShell");
        CHECK(!JobStarts || (JobLimits & JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE), "Ctrl+C released PowerShell");
    }
    if (CloseOnWait)
        Interrupt(CTRL_CLOSE_EVENT);
    return WAIT_OBJECT_0;
}

BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD ExitCode)
{
    *ExitCode = 7;
    return TRUE;
}

static void
Run(const char *Name, BOOLEAN *First, BOOLEAN *Second)
{
    int Status = 0, Result;
    pid_t Child;

    fflush(stdout);
    Child = fork();
    if (Child)
    {
        Checks++;
        if (Child < 0 || waitpid(Child, &Status, 0) != Child || !WIFEXITED(Status) || WEXITSTATUS(Status))
        {
            Failures++;
            printf("%s: ended with status %x\n", Name, (unsigned)Status);
        }
        return;
    }

    Case = Name;
    if (First)
        *First = TRUE;
    if (Second)
        *Second = TRUE;
    if (!setjmp(Ended))
    {
        Result = LauncherMain();
        CHECK(Result == 7, "wrong exit code");
        CHECK(Starts == 1, "PowerShell did not run once");
        CHECK(!CloseOnCreate && !CloseOnWait, "the launcher went on after its console closed");
        CHECK(FailJob || FailJobStart || JobStarts == 1, "PowerShell outlives a launcher that is ended");
    }
    else
    {
        CHECK(CloseOnCreate || CloseOnWait, "the launcher ended early");
        CHECK(!JobStarts || JobLimits == JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK,
              "PowerShell cannot finish when the console closes");
    }
    CHECK(Created, "no settings file was created");
    CHECK(!FileExists, "the settings file was left behind");
    fflush(stdout);
    _exit(Failures != 0);
}

int
main(void)
{
    Run("normal run", NULL, NULL);
    Run("Ctrl+C while PowerShell runs", &BreakOnWait, NULL);
    Run("console closed while PowerShell runs", &CloseOnWait, NULL);
    Run("console closed while the settings file is written", &CloseOnCreate, NULL);
    Run("no job", &FailJob, NULL);
    Run("PowerShell refused in a job", &FailJobStart, NULL);
    Run("console closed without a job", &FailJob, &CloseOnWait);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
