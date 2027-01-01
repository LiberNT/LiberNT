/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a compressed member of help files whose sizes do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/wait.h>
#include <hostcrt.h>
#include "dll/win32/itss/chm_lib.c"
#undef EI
#include "dll/win32/itss/lzx.c"
#include <hostkernel32.h>
#include "modules/rostests/apitests/itss/HelpFile.h"
#include "modules/rostests/apitests/itss/HelpFileCases.h"

pid_t fork(void);
void _exit(int) __attribute__((noreturn));

static PUCHAR HostFile;
static ULONG HostFileSize;
static LONGLONG HostPosition;

HANDLE WINAPI
CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Attributes, HANDLE Template)
{
    HostPosition = 0;
    return HostFile;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }

BOOL WINAPI
DuplicateHandle(HANDLE From, HANDLE Handle, HANDLE To, LPHANDLE Result, DWORD Access, BOOL Inherit, DWORD Options)
{
    *Result = Handle;
    return TRUE;
}

BOOL WINAPI
SetFilePointerEx(HANDLE File, LARGE_INTEGER Distance, PLARGE_INTEGER Position, DWORD Method)
{
    LONGLONG Target = Distance.QuadPart + (Method == FILE_CURRENT ? HostPosition : 0);

    if (Target < 0)
        return FALSE;
    HostPosition = Target;
    if (Position)
        Position->QuadPart = Target;
    return TRUE;
}

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Length, LPDWORD Done, LPOVERLAPPED Overlapped)
{
    ULONGLONG Left = HostPosition < HostFileSize ? HostFileSize - HostPosition : 0;

    *Done = Length < Left ? Length : (DWORD)Left;
    memcpy(Buffer, HostFile + HostPosition, *Done);
    HostPosition += *Done;
    return TRUE;
}

BOOL WINAPI
InitializeCriticalSectionEx(LPCRITICAL_SECTION Section, DWORD Spin, DWORD Flags)
{
    static RTL_CRITICAL_SECTION_DEBUG Debug;

    Section->DebugInfo = &Debug;
    return TRUE;
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { Section->DebugInfo = NULL; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }

static int
RunCase(const HELP_FILE_CASE *Case)
{
    struct chmFile *File;
    struct chmUnitInfo Unit;
    PUCHAR Output;
    LONGLONG Read;
    ULONG i;
    int Failures = 0;

    HostFile = malloc(HELP_FILE_SIZE);
    HostFileSize = BuildHelpFile(HostFile, &Case->Options);
    File = chm_openW(L"a.chm");
    if (!File)
        return 1;
    if (chm_resolve_object(File, L"/a.txt", &Unit) != CHM_RESOLVE_SUCCESS)
        return 1;
    for (i = 0; i < 2; i++)
    {
        Output = calloc(1, Case->Request);
        Read = chm_retrieve_object(File, &Unit, Output, 0, Case->Request);
        if (Read != Case->Length)
        {
            printf("%s: read %u gave %lld bytes instead of %u\n", Case->Name, i, (long long)Read, Case->Length);
            Failures++;
        }
        if (!CheckContent(Case, Output, Read))
        {
            printf("%s: read %u gave other bytes\n", Case->Name, i);
            Failures++;
        }
        free(Output);
    }
    chm_close(File);
    free(HostFile);
    return Failures;
}

int
main(void)
{
    unsigned int i, Failures = 0;
    int Status;
    pid_t Child;

    for (i = 0; i < sizeof(HelpFileCases) / sizeof(HelpFileCases[0]); i++)
    {
        fflush(stdout);
        Child = fork();
        if (Child == 0)
        {
            Status = RunCase(&HelpFileCases[i]);
            fflush(stdout);
            _exit(Status);
        }
        waitpid(Child, &Status, 0);
        if (Status)
        {
            printf("%s: ended with 0x%x\n", HelpFileCases[i].Name, Status);
            Failures++;
        }
    }
    HOST_CHECK_MSG(i != 0 && !Failures, "%u of %u help files read wrong", Failures, i);
    return HOST_CHECK_DONE();
}
