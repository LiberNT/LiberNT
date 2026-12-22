/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A directory create / list / remove probe on a UNC share (round 2, E3), a write
 *              past the end of a file (E2), change notifications (round 4 item 5, round 9) and
 *              the file index (round 4c): the redirector's paths through kernel32, without cmd
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * usage: smbc-dirtest \\\\server\\share [name]
 * One line per check; the exit code is the number of failed checks.
 */
#include <windows.h>
#include <winternl.h>
#include <shellapi.h>
#include <stdio.h>

static int Failures = 0;

static void
Check(BOOL Condition, const char *What, DWORD Error)
{
    if (Condition)
        printf("ok   %s\n", What);
    else
    {
        Failures++;
        printf("FAIL %s (error %lu)\n", What, Error);
    }
}

static BOOL
Exists(PCWSTR Path)
{
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
Listed(PCWSTR Share, PCWSTR Name)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    BOOL Found = FALSE;

    _snwprintf(Pattern, ARRAYSIZE(Pattern) - 1, L"%s\\*", Share);
    Pattern[ARRAYSIZE(Pattern) - 1] = 0;
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if (_wcsicmp(Data.cFileName, Name) == 0)
            Found = TRUE;
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Found;
}

/* a write past the end of a fresh file must extend it (round 2, E2): written with WRITE_THROUGH so the
 * WRITE reaches the engine at once; the size is then read from a fresh handle (the CREATE reply) */
