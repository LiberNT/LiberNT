/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     "This PC" never waits for the server of a network drive
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/windows.storage/drivestate.c"
#include <hostcheck.h>
#include <setjmp.h>

#define THREAD ((HANDLE)(ULONG_PTR)0x30)
#define MODULE ((HMODULE)(ULONG_PTR)0x40)

static jmp_buf ThreadEnd;
static LPTHREAD_START_ROUTINE Routine[4];
static PVOID Argument[4];
static ULONG Threads, Handles, Modules, Notices, NoticeMask, Queries;
static BOOL InThread, NoThread, NoModule, NoTarget, Locked, Offline, NoSpace;
static UINT TypeOfDrive = DRIVE_REMOTE;
static ULONGLONG Now = 1000, FreeSpace = 40;
static PCWSTR DriveTarget = L"\\Device\\LanmanRedirector\;Z:0000000000012345\\nas\\data";

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Locked); Locked = FALSE; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Now; }
UINT WINAPI GetDriveTypeW(LPCWSTR Root) { return TypeOfDrive; }
BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Handle == THREAD); Handles--; return TRUE; }
BOOL WINAPI FreeLibrary(HMODULE Module) { HOST_CHECK(Module == MODULE); Modules--; return TRUE; }
VOID WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code) { HOST_CHECK(InThread); FreeLibrary(Module); longjmp(ThreadEnd, 1); }

BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    if (NoModule)
        return FALSE;
    if (!(Flags & GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT))
        Modules++;
    *Module = MODULE;
    return TRUE;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Context,
                           DWORD Flags, LPDWORD Id)
{
    HOST_CHECK(!Locked);
    if (NoThread)
        return NULL;
    HOST_CHECK(Threads < ARRAYSIZE(Routine));
    Routine[Threads] = Start;
    Argument[Threads++] = Context;
    Handles++;
    return THREAD;
}

DWORD WINAPI QueryDosDeviceW(LPCWSTR Device, LPWSTR Target, DWORD Chars)
{
    HOST_CHECK(Device[1] == L':' && Device[2] == 0);
    if (NoTarget || wcslen(DriveTarget) >= Chars)
        return 0;
    wcscpy(Target, DriveTarget);
    return (DWORD)wcslen(DriveTarget) + 2;
}

/* the server is asked here, which can take as long as it likes */
static VOID Ask(VOID)
{
    HOST_CHECK(!Locked);
    HOST_CHECK_MSG(InThread || TypeOfDrive != DRIVE_REMOTE, "the caller waits for the server");
    Queries++;
}

BOOL WINAPI GetVolumeInformationW(LPCWSTR Root, LPWSTR Label, DWORD LabelChars, LPDWORD Serial, LPDWORD Component,
                                  LPDWORD Flags, LPWSTR FileSystem, DWORD Chars)
{
    Ask();
    HOST_CHECK((Root[0] == L'Z' || Root[0] == L'C') && Root[1] == L':' && Root[2] == L'\\' && Root[3] == 0);
    if (Offline)
        return FALSE;
    wcscpy(FileSystem, L"NTFS");
    return TRUE;
}

BOOL WINAPI GetDiskFreeSpaceExW(LPCWSTR Root, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER AllFree)
{
    Ask();
    if (NoSpace)
        return FALSE;
    Free->QuadPart = FreeSpace;
    Total->QuadPart = 100;
    return TRUE;
}

VOID WINAPI SHChangeNotify(LONG Event, UINT Flags, LPCVOID First, LPCVOID Second)
{
    HOST_CHECK(!Locked && Event == SHCNE_FREESPACE && Flags == SHCNF_DWORD && Second == NULL);
    NoticeMask = PtrToUlong(First);
    Notices++;
}

static VOID Run(ULONG Index)
{
    InThread = TRUE;
    if (!setjmp(ThreadEnd))
        Routine[Index](Argument[Index]);
    InThread = FALSE;
    Threads--;
    if (Index < Threads)
    {
        Routine[Index] = Routine[Threads];
        Argument[Index] = Argument[Threads];
    }
}

