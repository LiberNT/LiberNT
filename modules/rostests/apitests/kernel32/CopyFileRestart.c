/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a restartable CopyFileEx to or from a share continues an interrupted copy
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define CHUNK 0x10000
#define FILE_SIZE (8 * 1024 * 1024 + 123)
#define HALF (4 * 1024 * 1024)
#define MARK (1024 * 1024 + 77)
#define SAVED_SIZE 56
#define SHARE_VARIABLE L"COPYFILE_RESTART_SHARE"

typedef enum _COPY_ACTION
{
    CopyAll,
    CopyStop,
    CopyCancel,
    CopySetCancel,
    CopyLockSource
} COPY_ACTION;

typedef struct _COPY_RUN
{
    COPY_ACTION Action;
    LONGLONG ActAt;
    DWORD LockOffset;
    DWORD LockSize;
    PCWSTR Source;
    HANDLE Locker;
    BOOL Cancel;
    BOOL Copied;
    DWORD Error;
    ULONG Calls;
    ULONG WrongCalls;
    LONGLONG First;
    LONGLONG FirstStream;
    LONGLONG Second;
    LONGLONG Last;
} COPY_RUN, *PCOPY_RUN;

static const FILETIME SourceTime = { 0x11111100, 0x01D90000 };
static PUCHAR Bytes, Room;

static
DWORD
CALLBACK
RestartProgress(
    LARGE_INTEGER TotalFileSize,
    LARGE_INTEGER TotalBytesTransferred,
    LARGE_INTEGER StreamSize,
    LARGE_INTEGER StreamBytesTransferred,
    DWORD StreamNumber,
    DWORD CallbackReason,
    HANDLE SourceFile,
    HANDLE DestinationFile,
    LPVOID Data)
{
    PCOPY_RUN Run = Data;

    if (Run->Calls == 0)
    {
        Run->First = TotalBytesTransferred.QuadPart;
        Run->FirstStream = StreamBytesTransferred.QuadPart;
    }
    else if (Run->Calls == 1)
    {
        Run->Second = TotalBytesTransferred.QuadPart;
    }
    if (StreamNumber != 1 ||
        StreamSize.QuadPart != TotalFileSize.QuadPart ||
        CallbackReason != (Run->Calls == 0 ? CALLBACK_STREAM_SWITCH : CALLBACK_CHUNK_FINISHED) ||
        (Run->Calls != 0 && StreamBytesTransferred.QuadPart != TotalBytesTransferred.QuadPart))
    {
        Run->WrongCalls++;
    }
    Run->Last = TotalBytesTransferred.QuadPart;
    Run->Calls++;

    if (Run->Action == CopyAll || TotalBytesTransferred.QuadPart < Run->ActAt)
        return PROGRESS_CONTINUE;
    switch (Run->Action)
    {
        case CopyStop:
            return PROGRESS_STOP;
        case CopyCancel:
            return PROGRESS_CANCEL;
        case CopySetCancel:
            Run->Cancel = TRUE;
            break;
        case CopyLockSource:
            if (Run->Locker == NULL)
            {
                Run->Locker = CreateFileW(Run->Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                          NULL, OPEN_EXISTING, 0, NULL);
                ok(LockFile(Run->Locker, Run->LockOffset, 0, Run->LockSize, 0), "Locking the source failed: %lu\n", GetLastError());
            }
            break;
        default:
            break;
    }
    return PROGRESS_CONTINUE;
}

static
VOID
RunCopy(
    PCOPY_RUN Run,
    PCWSTR Source,
    PCWSTR Destination,
    DWORD Flags,
    COPY_ACTION Action,
    LONGLONG ActAt,
    DWORD LockOffset,
    DWORD LockSize)
{
    ZeroMemory(Run, sizeof(*Run));
    Run->Action = Action;
    Run->ActAt = ActAt;
    Run->LockOffset = LockOffset;
    Run->LockSize = LockSize;
    Run->Source = Source;
    SetLastError(0xdeadbeef);
    Run->Copied = CopyFileExW(Source, Destination, RestartProgress, Run, &Run->Cancel, Flags);
    Run->Error = GetLastError();
    if (Run->Locker != NULL)
        CloseHandle(Run->Locker);
}

