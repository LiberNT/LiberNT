/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify COMP setup and cleanup without modifying a directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "modules/rostests/apitests/cmdutils/comp.c"
#include <hostapitest.h>
#include <hostkernel32.h>

#define STREAM ((HANDLE)(ULONG_PTR)1)
#define TEST_FILE ((HANDLE)(ULONG_PTR)2)

/* The path exists in both cases of a failed create. Only a successful create confers ownership. */
enum { None, Collision, BadCurrent, LongTemp, LongPath, Truncated, Setup };
static int Failure;
static unsigned Steps, FailingStep, Enters, Leaves, Deletes, Runs, Late;
static BOOL Failed;

/* A step prepares one file or folder of the fixture; nothing may be prepared or run once a step has failed */
static BOOL
Step(void)
{
    if (Failed)
        ++Late;
    if (++Steps == FailingStep)
        Failed = TRUE;
    return !Failed;
}

DWORD WINAPI
GetTempPathW(DWORD Size, LPWSTR Path)
{
    lstrcpyW(Path, L"T\\");
    return Failure == LongTemp ? Size : 2;
}

DWORD WINAPI
GetLongPathNameW(LPCWSTR Path, LPWSTR Long, DWORD Size)
{
    DWORD Index;

    if (Failure == Truncated)
    {
        for (Index = 0; Index < Size - 1; ++Index)
            Long[Index] = L'l';
        Long[Index] = 0;
        return Index;
    }
    lstrcpyW(Long, Path);
    return Failure == LongPath ? Size : 2;
}

DWORD WINAPI
GetCurrentDirectoryW(DWORD Size, LPWSTR Path)
{
    lstrcpyW(Path, Enters == Leaves || Failure == BadCurrent ? L"X" : Folder);
    return lstrlenW(Path);
}

BOOL WINAPI
SetCurrentDirectoryW(LPCWSTR Path)
{
    if (!lstrcmpW(Path, Folder))
        ++Enters;
    else
        ++Leaves;
    return TRUE;
}

BOOL WINAPI
CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    if (Path == Folder)
        return Failure != Collision;
    return Step();
}

BOOL WINAPI
RemoveDirectoryW(LPCWSTR Path)
{
    HOST_CHECK(Path == Folder);
    ++Deletes;
    return TRUE;
}

BOOL WINAPI
SetFileAttributesW(LPCWSTR Path, DWORD Attributes)
{
    return Attributes == FILE_ATTRIBUTE_NORMAL ? TRUE : Step();
}

UINT WINAPI GetTempFileNameW(LPCWSTR Path, LPCWSTR Prefix, UINT Unique, LPWSTR Name) { lstrcpyW(Name, L"stream"); return 1; }
UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Size) { lstrcpyW(Path, L"S:"); return 2; }
LANGID WINAPI GetUserDefaultUILanguage(void) { return MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT); }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
DWORD WINAPI GetLastError(void) { return ERROR_ACCESS_DENIED; }
UINT WINAPI GetACP(void) { return 1252; }
UINT WINAPI GetOEMCP(void) { return 437; }
HANDLE WINAPI FindFirstFileW(LPCWSTR Path, LPWIN32_FIND_DATAW Data) { return INVALID_HANDLE_VALUE; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Sharing, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    if (!lstrcmpW(Path, L"stream"))
        return STREAM;
    return Step() ? TEST_FILE : INVALID_HANDLE_VALUE;
}

BOOL WINAPI
WriteFile(HANDLE File, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(File == STREAM || File == TEST_FILE);
    *Written = Size;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI SetFilePointer(HANDLE File, LONG Distance, PLONG High, DWORD Origin) { return 0; }
BOOL WINAPI ReadFile(HANDLE File, LPVOID Text, DWORD Size, LPDWORD Length, LPOVERLAPPED Overlapped) { *Length = 0; return TRUE; }
BOOL WINAPI SetHandleInformation(HANDLE Handle, DWORD Mask, DWORD Flags) { return TRUE; }

BOOL WINAPI
CreatePipe(PHANDLE Read, PHANDLE Write, LPSECURITY_ATTRIBUTES Security, DWORD Size)
{
    *Read = *Write = STREAM;
    return TRUE;
}

/* No tool starts: every command fails its checks, and the fixture carries on with the next one */
BOOL WINAPI
CreateProcessW(LPCWSTR Name, LPWSTR Command, LPSECURITY_ATTRIBUTES ProcessSecurity, LPSECURITY_ATTRIBUTES ThreadSecurity,
               BOOL Inherit, DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Process)
{
    ++Runs;
    if (Failed)
        ++Late;
    return FALSE;
}

static void
Run(int Mode, unsigned Step)
{
    BOOL Owned = Mode == None || Mode == BadCurrent || Mode == Setup;

    Failure = Mode;
    FailingStep = Step;
    Steps = Enters = Leaves = Deletes = Runs = Late = 0;
    Failed = FALSE;
    winetest_failures = 0;
    func_comp();
    HOST_CHECK_MSG(Enters == Owned && Leaves == Owned && Deletes == Owned, "case %d, step %u: entered %u, left %u, deleted %u times",
                   Mode, Step, Enters, Leaves, Deletes);
    HOST_CHECK_MSG(!Late, "case %d, step %u: %u steps or commands after the failure", Mode, Step, Late);
    HOST_CHECK_MSG(Mode == None || winetest_failures, "case %d, step %u: no failure reported", Mode, Step);
}

int
main(void)
{
    unsigned Index, AllSteps, AllRuns;
    int Mode;

    Run(None, 0);
    AllSteps = Steps;
    AllRuns = Runs;
    HOST_CHECK(AllSteps > 6 && AllRuns > 9);
    for (Mode = Collision; Mode < Setup; ++Mode)
    {
        Run(Mode, 0);
        HOST_CHECK(!Steps && !Runs);
    }
    for (Index = 1; Index <= AllSteps; ++Index)
    {
        Run(Setup, Index);
        HOST_CHECK(Steps == Index && Runs < AllRuns);
    }
    return HOST_CHECK_DONE();
}
