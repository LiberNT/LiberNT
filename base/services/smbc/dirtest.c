/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     A directory create / list / remove probe on a UNC share (round 2, E3) and a write
 *              past the end of a file (E2): the redirector's paths through kernel32, without cmd
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * usage: smbc-dirtest \\\\server\\share [name]
 * One line per check; the exit code is the number of failed checks.
 */
#include <windows.h>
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
    for (Case = 0; Case < 2; Case++)
    {
        Handle = CreateFileW(Path, FILE_LIST_DIRECTORY | SYNCHRONIZE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS, NULL);
        Check(Handle != INVALID_HANDLE_VALUE, "notify: the directory opens", GetLastError());
        if (Handle == INVALID_HANDLE_VALUE)
            break;
        ZeroMemory(&T, sizeof(T));
        T.Directory = Handle;
        Thread = CreateThread(NULL, 0, NotifyThread, &T, 0, NULL);
        Sleep(600);   /* the request is on its way to the server */
        if (Case == 0)
            CloseHandle(CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
        Wait = WaitForSingleObject(Thread, 15000);
        Elapsed = T.Ended - T.Started;
        if (Case == 0)
            DeleteFileW(File);
        printf("     notify case %s: wait %lu, result %d, %lu bytes, error %lu, %I64u ms\n",
               Case == 0 ? "with a change" : "without a change", Wait, T.Result, T.Returned, T.Error, Elapsed);
        Check(Wait == WAIT_OBJECT_0, Case == 0 ? "notify: a change ends the wait" : "notify: no change ends the wait",
              GetLastError());
        Check(Wait == WAIT_OBJECT_0 && Elapsed < 5000, "notify: the wait ends within 5 s", GetLastError());
        if (Wait == WAIT_OBJECT_0)
            CloseHandle(Thread);
        CloseHandle(Handle);
    }
    RemoveDirectoryW(Path);
}

int main(int argc, char **argv)
{
    WCHAR Path[MAX_PATH];
    LPWSTR *Args;
    PCWSTR Share, Name;
    DWORD Attributes;
    int Count;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    Args = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (Args == NULL || Count < 2)
    {
        printf("usage: smbc-dirtest \\\\server\\share [name]\n");
        return 2;
    }
    Share = Args[1];
    Name = Count > 2 ? Args[2] : L"r2-engine-dir";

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
    LocalCopyCollision();
    printf("smbc-dirtest: %d failure(s)\n", Failures);
    return Failures;
}