static
BOOL
MakeSource(
    PCWSTR Path,
    ULONG Size)
{
    HANDLE File;
    DWORD Done;
    BOOL Made;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Made = WriteFile(File, Bytes, Size, &Done, NULL) && Done == Size && SetFileTime(File, &SourceTime, NULL, &SourceTime);
    CloseHandle(File);
    return Made;
}

static
BOOL
PatchFile(
    PCWSTR Path,
    DWORD Offset,
    UCHAR Value)
{
    HANDLE File;
    DWORD Done;
    BOOL Patched;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Patched = SetFilePointer(File, Offset, NULL, FILE_BEGIN) == Offset && WriteFile(File, &Value, 1, &Done, NULL) && Done == 1;
    CloseHandle(File);
    return Patched;
}

static
ULONG
LoadFile(
    PCWSTR Path)
{
    HANDLE File;
    DWORD Done = 0;

    ZeroMemory(Room, FILE_SIZE + 1);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 0;
    if (!ReadFile(File, Room, FILE_SIZE + 1, &Done, NULL))
        Done = 0;
    CloseHandle(File);
    return Done;
}

static
VOID
CheckFinished(
    PCWSTR Path,
    ULONG Size,
    BOOL Marked)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    ULONG Loaded, i;

    Loaded = LoadFile(Path);
    ok(Loaded == Size, "The copy is %lu bytes\n", Loaded);
    if (Size > MARK)
    {
        ok(Room[MARK] == (Marked ? 0 : Bytes[MARK]), "The copy %s\n", Room[MARK] ? "started over" : "continued");
        Room[MARK] = Bytes[MARK];
    }
    for (i = 0; i < Size && Room[i] == Bytes[i]; i++)
        ;
    ok(i == Size, "The copy differs at byte %lu\n", i);
    ok(GetFileAttributesExW(Path, GetFileExInfoStandard, &Data), "GetFileAttributesExW failed: %lu\n", GetLastError());
    ok(Data.ftLastWriteTime.dwHighDateTime >= SourceTime.dwHighDateTime &&
       Data.ftLastWriteTime.dwHighDateTime <= SourceTime.dwHighDateTime + 1, "The copy has another time\n");
}

static
VOID
Interrupt(
    PCWSTR Source,
    PCWSTR Destination,
    DWORD Flags)
{
    COPY_RUN Run;

    DeleteFileW(Destination);
    ok(MakeSource(Source, FILE_SIZE), "Writing the source failed: %lu\n", GetLastError());
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | Flags, CopyStop, HALF, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_REQUEST_ABORTED, "Stopped: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(PatchFile(Destination, MARK, 0), "Marking the unfinished copy failed: %lu\n", GetLastError());
}

static
VOID
CheckSaved(
    PCWSTR Destination)
{
    ULONGLONG Saved[SAVED_SIZE / sizeof(ULONGLONG)];
    PUSHORT Words = (PUSHORT)Saved;
    ULONG Loaded, Sum = 0, i;

    Loaded = LoadFile(Destination);
    ok(Loaded == FILE_SIZE, "The unfinished copy is %lu bytes\n", Loaded);
    CopyMemory(Saved, Room, sizeof(Saved));
    ok(Saved[0] == 0x00387A9B, "Saved signature %I64x\n", Saved[0]);
    ok(Saved[2] == (((ULONGLONG)SourceTime.dwHighDateTime << 32) | SourceTime.dwLowDateTime), "Saved time %I64x\n", Saved[2]);
    ok(Saved[3] == FILE_SIZE, "Saved size %I64u\n", Saved[3]);
    ok(Saved[4] == FILE_SIZE, "Saved total %I64u\n", Saved[4]);
    ok(Saved[5] == HALF, "Saved position %I64u\n", Saved[5]);
    for (i = 0; i < 26; i++)
        Sum += Words[i];
    while (Sum >> 16)
        Sum = (Sum & 0xFFFF) + (Sum >> 16);
    ok(Saved[6] >> 32 == Sum, "Saved sum %I64x, not %lx\n", Saved[6] >> 32, Sum);
    ok(memcmp(Room + SAVED_SIZE, Bytes + SAVED_SIZE, MARK - SAVED_SIZE) == 0, "Wrong bytes before the mark\n");
    ok(memcmp(Room + MARK + 1, Bytes + MARK + 1, HALF - MARK - 1) == 0, "Wrong bytes after the mark\n");
}

