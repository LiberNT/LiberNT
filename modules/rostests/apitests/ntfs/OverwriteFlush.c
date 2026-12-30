/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an overwriting open empties a file while its cached data is being flushed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define OVERWRITE_ROUNDS 2000
#define OVERWRITE_DATA "@call echo.bat bar\r\n"
#define FLUSHER_WAIT_MS 10000

static WCHAR VolumeRoot[] = L"?:\\";

typedef struct _FLUSHER
{
    HANDLE File;
    volatile LONG Stop;
    volatile LONG Flushes;
} FLUSHER, *PFLUSHER;

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR System[MAX_PATH];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }

    if (GetSystemDirectoryW(System, ARRAYSIZE(System)) == 0)
        return FALSE;
    VolumeRoot[0] = System[0];
    return GetVolumeInformationW(VolumeRoot, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) &&
           !wcscmp(FileSystem, L"NTFS");
}

static
DWORD
WINAPI
FlusherThread(
    _In_ PVOID Parameter)
{
    PFLUSHER Flusher = Parameter;

    while (!InterlockedCompareExchange(&Flusher->Stop, 0, 0))
    {
        if (FlushFileBuffers(Flusher->File))
            InterlockedIncrement(&Flusher->Flushes);
    }
    return 0;
}

static
LONGLONG
PointerAtEnd(
    _In_ HANDLE File)
{
    LARGE_INTEGER Zero;
    LARGE_INTEGER Position;

    Zero.QuadPart = 0;
    if (!SetFilePointerEx(File, Zero, &Position, FILE_END))
        return -1;
    return Position.QuadPart;
}

START_TEST(OverwriteFlush)
{
    const DWORD Share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    WCHAR Path[MAX_PATH];
    FLUSHER Flusher;
    HANDLE Thread;
    HANDLE File;
    LONGLONG End;
    LONGLONG FirstEnd = 0;
    ULONG FirstRound = 0;
    ULONG Stale = 0;
    ULONG Round;
    DWORD Done;

    if (!FindTestVolume())
    {
        skip("No NTFS volume\n");
        return;
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%sOverwriteFlush.tmp", VolumeRoot);

    File = CreateFileW(Path, GENERIC_WRITE, Share, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);

    Flusher.Stop = 0;
    Flusher.Flushes = 0;
    Flusher.File = CreateFileW(Path, GENERIC_WRITE, Share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Flusher.File != INVALID_HANDLE_VALUE, "flusher open failed: %lu\n", GetLastError());
    if (Flusher.File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return;
    }
    Thread = CreateThread(NULL, 0, FlusherThread, &Flusher, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());

    for (Round = 0; Thread && Round < OVERWRITE_ROUNDS; Round++)
    {
        File = CreateFileW(Path, GENERIC_WRITE, Share, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
        {
            ok(FALSE, "overwrite %lu failed: %lu\n", Round, GetLastError());
            break;
        }
        End = PointerAtEnd(File);
        if (End != 0)
        {
            if (!Stale)
            {
                FirstRound = Round;
                FirstEnd = End;
            }
            Stale++;
        }
        Done = 0;
        if (!WriteFile(File, OVERWRITE_DATA, sizeof(OVERWRITE_DATA) - 1, &Done, NULL) ||
            Done != sizeof(OVERWRITE_DATA) - 1)
        {
            ok(FALSE, "write %lu failed: %lu\n", Round, GetLastError());
            CloseHandle(File);
            break;
        }
        CloseHandle(File);
    }

    if (Thread)
    {
        InterlockedExchange(&Flusher.Stop, 1);
        ok(WaitForSingleObject(Thread, FLUSHER_WAIT_MS) == WAIT_OBJECT_0, "flusher did not end\n");
        CloseHandle(Thread);
        ok(Flusher.Flushes != 0, "no flush ran\n");
    }
    ok(Stale == 0, "%lu of %lu overwrites kept old data, first in round %lu with %I64d bytes\n",
       Stale, Round, FirstRound, FirstEnd);
    trace("%lu flushes during %lu overwrites\n", Flusher.Flushes, Round);

    CloseHandle(Flusher.File);
    ok(DeleteFileW(Path), "delete failed: %lu\n", GetLastError());
}