static VOID Check(int Line, PCWSTR Drive, BOOL Known, ULONGLONG Free, ULONG ExpectedThreads)
{
    DRIVE_STATE State;
    BOOL Result;

    memset(&State, 0xCC, sizeof(State));
    Result = ShellGetDriveState(Drive, &State);
    HOST_CHECK_MSG(Result == Known && State.FreeBytes == Free && State.TotalBytes == (Free != 0 ? 100 : 0) &&
                   (State.FileSystem[0] != 0) == Known, "line %d: known %d, %u free of %u", Line, Result,
                   (unsigned)State.FreeBytes, (unsigned)State.TotalBytes);
    HOST_CHECK_MSG(Threads == ExpectedThreads, "line %d: %u questions", Line, (unsigned)Threads);
    HOST_CHECK(Handles == 0 && Modules == Threads && !Locked);
}

int main(void)
{
    /* one question at a time, and the answer is announced */
    Check(__LINE__, L"Z:\\", FALSE, 0, 1);
    Check(__LINE__, L"z:\\", FALSE, 0, 1);
    HOST_CHECK(Notices == 0 && Queries == 0);
    Run(0);
    HOST_CHECK(Notices == 1 && NoticeMask == 1UL << 25);
    Check(__LINE__, L"Z:\\", TRUE, 40, 0);

    /* an old answer is shown until there is a new one; the same answer is not announced again */
    Now += DRIVE_STATE_LIFETIME_MS - 1;
    Check(__LINE__, L"Z:\\", TRUE, 40, 0);
    Now++;
    Check(__LINE__, L"Z:\\", TRUE, 40, 1);
    Run(0);
    HOST_CHECK(Notices == 1);
    Now += DRIVE_STATE_LIFETIME_MS;
    Check(__LINE__, L"Z:\\", TRUE, 40, 1);
    FreeSpace = 30;
    Run(0);
    HOST_CHECK(Notices == 2);
    Check(__LINE__, L"Z:\\", TRUE, 30, 0);

    /* the server goes away: announced once, asked again each time, and announced when it is back */
    Now += DRIVE_STATE_LIFETIME_MS;
    Offline = TRUE;
    Check(__LINE__, L"Z:\\", TRUE, 30, 1);
    Run(0);
    HOST_CHECK(Notices == 3);
    Check(__LINE__, L"Z:\\", FALSE, 0, 1);
    Run(0);
    HOST_CHECK(Notices == 3);
    Offline = FALSE;
    Check(__LINE__, L"Z:\\", FALSE, 0, 1);
    Run(0);
    HOST_CHECK(Notices == 4);
    Check(__LINE__, L"Z:\\", TRUE, 30, 0);

    /* the letter leads to another share while the old one is still being asked */
    Now += DRIVE_STATE_LIFETIME_MS;
    Check(__LINE__, L"Z:\\", TRUE, 30, 1);
    DriveTarget = L"\\Device\\LanmanRedirector\;Z:0000000000012345\\nas\\other";
    Check(__LINE__, L"Z:\\", FALSE, 0, 2);
    FreeSpace = 20;
    Run(0);
    HOST_CHECK(Notices == 4);
    Check(__LINE__, L"Z:\\", FALSE, 0, 1);
    Run(0);
    HOST_CHECK(Notices == 5);
    Check(__LINE__, L"Z:\\", TRUE, 20, 0);

    /* no thread, no module and no letter: asked again the next time */
    Now += DRIVE_STATE_LIFETIME_MS;
    NoThread = TRUE;
    Check(__LINE__, L"Z:\\", TRUE, 20, 0);
    NoThread = FALSE;
    NoModule = TRUE;
    Check(__LINE__, L"Z:\\", TRUE, 20, 0);
    NoModule = FALSE;
    NoTarget = TRUE;
    Check(__LINE__, L"Z:\\", FALSE, 0, 0);
    NoTarget = FALSE;
    Check(__LINE__, L"Z:\\", TRUE, 20, 1);
    Run(0);

    /* a volume without a size still has a file system */
    Now += DRIVE_STATE_LIFETIME_MS;
    NoSpace = TRUE;
    Check(__LINE__, L"Z:\\", TRUE, 20, 1);
    Run(0);
    Check(__LINE__, L"Z:\\", TRUE, 0, 0);
    NoSpace = FALSE;

    /* a disk of this machine is asked at once */
    TypeOfDrive = DRIVE_FIXED;
    Check(__LINE__, L"C:\\", TRUE, 20, 0);
    Offline = TRUE;
    Check(__LINE__, L"C:\\", FALSE, 0, 0);
    Check(__LINE__, L"\\\\nas\\data", FALSE, 0, 0);
    return HOST_CHECK_DONE();
}
