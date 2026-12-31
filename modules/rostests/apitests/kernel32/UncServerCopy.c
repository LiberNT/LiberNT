/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies within a file server, which it makes without sending the data
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>
#include <winioctl.h>
#include <ndk/iofuncs.h>

/* MS-SMB2 2.2.31, 2.2.31.1 and 2.2.32.1; no SDK header has them */
#define SRV_REQUEST_RESUME_KEY 0x00140078
#define SRV_COPYCHUNK          0x001440F2
#define SRV_COPYCHUNK_WRITE    0x001480F2

typedef struct
{
    BYTE Key[24];
    ULONG ContextLength;
    BYTE Context[4];
} RESUME_KEY;

typedef struct
{
    BYTE Key[24];
    ULONG Count, Reserved;
    struct
    {
        LARGE_INTEGER From, To;
        ULONG Length, Reserved;
    } Chunks[2];
} COPY_CHUNKS;

typedef struct
{
    ULONG Chunks, ChunkBytes, TotalBytes;
} COPY_RESULT;

static WCHAR Source[MAX_PATH], Target[MAX_PATH];

/* DeviceIoControl sends these codes to the device, not to the file system */
static NTSTATUS
Control(_In_ HANDLE File, _In_ ULONG Code, _In_opt_ PVOID In, _In_ ULONG InLength, _Out_ PVOID Out, _In_ ULONG OutLength,
        _Out_ PULONG Returned)
{
    IO_STATUS_BLOCK Iosb = { { 0 } };
    NTSTATUS Status = NtFsControlFile(File, NULL, NULL, NULL, &Iosb, Code, In, InLength, Out, OutLength);

    *Returned = (ULONG)Iosb.Information;
    return Status;
}

static BYTE
Pattern(_In_ ULONG Offset)
{
    return (BYTE)(Offset * 31 + (Offset >> 9) + (Offset >> 20));
}

static BOOL
Make(_In_ ULONG Size)
{
    PBYTE Data = HeapAlloc(GetProcessHeap(), 0, Size + 1);
    DWORD Written = 0;
    HANDLE File;
    ULONG i;
    BOOL Ret;

    if (!Data)
        return FALSE;
    for (i = 0; i < Size; i++)
        Data[i] = Pattern(i);
    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    Ret = File != INVALID_HANDLE_VALUE && WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    HeapFree(GetProcessHeap(), 0, Data);
    return Ret;
}

