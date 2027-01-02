/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that is suspended while it writes changed pages back does not stop others from changing the file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/setypes.h>

#define FILE_BYTES    0x80000
#define PAGE_BYTES    0x1000
#define ROUNDS        60
#define FLUSH_CHANGED 3
#define SHARE_ALL     (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static HANDLE Writers[2];
static HANDLE File;
static WCHAR Path[MAX_PATH];
static PVOID Zeros;
static volatile LONG Stop;
static volatile LONG Flushes;
static volatile LONG Rounds;

static DWORD WINAPI
WriteBack(_In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    while (!Stop)
    {
        ULONG Command = FLUSH_CHANGED;

        if (NT_SUCCESS(NtSetSystemInformation(SystemMemoryListInformation, &Command, sizeof(Command))))
            InterlockedIncrement(&Flushes);
    }
    return 0;
}

static BOOL
SetEnd(_In_ DWORD Size)
{
    return SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File);
}

static BOOL
ChangePages(_In_ UCHAR Value)
{
    HANDLE Section = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, FILE_BYTES, NULL);
    PUCHAR View = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ULONG i;

    for (i = 0; View && i < FILE_BYTES; i += PAGE_BYTES)
        View[i] = Value;
    if (View)
        UnmapViewOfFile(View);
    if (Section)
        CloseHandle(Section);
    return View != NULL;
}

static BOOL
WriteUncached(VOID)
{
    HANDLE Direct = CreateFileW(Path, GENERIC_WRITE, SHARE_ALL, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
    DWORD Written = 0;

    if (Direct == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(Direct, Zeros, FILE_BYTES, &Written, NULL);
    CloseHandle(Direct);
    return Written == FILE_BYTES;
}

static DWORD WINAPI
ChangeFile(_In_ PVOID Context)
{
    DWORD Failures = 0;
    ULONG i, Delay;

    UNREFERENCED_PARAMETER(Context);
    for (i = 0; i < ROUNDS && !Stop; i++)
    {
        Failures += !SetEnd(FILE_BYTES);
        Failures += !ChangePages((UCHAR)(i + 1));
        for (Delay = (i * 37) % 400; Delay; Delay--)
            YieldProcessor();
        SuspendThread(Writers[0]);
        SuspendThread(Writers[1]);
        Failures += (i & 1) ? !SetEnd(PAGE_BYTES) : !WriteUncached();
        ResumeThread(Writers[0]);
        ResumeThread(Writers[1]);
        InterlockedIncrement(&Rounds);
    }
    return Failures;
}

/* The temporary folder may be on a memory disk, which does not write pages back as a disk does */
static BOOL
CreateFileOnDisk(VOID)
{
    WCHAR Root[] = L"C:\\";

    for (; Root[0] <= L'Z'; Root[0]++)
    {
        if (GetDriveTypeW(Root) != DRIVE_FIXED || !GetTempFileNameW(Root, L"spw", 0, Path))
            continue;
        File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
            return TRUE;
    }
    return FALSE;
}

START_TEST(SuspendedPageWriter)
{
    DWORD Failures = MAXDWORD, Wait;
    BOOLEAN Privilege = FALSE;
    LONG Last;
    HANDLE Changer;
    ULONG i;

    RtlAdjustPrivilege(SE_PROF_SINGLE_PROCESS_PRIVILEGE, TRUE, FALSE, &Privilege);
    Zeros = VirtualAlloc(NULL, FILE_BYTES, MEM_COMMIT, PAGE_READWRITE);
    if (!Zeros || !CreateFileOnDisk())
    {
        skip("No file to work with\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Writers); i++)
        Writers[i] = CreateThread(NULL, 0, WriteBack, NULL, 0, NULL);
    Changer = CreateThread(NULL, 0, ChangeFile, NULL, 0, NULL);
    do
    {
        Last = Rounds;
        Wait = WaitForSingleObject(Changer, 4000);
    } while (Wait == WAIT_TIMEOUT && Rounds != Last);
    ok(Wait == WAIT_OBJECT_0, "The change of the file waits for a suspended thread after %ld rounds\n", Rounds);

    Stop = TRUE;
    if (Wait != WAIT_OBJECT_0)
    {
        for (i = 0; i < ARRAYSIZE(Writers); i++)
            ResumeThread(Writers[i]);
    }
    ok_long(WaitForSingleObject(Changer, 4000), WAIT_OBJECT_0);
    ok_long(WaitForMultipleObjects(ARRAYSIZE(Writers), Writers, TRUE, 4000), WAIT_OBJECT_0);
    GetExitCodeThread(Changer, &Failures);
    ok_long(Failures, 0);
    ok(Flushes > 0, "No page was written back\n");

    CloseHandle(Changer);
    for (i = 0; i < ARRAYSIZE(Writers); i++)
        CloseHandle(Writers[i]);
    CloseHandle(File);
    DeleteFileW(Path);
    VirtualFree(Zeros, 0, MEM_RELEASE);
}