static
VOID
TestContinue(
    PCWSTR Source,
    PCWSTR Destination)
{
    COPY_RUN Run;

    Interrupt(Source, Destination, 0);
    CheckSaved(Destination);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied, "Continuing failed: %lu\n", Run.Error);
    ok(Run.First == HALF && Run.FirstStream == 0, "First call at %I64d, stream %I64d\n", Run.First, Run.FirstStream);
    ok(Run.Second == HALF + CHUNK, "Second call at %I64d\n", Run.Second);
    ok(Run.Last == FILE_SIZE, "Last call at %I64d\n", Run.Last);
    ok(Run.Calls == 66 && Run.WrongCalls == 0, "%lu calls, %lu wrong\n", Run.Calls, Run.WrongCalls);
    CheckFinished(Destination, FILE_SIZE, TRUE);

    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.First == 0, "Over a finished copy: copied %d, error %lu, from %I64d\n", Run.Copied, Run.Error, Run.First);
    CheckFinished(Destination, FILE_SIZE, FALSE);

    Interrupt(Source, Destination, COPY_FILE_FAIL_IF_EXISTS);
    RunCopy(&Run, Source, Destination, COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_FILE_EXISTS, "Existing: copied %d, error %lu\n", Run.Copied, Run.Error);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.First == HALF, "Existing: copied %d, error %lu, from %I64d\n", Run.Copied, Run.Error, Run.First);
    CheckFinished(Destination, FILE_SIZE, TRUE);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_ALREADY_EXISTS, "Finished: copied %d, error %lu\n", Run.Copied, Run.Error);
}

static
VOID
TestStartOver(
    PCWSTR Source,
    PCWSTR Destination)
{
    FILETIME Other = SourceTime;
    COPY_RUN Run;
    HANDLE File;
    ULONG i;

    Other.dwHighDateTime++;
    for (i = 0; i < 4; i++)
    {
        winetest_push_context("change %lu", i);
        Interrupt(Source, Destination, 0);
        if (i < 2)
        {
            File = CreateFileW(Source, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
            ok(SetFileTime(File, i == 0 ? &Other : NULL, NULL, i == 1 ? &Other : NULL), "SetFileTime failed: %lu\n", GetLastError());
            CloseHandle(File);
        }
        else if (i == 2)
        {
            ok(PatchFile(Destination, 52, 0), "Damaging the saved data failed: %lu\n", GetLastError());
        }
        RunCopy(&Run, Source, Destination, i == 3 ? 0 : COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
        ok(Run.Copied && Run.First == 0, "copied %d, error %lu, from %I64d\n", Run.Copied, Run.Error, Run.First);
        CheckFinished(Destination, FILE_SIZE, FALSE);
        winetest_pop_context();
    }
}

static
VOID
TestInterruptions(
    PCWSTR Source,
    PCWSTR Destination)
{
    COPY_RUN Run;

    ok(MakeSource(Source, FILE_SIZE), "Writing the source failed: %lu\n", GetLastError());
    DeleteFileW(Destination);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyCancel, HALF, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_REQUEST_ABORTED, "Canceled: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(GetFileAttributesW(Destination) == INVALID_FILE_ATTRIBUTES, "The canceled copy is left\n");
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopySetCancel, HALF, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_REQUEST_ABORTED, "Flag set: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(GetFileAttributesW(Destination) == INVALID_FILE_ATTRIBUTES, "The canceled copy is left\n");

    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyLockSource, HALF, 5 * 1024 * 1024, CHUNK);
    ok(!Run.Copied && Run.Error == ERROR_LOCK_VIOLATION, "Locked: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(PatchFile(Destination, MARK, 0), "Marking the unfinished copy failed: %lu\n", GetLastError());
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.First == 5 * 1024 * 1024, "copied %d, error %lu, from %I64d\n", Run.Copied, Run.Error, Run.First);
    CheckFinished(Destination, FILE_SIZE, TRUE);

    DeleteFileW(Destination);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyLockSource, HALF, 0, SAVED_SIZE);
    ok(!Run.Copied && Run.Error == ERROR_LOCK_VIOLATION, "Start locked: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(GetFileAttributesW(Destination) == INVALID_FILE_ATTRIBUTES, "The copy without its first bytes is left\n");

    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyLockSource, 0, 2 * CHUNK, CHUNK);
    ok(!Run.Copied && Run.Error == ERROR_LOCK_VIOLATION, "Early lock: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(LoadFile(Destination) == FILE_SIZE, "The copy without a saved position is gone\n");

    DeleteFileW(Destination);
    ok(MakeSource(Source, 8 * CHUNK - 1), "Writing the source failed: %lu\n", GetLastError());
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.Calls == 2, "Small: copied %d, error %lu, %lu calls\n", Run.Copied, Run.Error, Run.Calls);
    CheckFinished(Destination, 8 * CHUNK - 1, FALSE);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_FILE_EXISTS, "Small and existing: copied %d, error %lu\n", Run.Copied, Run.Error);
    ok(MakeSource(Source, 8 * CHUNK), "Writing the source failed: %lu\n", GetLastError());
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.Calls == 9, "Large enough: copied %d, error %lu, %lu calls\n", Run.Copied, Run.Error, Run.Calls);
    CheckFinished(Destination, 8 * CHUNK, FALSE);
}