/* the first wrong byte of the copy, or its size when there is none */
static ULONG
Check(_In_ ULONG Size)
{
    PBYTE Data = HeapAlloc(GetProcessHeap(), 0, Size + 16);
    HANDLE File = CreateFileW(Target, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Read = 0;
    ULONG i = 0;

    if (Data && File != INVALID_HANDLE_VALUE && ReadFile(File, Data, Size + 16, &Read, NULL))
        for (i = 0; i < Read && Data[i] == Pattern(i); i++)
            ;
    CloseHandle(File);
    HeapFree(GetProcessHeap(), 0, Data);
    return i;
}

static void
Test_CopyFile(void)
{
    static const ULONG Sizes[] = { 0, 1, 65535, 65536, 1048575, 1048577, 17 * 1048576 + 3 };
    IO_COUNTERS Before, After;
    ULONG i, Same;
    BOOL Ret;

    for (i = 0; i < _countof(Sizes); i++)
    {
        ok(Make(Sizes[i]), "%lu: error %lu\n", Sizes[i], GetLastError());
        GetProcessIoCounters(GetCurrentProcess(), &Before);
        Ret = CopyFileW(Source, Target, FALSE);
        ok(Ret, "%lu: error %lu\n", Sizes[i], GetLastError());
        GetProcessIoCounters(GetCurrentProcess(), &After);
        trace("%lu bytes: read %I64u, written %I64u\n", Sizes[i], After.ReadTransferCount - Before.ReadTransferCount,
              After.WriteTransferCount - Before.WriteTransferCount);
        ok(Sizes[i] == 0 || After.ReadTransferCount - Before.ReadTransferCount < Sizes[i], "%lu: the data came here\n", Sizes[i]);
        Same = Check(Sizes[i]);
        ok(Same == Sizes[i], "%lu: only %lu bytes are right\n", Sizes[i], Same);
    }
}

/* what a program changed in a view of the source is a part of the copy, and a second program may do so meanwhile */
static void
Test_View(void)
{
    static const ULONG Size = 200000;
    HANDLE File, Section;
    PBYTE View;
    ULONG i, Same;
    BOOL Ret;

    ok(Make(Size), "error %lu\n", GetLastError());
    File = CreateFileW(Source, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    Section = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    ok(Section != NULL, "error %lu\n", GetLastError());
    View = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "error %lu\n", GetLastError());
    if (View)
    {
        for (i = 0; i < Size; i++)
            View[i] = (BYTE)(Pattern(i) ^ 0xFF);
        Ret = CopyFileW(Source, Target, FALSE);
        ok(Ret, "error %lu\n", GetLastError());
        for (i = 0; i < Size; i++)
            View[i] = Pattern(i);
        Ret = CopyFileW(Source, Target, FALSE);
        ok(Ret, "error %lu\n", GetLastError());
        Same = Check(Size);
        ok(Same == Size, "only %lu bytes are those of the view\n", Same);
        UnmapViewOfFile(View);
    }
    CloseHandle(Section);
    CloseHandle(File);
}

typedef struct
{
    ULONGLONG Last;
    ULONG Calls;
    DWORD Answer;
} PROGRESS;

static DWORD CALLBACK
Progress(LARGE_INTEGER Total, LARGE_INTEGER Done, LARGE_INTEGER StreamTotal, LARGE_INTEGER StreamDone, DWORD Stream,
         DWORD Reason, HANDLE From, HANDLE To, LPVOID Data)
{
    PROGRESS *Seen = Data;

    ok(Total.QuadPart == 3 * 1048576 + 5 && StreamTotal.QuadPart == Total.QuadPart, "%I64u of %I64u\n", StreamTotal.QuadPart,
       Total.QuadPart);
    ok((ULONGLONG)Done.QuadPart >= Seen->Last && Done.QuadPart <= Total.QuadPart && StreamDone.QuadPart == Done.QuadPart,
       "%I64u after %I64u\n", Done.QuadPart, Seen->Last);
    ok(Reason == (Seen->Calls ? CALLBACK_CHUNK_FINISHED : CALLBACK_STREAM_SWITCH), "call %lu: reason %lu\n", Seen->Calls, Reason);
    Seen->Last = Done.QuadPart;
    Seen->Calls++;
    return Seen->Calls == 1 ? PROGRESS_CONTINUE : Seen->Answer;
}

static void
Test_Progress(void)
{
    PROGRESS Seen = { 0, 0, PROGRESS_CONTINUE };
    BOOL Ret, Cancel = FALSE;

    ok(Make(3 * 1048576 + 5), "error %lu\n", GetLastError());
    ok(CopyFileExW(Source, Target, Progress, &Seen, &Cancel, 0), "error %lu\n", GetLastError());
    ok(Seen.Last == 3 * 1048576 + 5 && Seen.Calls >= 2, "%I64u bytes in %lu calls\n", Seen.Last, Seen.Calls);
    Seen.Last = Seen.Calls = 0;
    Seen.Answer = PROGRESS_CANCEL;
    SetLastError(0xdeadbeef);
    Ret = CopyFileExW(Source, Target, Progress, &Seen, NULL, 0);
    ok(!Ret && GetLastError() == ERROR_REQUEST_ABORTED, "ret %d, error %lu\n", Ret, GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "the cancelled copy is still there\n");
}

/* the data comes here, so that the locks of the source count */
static void
Test_Unbuffered(void)
{
    static const ULONG Size = 1048577;
    HANDLE File;
    ULONG Same;
    BOOL Ret;

    ok(Make(Size), "error %lu\n", GetLastError());
    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(LockFile(File, Size - 1, 0, 1, 0), "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = CopyFileExW(Source, Target, NULL, NULL, NULL, COPY_FILE_NO_BUFFERING);
    ok(!Ret && GetLastError() == ERROR_LOCK_VIOLATION, "ret %d, error %lu\n", Ret, GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "the copy that failed is still there\n");
    ok(UnlockFile(File, Size - 1, 0, 1, 0), "error %lu\n", GetLastError());
    CloseHandle(File);
    Ret = CopyFileExW(Source, Target, NULL, NULL, NULL, COPY_FILE_NO_BUFFERING);
    ok(Ret, "error %lu\n", GetLastError());
    Same = Check(Size);
    ok(Same == Size, "only %lu bytes are right\n", Same);
}

static void
Test_Chunks(void)
{
    HANDLE From, To;
    RESUME_KEY Key;
    COPY_CHUNKS Copy;
    COPY_RESULT Result;
    ULONG Returned;
    ULONG Same;
    NTSTATUS Status;

    ok(Make(100000), "error %lu\n", GetLastError());
    From = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    To = CreateFileW(Target, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    ok(From != INVALID_HANDLE_VALUE && To != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());

    memset(&Key, 0xCC, sizeof(Key));
    Status = Control(From, SRV_REQUEST_RESUME_KEY, NULL, 0, &Key, sizeof(Key), &Returned);
    ok(Status == STATUS_SUCCESS, "status 0x%lx\n", Status);
    ok(Returned >= 28 && Returned <= sizeof(Key), "%lu bytes\n", Returned);

    memset(&Copy, 0, sizeof(Copy));
    memcpy(Copy.Key, Key.Key, sizeof(Copy.Key));
    Copy.Count = 2;
    Copy.Chunks[0].Length = 60000;
    Copy.Chunks[1].From.QuadPart = Copy.Chunks[1].To.QuadPart = 60000;
    Copy.Chunks[1].Length = 40000;
    memset(&Result, 0xCC, sizeof(Result));
    Status = Control(To, SRV_COPYCHUNK, &Copy, sizeof(Copy), &Result, sizeof(Result), &Returned);
    ok(Status == STATUS_SUCCESS, "status 0x%lx\n", Status);
    ok(Returned == sizeof(Result) && Result.Chunks == 2 && Result.TotalBytes == 100000, "%lu bytes: %lu chunks, %lu bytes\n",
       Returned, Result.Chunks, Result.TotalBytes);
    ok(GetFileSize(To, NULL) == 100000, "%lu bytes\n", GetFileSize(To, NULL));

    Copy.Count = 1;
    Copy.Chunks[0].Length = 0x7FFFFFFF;
    Status = Control(To, SRV_COPYCHUNK, &Copy, 56, &Result, sizeof(Result), &Returned);
    ok(Status == STATUS_INVALID_PARAMETER, "status 0x%lx\n", Status);

    memset(Copy.Key, 0x5A, sizeof(Copy.Key));
    Copy.Chunks[0].Length = 100;
    Status = Control(To, SRV_COPYCHUNK, &Copy, 56, &Result, sizeof(Result), &Returned);
    /* Samba answers in a way that Windows 11 does not understand either */
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_INVALID_NETWORK_RESPONSE, "status 0x%lx\n", Status);
    CloseHandle(To);
    CloseHandle(From);
    Same = Check(100000);
    ok(Same == 100000, "only %lu bytes are right\n", Same);

    /* a target that is only written */
    To = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    From = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Status = Control(From, SRV_REQUEST_RESUME_KEY, NULL, 0, &Key, sizeof(Key), &Returned);
    ok(Status == STATUS_SUCCESS, "status 0x%lx\n", Status);
    memcpy(Copy.Key, Key.Key, sizeof(Copy.Key));
    Status = Control(To, SRV_COPYCHUNK_WRITE, &Copy, 56, &Result, sizeof(Result), &Returned);
    ok(Status == STATUS_SUCCESS && Result.TotalBytes == 100, "status 0x%lx, %lu bytes\n", Status, Result.TotalBytes);
    CloseHandle(To);
    CloseHandle(From);
    Same = Check(100);
    ok(Same == 100, "only %lu bytes are right\n", Same);
}

START_TEST(UncServerCopy)
{
    WCHAR Root[MAX_PATH];

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only\n");
        return;
    }
    UncScratchPath(Source, _countof(Source), L"copy-from");
    UncScratchPath(Target, _countof(Target), L"copy-to");
    Test_CopyFile();
    Test_View();
    Test_Progress();
    Test_Unbuffered();
    Test_Chunks();
    DeleteFileW(Source);
    DeleteFileW(Target);
}