static VOID
WritePastEnd(PCWSTR Share)
{
    static const CHAR Pattern[10] = "0123456789";
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    LARGE_INTEGER Position, Size;
    HANDLE File, Find;
    CHAR Buffer[2048];
    DWORD Written, Read, Error;
    BOOL Ok;
    int i;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\r2-engine-ext.bin", Share);
    Path[ARRAYSIZE(Path) - 1] = 0;
    DeleteFileW(Path);
    File = CreateFileW(Path, GENERIC_WRITE | GENERIC_READ, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    Check(File != INVALID_HANDLE_VALUE, "write past the end: CreateFileW(CREATE_ALWAYS, WRITE_THROUGH)", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Position.QuadPart = 1000;
    Ok = SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
    Check(Ok, "write past the end: SetFilePointerEx(1000)", GetLastError());
    Ok = Ok && WriteFile(File, Pattern, sizeof(Pattern), &Written, NULL);
    Error = GetLastError();
    Check(Ok && Written == sizeof(Pattern), "write past the end: WriteFile(10) wrote 10", Error);
    CloseHandle(File);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Check(File != INVALID_HANDLE_VALUE, "write past the end: a fresh handle opens the file", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Ok = GetFileSizeEx(File, &Size);
    Error = GetLastError();
    Check(Ok && Size.QuadPart == 1010, "write past the end: the fresh handle sees size 1010", Error);
    ZeroMemory(Buffer, sizeof(Buffer));
    Read = 0;
    Ok = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    Error = GetLastError();
    Check(Ok && Read == 1010, "write past the end: ReadFile returns 1010 bytes", Error);
    for (i = 0; i < 1000 && i < (int)Read && Buffer[i] == 0; i++)
        ;
    Check(i == 1000 || i == (int)Read, "write past the end: the gap is zero-filled", GetLastError());
    Check(Read >= 1010 && memcmp(Buffer + 1000, Pattern, sizeof(Pattern)) == 0,
          "write past the end: the pattern is at byte 1000", GetLastError());
    CloseHandle(File);
    Find = FindFirstFileW(Path, &Data);
    Check(Find != INVALID_HANDLE_VALUE, "write past the end: FindFirstFileW sees the file", GetLastError());
    if (Find != INVALID_HANDLE_VALUE)
    {
        Check(Data.nFileSizeLow == 1010 && Data.nFileSizeHigh == 0, "write past the end: the listing says 1010 bytes", GetLastError());
        FindClose(Find);
    }
    DeleteFileW(Path);
}

/* CopyFileW onto an existing target: with bFailIfExists the collision is ERROR_ALREADY_EXISTS (183),
 * as Windows reports it (round 4, item 4); the files live on the local disk */
static VOID
LocalCopyCollision(VOID)
{
    WCHAR Directory[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH];
    HANDLE File;
    DWORD Written;

    GetWindowsDirectoryW(Directory, ARRAYSIZE(Directory));
    _snwprintf(Source, ARRAYSIZE(Source) - 1, L"%s\\r4-src.txt", Directory);
    _snwprintf(Target, ARRAYSIZE(Target) - 1, L"%s\\r4-dst.txt", Directory);
    Source[ARRAYSIZE(Source) - 1] = Target[ARRAYSIZE(Target) - 1] = 0;
    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    Check(File != INVALID_HANDLE_VALUE, "local copy: the source is written", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, "x", 1, &Written, NULL);
    CloseHandle(File);
    DeleteFileW(Target);
    Check(CopyFileW(Source, Target, TRUE), "local copy: the first copy succeeds", GetLastError());
    SetLastError(0);
    Check(!CopyFileW(Source, Target, TRUE) && GetLastError() == ERROR_ALREADY_EXISTS,
          "local copy: the second copy fails with ERROR_ALREADY_EXISTS (183)", GetLastError());
    Check(CopyFileW(Source, Target, FALSE), "local copy: without the flag the copy overwrites", GetLastError());
    DeleteFileW(Source);
    DeleteFileW(Target);
}

static VOID
FileIndex(PCWSTR Share)
{
    typedef NTSTATUS (NTAPI *NT_QUERY_DIRECTORY)(HANDLE, HANDLE, PVOID, PVOID, PVOID, PVOID, ULONG, ULONG, BOOLEAN,
                                                 PUNICODE_STRING, BOOLEAN);
    NT_QUERY_DIRECTORY QueryDirectory = (NT_QUERY_DIRECTORY)GetProcAddress(GetModuleHandleW(L"ntdll"), "NtQueryDirectoryFile");
    WCHAR Path[MAX_PATH], Pattern[] = L"*";
    UNICODE_STRING Name = {sizeof(Pattern) - sizeof(WCHAR), sizeof(Pattern), Pattern};
    BY_HANDLE_FILE_INFORMATION A, B;
    FILE_ID_BOTH_DIR_INFO *Entry;
    IO_STATUS_BLOCK Iosb;
    UCHAR Buffer[4096];
    HANDLE First, Second, Dir;
    ULONGLONG IndexA, IndexB, Listed = 0;
    NTSTATUS Status;
    ULONG Offset = 0;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\hello.txt", Share);
    Path[ARRAYSIZE(Path) - 1] = 0;
    First = CreateFileW(Path, FILE_READ_ATTRIBUTES, 7, NULL, OPEN_EXISTING, 0, NULL);
    Second = CreateFileW(Path, FILE_READ_ATTRIBUTES, 7, NULL, OPEN_EXISTING, 0, NULL);
    Check(First != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE, "index: hello.txt opens twice", GetLastError());
    if (First == INVALID_HANDLE_VALUE || Second == INVALID_HANDLE_VALUE)
        return;
    ZeroMemory(&A, sizeof(A));
    ZeroMemory(&B, sizeof(B));
    GetFileInformationByHandle(First, &A);
    GetFileInformationByHandle(Second, &B);
    IndexA = ((ULONGLONG)A.nFileIndexHigh << 32) | A.nFileIndexLow;
    IndexB = ((ULONGLONG)B.nFileIndexHigh << 32) | B.nFileIndexLow;
    printf("     index: hello.txt %08lX%08lX, second open %08lX%08lX\n", A.nFileIndexHigh, A.nFileIndexLow,
           B.nFileIndexHigh, B.nFileIndexLow);
    CloseHandle(First);
    CloseHandle(Second);
    Check(IndexA != 0, "index: not zero", 0);
    Check(IndexA == IndexB, "index: two opens agree", 0);
    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\", Share);
    Path[ARRAYSIZE(Path) - 1] = 0;
    Dir = CreateFileW(Path, FILE_LIST_DIRECTORY | SYNCHRONIZE, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    Check(Dir != INVALID_HANDLE_VALUE, "index: the share root opens", GetLastError());
    if (Dir == INVALID_HANDLE_VALUE || QueryDirectory == NULL)
        return;
    ZeroMemory(Buffer, sizeof(Buffer));
    Status = QueryDirectory(Dir, NULL, NULL, NULL, &Iosb, Buffer, sizeof(Buffer), 37 /* FileIdBothDirectoryInformation */,
                                  FALSE, &Name, FALSE);
    if (Status == STATUS_PENDING)
        WaitForSingleObject(Dir, INFINITE);
    for (Offset = 0; Offset + sizeof(FILE_ID_BOTH_DIR_INFO) <= sizeof(Buffer); Offset += Entry->NextEntryOffset)
    {
        Entry = (FILE_ID_BOTH_DIR_INFO *)(Buffer + Offset);
        if (Entry->FileNameLength == 18 && _wcsnicmp(Entry->FileName, L"hello.txt", 9) == 0)
        {
            Listed = (ULONGLONG)Entry->FileId.QuadPart;
            break;
        }
        if (Entry->NextEntryOffset == 0)
            break;
    }
    CloseHandle(Dir);
    printf("     index: the listing says %08lX%08lX\n", (ULONG)(Listed >> 32), (ULONG)Listed);
    Check(Listed != 0 && Listed == IndexA, "index: the handle's index is the listing's", 0);
}

typedef struct _NOTIFY_THREAD {
    HANDLE Directory;
    UCHAR Buffer[4096];
    DWORD Returned;
    DWORD Error;
    ULONGLONG Started, Ended;
    BOOL Result;
} NOTIFY_THREAD;

static DWORD WINAPI
NotifyThread(PVOID Context)
{
    NOTIFY_THREAD *T = Context;

    T->Started = GetTickCount64();
    SetLastError(0);
    T->Result = ReadDirectoryChangesW(T->Directory, T->Buffer, sizeof(T->Buffer), FALSE,
                                      FILE_NOTIFY_CHANGE_FILE_NAME, &T->Returned, NULL, NULL);
    T->Error = GetLastError();
    T->Ended = GetTickCount64();
    return 0;
}

/* A raw notify the engine times out (nothing changes, its 2 s), then the handle closes: the abandoned
 * watch must not hold the handle (round 9, E-N2). The close runs in a thread so a hang is reported
 * instead of ending the proof */
static DWORD WINAPI
RawCloseThread(PVOID Context)
{
    CloseHandle(*(PHANDLE)Context);
    return 0;
}

/* the probe's own process (a stuck close must not hold the rest of the proof) */
static VOID
RawNotifyInChild(PCWSTR Share)
{
    WCHAR Command[MAX_PATH * 2];
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
    DWORD Wait;

    GetModuleFileNameW(NULL, Command, MAX_PATH);
    _snwprintf(Command + wcslen(Command), ARRAYSIZE(Command) - wcslen(Command) - 1, L" %s --raw-notify", Share);
    Command[ARRAYSIZE(Command) - 1] = 0;
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        Check(0, "raw notify: the probe's process starts", GetLastError());
        return;
    }
    CloseHandle(Process.hThread);
    Wait = WaitForSingleObject(Process.hProcess, 20000);
    CloseHandle(Process.hProcess);
    Check(Wait == WAIT_OBJECT_0, "raw notify: the probe's process returns (CloseHandle did not hang)", GetLastError());
}

static VOID
RawNotify(PCWSTR Share)
{
    typedef NTSTATUS (NTAPI *NT_NOTIFY_DIRECTORY)(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG,
                                                  ULONG, BOOLEAN);
    NT_NOTIFY_DIRECTORY NotifyDirectory = (NT_NOTIFY_DIRECTORY)GetProcAddress(GetModuleHandleW(L"ntdll"),
                                                                              "NtNotifyChangeDirectoryFile");
    HANDLE Handle, Event, Thread;
    OVERLAPPED Overlapped;
    UCHAR Buffer[4096];
    IO_STATUS_BLOCK Ios;
    NTSTATUS Status;
    DWORD Returned = 0, Wait;
    BOOL Result;

    if (NotifyDirectory == NULL)
    {
        Check(0, "raw notify: NtNotifyChangeDirectoryFile is not there", GetLastError());
        return;
    }
    Handle = CreateFileW(Share, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    Check(Handle != INVALID_HANDLE_VALUE, "raw notify: the share opens", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = Event;
    ZeroMemory(&Ios, sizeof(Ios));
    Status = NotifyDirectory(Handle, Event, NULL, NULL, &Ios, Buffer, sizeof(Buffer), FILE_NOTIFY_CHANGE_FILE_NAME,
                             FALSE);
    printf("     raw notify: issued -> %08lX\n", (ULONG)Status);
    Check(Status == STATUS_PENDING, "raw notify: issued (STATUS_PENDING)", GetLastError());
    Wait = WaitForSingleObject(Event, 6000);
    Result = GetOverlappedResult(Handle, &Overlapped, &Returned, FALSE);
    printf("     raw notify: wait %lu, result %d, %lu bytes, ios %08lX, error %lu\n", Wait, Result, Returned,
           (ULONG)Ios.Status, GetLastError());
    Check(Wait == WAIT_OBJECT_0, "raw notify: the engine's answer ends the wait", GetLastError());
    Thread = CreateThread(NULL, 0, RawCloseThread, &Handle, 0, NULL);
    Wait = WaitForSingleObject(Thread, 10000);
    Check(Wait == WAIT_OBJECT_0, "raw notify: CloseHandle returns on the abandoned handle", GetLastError());
    if (Wait == WAIT_OBJECT_0)
        CloseHandle(Thread);
    CloseHandle(Event);
}

/* ReadDirectoryChangesW must not sit out the channel's budget (round 4, item 5): a change answers it
 * at once; no change within ~2 s answers "enumerate again". The timings are printed per case. */
static VOID
ChangeNotify(PCWSTR Share)
{
    NOTIFY_THREAD T;
    WCHAR Path[MAX_PATH], File[MAX_PATH];
    HANDLE Thread, Handle;
    ULONGLONG Elapsed;
    DWORD Wait;
    int Case;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\r4-notify-dir", Share);
    Path[ARRAYSIZE(Path) - 1] = 0;
    _snwprintf(File, ARRAYSIZE(File) - 1, L"%s\\r4-notify.tmp", Path);
    File[ARRAYSIZE(File) - 1] = 0;
    DeleteFileW(File);
    RemoveDirectoryW(Path);
    Check(CreateDirectoryW(Path, NULL), "notify: CreateDirectoryW", GetLastError());
    /* cases 0-2: a thread's synchronous notify; a change after 600 ms, none, then a change after an
     * abandonment (round 9, E-N2: the abandoned watch must not swallow the next notify). Case 3: the
     * notify is issued overlapped and the create follows at once (round 9, E-N1: the notify must be on
     * the wire before the create) */
    for (Case = 0; Case < 4; Case++)
    {
        Handle = CreateFileW(Path, FILE_LIST_DIRECTORY | SYNCHRONIZE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             Case == 3 ? FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED : FILE_FLAG_BACKUP_SEMANTICS,
                             NULL);
        Check(Handle != INVALID_HANDLE_VALUE, "notify: the directory opens", GetLastError());
        if (Handle == INVALID_HANDLE_VALUE)
            break;
        ZeroMemory(&T, sizeof(T));
        T.Directory = Handle;
        if (Case < 3)
        {
            Thread = CreateThread(NULL, 0, NotifyThread, &T, 0, NULL);
            Sleep(600);   /* the request is on its way to the server */
            if (Case != 1)
                CloseHandle(CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
            Wait = WaitForSingleObject(Thread, 15000);
        }
        else
        {
            OVERLAPPED Overlapped;
            DWORD Returned = 0;

            ZeroMemory(&Overlapped, sizeof(Overlapped));
            Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
            T.Started = GetTickCount64();
            SetLastError(0);
            T.Result = ReadDirectoryChangesW(Handle, T.Buffer, sizeof(T.Buffer), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME,
                                             &Returned, &Overlapped, NULL);
            T.Error = GetLastError();
            if (!T.Result && T.Error != ERROR_IO_PENDING)
                printf("     notify case 3: the issue failed (error %lu)\n", T.Error);
            CloseHandle(CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
            Wait = WaitForSingleObject(Overlapped.hEvent, 15000);
            T.Ended = GetTickCount64();
            T.Result = GetOverlappedResult(Handle, &Overlapped, &Returned, FALSE);
            T.Error = GetLastError();
            T.Returned = Returned;
            CloseHandle(Overlapped.hEvent);
        }
        Elapsed = T.Ended - T.Started;
        if (Case != 1)
            DeleteFileW(File);
        printf("     notify case %s: wait %lu, result %d, %lu bytes, error %lu, %I64u ms\n",
               Case == 1 ? "without a change" : Case == 2 ? "fresh handle, a change after an abandonment" :
               Case == 3 ? "a change at once" : "with a change",
               Wait, T.Result, T.Returned, T.Error, Elapsed);
        if (T.Returned >= sizeof(FILE_NOTIFY_INFORMATION))
        {
            FILE_NOTIFY_INFORMATION *Info = (FILE_NOTIFY_INFORMATION *)T.Buffer;

            printf("     notify first entry: action %lu, name %.*ls\n", Info->Action,
                   (int)(Info->FileNameLength / sizeof(WCHAR)), Info->FileName);
        }
        else
            printf("     notify: no entry (%lu bytes)\n", T.Returned);
        Check(Wait == WAIT_OBJECT_0, Case == 1 ? "notify: no change ends the wait" : "notify: a change ends the wait",
              GetLastError());
        Check(Wait == WAIT_OBJECT_0 && Elapsed < 5000, "notify: the wait ends within 5 s", GetLastError());
        if (Case == 2)
            Check(Wait == WAIT_OBJECT_0 && T.Returned >= sizeof(FILE_NOTIFY_INFORMATION),
                  "notify: after an abandonment a fresh handle is answered", GetLastError());
        if (Case == 3)
            Check(Wait == WAIT_OBJECT_0 && T.Returned >= sizeof(FILE_NOTIFY_INFORMATION),
                  "notify: a create at once is reported", GetLastError());
        if (Case < 3 && Wait == WAIT_OBJECT_0)
            CloseHandle(Thread);
        CloseHandle(Handle);
    }
    RemoveDirectoryW(Path);
}

int main(int argc, char **argv)
{
    static WCHAR ShareBuf[MAX_PATH], NameBuf[MAX_PATH];
    WCHAR Path[MAX_PATH];
    LPWSTR *Args;
    PCWSTR Share, Name;
    DWORD Attributes;
    int Count;

    setvbuf(stdout, NULL, _IONBF, 0);
    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    Args = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (Args == NULL || Count < 2)
    {
        printf("usage: smbc-dirtest \\\\server\\share [name]\n");
        return 2;
    }
    /* the argument block is freed below: the cases keep their own copies of the two strings */
    wcsncpy(ShareBuf, Args[1], ARRAYSIZE(ShareBuf) - 1);
    ShareBuf[ARRAYSIZE(ShareBuf) - 1] = 0;
    wcsncpy(NameBuf, Count > 2 ? Args[2] : L"r2-engine-dir", ARRAYSIZE(NameBuf) - 1);
    NameBuf[ARRAYSIZE(NameBuf) - 1] = 0;
    Share = ShareBuf;
    Name = NameBuf;
    if (Count > 2 && wcscmp(Args[2], L"--raw-notify") == 0)
    {
        RawNotify(Share);
        LocalFree(Args);
        printf("smbc-dirtest (raw notify probe): %d failure(s)\n", Failures);
        return Failures;
    }

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%s\\%s", Share, Name);
    Path[ARRAYSIZE(Path) - 1] = 0;
    LocalFree(Args);

    SetLastError(0);
    Check(!Exists(Path), "the name is free before the test", GetLastError());
    SetLastError(0);
    Check(CreateDirectoryW(Path, NULL), "CreateDirectoryW", GetLastError());
    Attributes = GetFileAttributesW(Path);
    Check(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY),
          "GetFileAttributesW says directory", GetLastError());
    Check(Listed(Share, Name), "FindFirstFileW lists the new directory", GetLastError());
    SetLastError(0);
    Check(!CreateDirectoryW(Path, NULL) && GetLastError() == ERROR_ALREADY_EXISTS,
          "CreateDirectoryW again fails with ERROR_ALREADY_EXISTS", GetLastError());
    SetLastError(0);
    Check(RemoveDirectoryW(Path), "RemoveDirectoryW", GetLastError());
    Check(!Exists(Path), "the name is gone after the remove", GetLastError());
    Check(!Listed(Share, Name), "FindFirstFileW no longer lists it", GetLastError());
    SetLastError(0);
    Check(!RemoveDirectoryW(Path) && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND),
          "RemoveDirectoryW of a missing directory fails with 2 or 3", GetLastError());
    WritePastEnd(Share);
    ChangeNotify(Share);
    RawNotifyInChild(Share);
    FileIndex(Share);
    LocalCopyCollision();
    printf("smbc-dirtest: %d failure(s)\n", Failures);
    return Failures;
}