static
VOID
TestLocal(
    PCWSTR Source,
    PCWSTR Destination)
{
    COPY_RUN Run;

    ok(MakeSource(Source, FILE_SIZE), "Writing the source failed: %lu\n", GetLastError());
    DeleteFileW(Destination);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied && Run.Calls == 10 && Run.WrongCalls == 0, "Local: copied %d, error %lu, %lu calls, %lu wrong\n",
       Run.Copied, Run.Error, Run.Calls, Run.WrongCalls);
    CheckFinished(Destination, FILE_SIZE, FALSE);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_ALREADY_EXISTS, "Local and existing: copied %d, error %lu\n", Run.Copied, Run.Error);

    DeleteFileW(Destination);
    ok(MakeSource(Source, 8 * CHUNK - 1), "Writing the source failed: %lu\n", GetLastError());
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE, CopyAll, 0, 0, 0);
    ok(Run.Copied, "Local and small: error %lu\n", Run.Error);
    RunCopy(&Run, Source, Destination, COPY_FILE_RESTARTABLE | COPY_FILE_FAIL_IF_EXISTS, CopyAll, 0, 0, 0);
    ok(!Run.Copied && Run.Error == ERROR_FILE_EXISTS, "Local, small and existing: copied %d, error %lu\n", Run.Copied, Run.Error);
}

START_TEST(CopyFileRestart)
{
    WCHAR Directory[MAX_PATH], Share[MAX_PATH], Local[MAX_PATH], Local2[MAX_PATH], Remote[MAX_PATH];
    DWORD Length;
    ULONG i;

    Bytes = HeapAlloc(GetProcessHeap(), 0, FILE_SIZE + 1);
    Room = HeapAlloc(GetProcessHeap(), 0, FILE_SIZE + 1);
    ok(Bytes != NULL && Room != NULL, "HeapAlloc failed\n");
    if (!Bytes || !Room)
        return;
    for (i = 0; i < FILE_SIZE; i++)
        Bytes[i] = (UCHAR)(1 + (i * 7 + (i >> 9) * 13) % 251);

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    Length = GetEnvironmentVariableW(SHARE_VARIABLE, Share, ARRAYSIZE(Share));
    if (Length == 0 || Length >= ARRAYSIZE(Share))
        StringCchPrintfW(Share, ARRAYSIZE(Share), L"\\\\localhost\\%lc$%ls", Directory[0], Directory + 2);
    StringCchPrintfW(Local, ARRAYSIZE(Local), L"%scopyrestart_local.dat", Directory);
    StringCchPrintfW(Local2, ARRAYSIZE(Local2), L"%scopyrestart_local2.dat", Directory);
    StringCchPrintfW(Remote, ARRAYSIZE(Remote), L"%scopyrestart_remote.dat", Share);

    TestLocal(Local, Local2);
    if (!MakeSource(Remote, 1))
    {
        skip("No share at %ls: error %lu\n", Share, GetLastError());
    }
    else
    {
        winetest_push_context("to the share");
        TestContinue(Local, Remote);
        TestStartOver(Local, Remote);
        TestInterruptions(Local, Remote);
        winetest_pop_context();
        winetest_push_context("from the share");
        TestContinue(Remote, Local);
        TestStartOver(Remote, Local);
        TestInterruptions(Remote, Local);
        winetest_pop_context();
        DeleteFileW(Remote);
    }
    DeleteFileW(Local);
    DeleteFileW(Local2);
    HeapFree(GetProcessHeap(), 0, Room);
    HeapFree(GetProcessHeap(), 0, Bytes);
}
