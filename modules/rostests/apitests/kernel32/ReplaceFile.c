/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests what ReplaceFileW keeps of the replaced file and how names below a file fail
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include <stdio.h>

/* "result error: file" with content, attributes, creation year, streams and a protected DACL of the three files */
static const struct
{
    const char *Name;
    const char *Result;
} Expected[] =
{
    { "plain", "1 0: A=new 20 2001 2002 files 1" },
    { "backup", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "backup exists", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "backup is read only", "0 1175: A=old 20 2001 2001 B=new 20 2001 2002 C=backup 1 1995 files 3" },
    { "permissions of the old file", "1 0: A=new 20 2001 2002 (A;;FA;;;WD)(A;;FR;;;BG) files 1" },
    { "permissions of the old file, backup", "1 0: A=new 20 2001 2002 (A;;FA;;;WD)(A;;FR;;;BG) C=old 20 2001 (A;;FA;;;WD)(A;;FR;;;BG) files 2" },
    { "permissions of the new file", "1 0: A=new 20 2001 2002 files 1" },
    { "streams", "1 0: A=new 20 2001 now one=a1 two=b2 files 1" },
    { "streams, backup", "1 0: A=new 20 2001 now one=a1 two=b2 C=old 20 now one=a1 two=a2 files 2" },
    { "old attributes 1", "0 5: A=old 1 2001 2001 B=new 20 2002 2002 files 2" },
    { "new attributes 1", "0 5: A=old 20 2001 2001 B=new 1 2002 2002 files 2" },
    { "old attributes 2", "1 0: A=new 22 2001 2002 C=old 22 2001 files 2" },
    { "new attributes 2", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 4", "1 0: A=new 24 2001 2002 C=old 24 2001 files 2" },
    { "new attributes 4", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 20", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "new attributes 20", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 80", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "new attributes 80", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 2000", "1 0: A=new 2020 2001 2002 C=old 2020 2001 files 2" },
    { "new attributes 2000", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 100", "1 0: A=new 120 2001 2002 C=old 120 2001 files 2" },
    { "new attributes 100", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "old attributes 22", "1 0: A=new 22 2001 2002 C=old 22 2001 files 2" },
    { "new attributes 22", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 0", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 1", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 2", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 4", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 7", "1 0: A=new 20 2001 2002 C=old 20 2001 files 2" },
    { "flags 8", "0 87: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "flags 80000000", "0 87: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "old file open for attributes", "0/2 0/2 0/2 0/2 0/2 0/2 0/2 0/2" },
    { "old file open for attributes, no backup", "0/2 0/2 0/2 0/2 0/2 0/2 0/2 0/2" },
    { "new file open for attributes", "0/2 0/2 0/2 0/2 0/2 0/2 0/2 0/2" },
    { "backup open for attributes", "1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3" },
    { "old file open for read", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "old file open for read, no backup", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "new file open for read", "32/3 32/3 32/3 32/3 32/3 32/3 32/3 32/3" },
    { "backup open for read", "1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3" },
    { "old file open for write", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "old file open for write, no backup", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "new file open for write", "32/3 32/3 32/3 32/3 32/3 32/3 32/3 32/3" },
    { "backup open for write", "1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3" },
    { "old file open for delete", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "old file open for delete, no backup", "32/3 32/3 32/3 32/3 0/2 0/2 0/2 0/2" },
    { "new file open for delete", "32/3 32/3 32/3 32/3 32/3 32/3 32/3 32/3" },
    { "backup open for delete", "1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3 1175/3" },
    { "onto itself", "0 32: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "onto itself, backup", "0 32: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "backup is the old file", "0 1176: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "backup is the new file", "0 1175: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "no old file", "0 2: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "no old file, backup", "0 2: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "no new file", "0 2: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "no new file, backup", "0 2: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "neither file", "0 2: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "old is a folder", "0 5: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "new is a folder", "0 5: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "backup is a folder", "0 1175: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "old below a file", "0 3: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "new below a file", "0 3: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "backup below a file", "0 1175: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "backup in a missing folder", "0 1175: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "old null", "0 87: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "new null", "0 87: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "old empty", "0 3: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "new empty", "0 3: A=old 20 2001 2001 B=new 20 2002 2002 files 2" },
    { "backup empty", "0 3: A=old 20 2001 2001 B=new 20 2001 2002 files 2" },
    { "exclude", "0 87" },
    { "reserved", "0 87" },
    { "find a file", "1 0" },
    { "find below a file", "0 267" },
    { "find all below a file", "0 267" },
    { "find deep below a file", "0 3" },
    { "find a file with a slash", "0 267" },
    { "find a missing file", "0 2" },
    { "find below a missing file", "0 3" },
    { "find deep below a missing file", "0 3" },
    { "find a folder with a slash", "0 2" },
    { "find a bad name", "0 123" },
    { "find below a bad name", "0 123" },
    { "find a stream", "0 123" },
    { "find wildcards", "1 0" },
    { "find a bad name with a wildcard", "0 123" },
    { "find a stream with a wildcard", "0 123" },
    { "find a control character", "0 123" },
    { "move below a file", "0 87" },
    { "move below itself", "0 87" },
    { "move below a missing folder", "0 3" },
    { "move deep below a file", "0 3" },
    { "move folder below a file", "0 87" },
    { "move below a file, replace", "0 87" },
    { "move below a file, copy", "0 87" },
    { "move to a file with a slash", "0 183" },
    { "move to a new name with a slash", "1 0" },
    { "move from below a file", "0 3" },
    { "copy below a file", "0 3" },
    { "create below a file", "0 3" },
    { "open below a file", "0 3" },
    { "create folder below a file", "0 3" },
    { "remove folder below a file", "0 3" },
    { "delete below a file", "0 3" },
    { "attributes below a file", "0 3" },
    { "hard link below a file", "0 87" },
    { "hard link deep below a file", "0 3" },
    { "remove a file as a folder", "0 267" },
};

static WCHAR Dir[MAX_PATH], A[MAX_PATH], B[MAX_PATH], C[MAX_PATH], Below[MAX_PATH], Missing[MAX_PATH], Folder[MAX_PATH];

static void Check(const char *Name, const char *Result)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Expected) && strcmp(Expected[i].Name, Name); i++)
        ;
    ok(i < ARRAYSIZE(Expected) && !strcmp(Expected[i].Result, Result), "[%s] %s | expected %s\n", Name, Result, i < ARRAYSIZE(Expected) ? Expected[i].Result : "nothing");
}

static PCWSTR Join(PCWSTR First, PCWSTR Second)
{
    static WCHAR Buffers[4][MAX_PATH + 20];
    static ULONG Next;
    PWSTR Buffer = Buffers[Next++ % 4];

    _snwprintf(Buffer, ARRAYSIZE(Buffers[0]), L"%s%s", First, Second);
    return Buffer;
}

static void Put(PCWSTR Name, const char *Text)
{
    DWORD Done;
    HANDLE File = CreateFileW(Name, GENERIC_WRITE, 7, NULL, CREATE_ALWAYS, 0, NULL);

    WriteFile(File, Text, (DWORD)strlen(Text), &Done, NULL);
    CloseHandle(File);
}

static void Get(PCWSTR Name, char *Text)
{
    DWORD Done = 0;
    HANDLE File = CreateFileW(Name, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
    {
        sprintf(Text, "%lu", GetLastError());
        return;
    }
    ReadFile(File, Text, 40, &Done, NULL);
    Text[Done] = 0;
    CloseHandle(File);
}

static void Time(PCWSTR Name, WORD Year)
{
    SYSTEMTIME SystemTime = { Year, 6, 0, 1, 1, 1, 1, 0 };
    FILETIME FileTime;
    HANDLE File = CreateFileW(Name, FILE_WRITE_ATTRIBUTES, 7, NULL, OPEN_EXISTING, 0, NULL);

    SystemTimeToFileTime(&SystemTime, &FileTime);
    SetFileTime(File, &FileTime, &FileTime, &FileTime);
    CloseHandle(File);
}

static void Dacl(PCWSTR Name, PCWSTR Text)
{
    PSECURITY_DESCRIPTOR Descriptor;

    ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL);
    SetFileSecurityW(Name, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, Descriptor);
    LocalFree(Descriptor);
}

static void Show(char *Result, const char *Label, PCWSTR Name)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    SYSTEMTIME Created, Written;
    char Text[64], One[64], Two[64];
    BYTE Descriptor[1024];
    DWORD Size;
    PWSTR Sddl = NULL, Aces;

    if (!GetFileAttributesExW(Name, GetFileExInfoStandard, &Data))
        return;
    FileTimeToSystemTime(&Data.ftCreationTime, &Created);
    FileTimeToSystemTime(&Data.ftLastWriteTime, &Written);
    Get(Name, Text);
    Get(Join(Name, L":one"), One);
    Get(Join(Name, L":two"), Two);
    sprintf(Result + strlen(Result), " %s=%s %lx", Label, Text, Data.dwFileAttributes);
    /* A new name can take the creation time of a file that had it seconds ago */
    if (Name != C)
        sprintf(Result + strlen(Result), " %u", Created.wYear);
    if (Written.wYear > 2010)
        strcat(Result, " now");
    else
        sprintf(Result + strlen(Result), " %u", Written.wYear);
    if (strcmp(One, "2") && strcmp(One, "32"))
        sprintf(Result + strlen(Result), " one=%s", One);
    if (strcmp(Two, "2") && strcmp(Two, "32"))
        sprintf(Result + strlen(Result), " two=%s", Two);
    if (GetFileSecurityW(Name, DACL_SECURITY_INFORMATION, Descriptor, sizeof(Descriptor), &Size) &&
        ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl, NULL))
    {
        Aces = wcschr(Sddl, L'(');
        if (Sddl[2] == L'P' && Aces)
            sprintf(Result + strlen(Result), " %ls", Aces);
        LocalFree(Sddl);
    }
}

static void Reset(void)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW(Join(Dir, L"\\*"), &Data);

    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            WCHAR Path[MAX_PATH];
            _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s", Dir, Data.cFileName);
            SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    Put(A, "old");
    Time(A, 2001);
    Put(B, "new");
    Time(B, 2002);
}

static void ResetWithBackup(void)
{
    Reset();
    Put(C, "backup");
    Time(C, 1995);
}

static int CountFiles(void)
{
    WIN32_FIND_DATAW Data;
    int Count = 0;
    HANDLE Find = FindFirstFileW(Join(Dir, L"\\*"), &Data);

    do
        Count += !(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Count;
}

static void Replace(const char *Name, PCWSTR To, PCWSTR From, PCWSTR Backup, DWORD Flags)
{
    char Result[600];
    BOOL Ret;

    SetLastError(0xdead);
    Ret = ReplaceFileW(To, From, Backup, Flags, NULL, NULL);
    sprintf(Result, "%d %lu:", Ret, Ret ? 0 : GetLastError());
    Show(Result, "A", A);
    Show(Result, "B", B);
    Show(Result, "C", C);
    sprintf(Result + strlen(Result), " files %d", CountFiles());
    Check(Name, Result);
}

static void ReplaceOpen(const char *Name, PCWSTR Open, DWORD Access, PCWSTR Backup)
{
    char Result[300] = "";
    char Text[3][64];
    HANDLE File;
    BOOL Ret;
    DWORD Share, Error;

    for (Share = 0; Share < 8; Share++)
    {
        ResetWithBackup();
        File = CreateFileW(Open, Access, Share, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%s: cannot open, error %lu\n", Name, GetLastError());
        SetLastError(0xdead);
        Ret = ReplaceFileW(A, B, Backup, 0, NULL, NULL);
        Error = Ret ? 0 : GetLastError();
        sprintf(Result + strlen(Result), "%s%lu/%d", Share ? " " : "", Error, CountFiles());
        CloseHandle(File);
        Get(A, Text[0]);
        Get(B, Text[1]);
        Get(C, Text[2]);
        ok(!strcmp(Text[0], Ret ? "new" : "old") && !strcmp(Text[1], Ret ? "2" : "new") && !strcmp(Text[2], Ret && Backup ? "old" : "backup"),
           "%s, sharing %lu: %s %s %s\n", Name, Share, Text[0], Text[1], Text[2]);
    }
    Check(Name, Result);
}

static void PutStreams(void)
{
    Reset();
    Put(Join(A, L":one"), "a1");
    Put(Join(A, L":two"), "a2");
    Put(Join(B, L":two"), "b2");
}

static void Call(const char *Name, BOOL Ret)
{
    char Result[20];

    sprintf(Result, "%d %lu", Ret != 0, Ret ? 0 : GetLastError());
    Check(Name, Result);
}

static BOOL TryCreate(PCWSTR Name, DWORD Access, DWORD Disposition)
{
    HANDLE File = CreateFileW(Name, Access, 7, NULL, Disposition, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static BOOL TryFind(PCWSTR Name)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW(Join(Dir, Name), &Data);

    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Find);
    return TRUE;
}

#define CALL(Name, Expression) do { Reset(); SetLastError(0); Call(Name, Expression); } while (0)

START_TEST(ReplaceFile)
{
    static const struct
    {
        DWORD Access;
        const char *Name;
    } Accesses[] = { { FILE_READ_ATTRIBUTES, "attributes" }, { GENERIC_READ, "read" }, { GENERIC_WRITE, "write" }, { DELETE, "delete" } };
    static const DWORD Attributes[] = { FILE_ATTRIBUTE_READONLY, FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_ARCHIVE,
                                        FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, FILE_ATTRIBUTE_TEMPORARY,
                                        FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE };
    static const DWORD Flags[] = { 0, REPLACEFILE_WRITE_THROUGH, REPLACEFILE_IGNORE_MERGE_ERRORS, REPLACEFILE_IGNORE_ACL_ERRORS, 7, 8, 0x80000000 };
    static const PCWSTR Protected = L"D:P(A;;FA;;;WD)(A;;FR;;;BG)";
    WCHAR Temp[MAX_PATH];
    char Name[100];
    ULONG i;

    GetTempPathW(MAX_PATH, Temp);
    GetLongPathNameW(Temp, Temp, MAX_PATH);
    _snwprintf(Dir, ARRAYSIZE(Dir), L"%sreplace%lu", Temp, GetCurrentProcessId());
    CreateDirectoryW(Dir, NULL);
    wcscpy(A, Join(Dir, L"\\a.txt"));
    wcscpy(B, Join(Dir, L"\\b.txt"));
    wcscpy(C, Join(Dir, L"\\c.txt"));
    wcscpy(Below, Join(Dir, L"\\a.txt\\x"));
    wcscpy(Missing, Join(Dir, L"\\none.txt"));
    wcscpy(Folder, Join(Dir, L"\\folder"));
    CreateDirectoryW(Folder, NULL);

    Reset(); Replace("plain", A, B, NULL, 0);
    Reset(); Replace("backup", A, B, C, 0);
    ResetWithBackup(); Dacl(C, L"D:P(A;;FA;;;WD)"); Replace("backup exists", A, B, C, 0);
    ResetWithBackup(); SetFileAttributesW(C, FILE_ATTRIBUTE_READONLY); Replace("backup is read only", A, B, C, 0);
    Reset(); Dacl(A, Protected); Replace("permissions of the old file", A, B, NULL, 0);
    Reset(); Dacl(A, Protected); Replace("permissions of the old file, backup", A, B, C, 0);
    Reset(); Dacl(B, Protected); Replace("permissions of the new file", A, B, NULL, 0);
    PutStreams(); Replace("streams", A, B, NULL, 0);
    PutStreams(); Replace("streams, backup", A, B, C, 0);
    for (i = 0; i < ARRAYSIZE(Attributes); i++)
    {
        Reset(); SetFileAttributesW(A, Attributes[i]); sprintf(Name, "old attributes %lx", Attributes[i]); Replace(Name, A, B, C, 0);
        Reset(); SetFileAttributesW(B, Attributes[i]); sprintf(Name, "new attributes %lx", Attributes[i]); Replace(Name, A, B, C, 0);
    }
    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        Reset(); sprintf(Name, "flags %lx", Flags[i]); Replace(Name, A, B, C, Flags[i]);
    }
    for (i = 0; i < ARRAYSIZE(Accesses); i++)
    {
        sprintf(Name, "old file open for %s", Accesses[i].Name); ReplaceOpen(Name, A, Accesses[i].Access, C);
        sprintf(Name, "old file open for %s, no backup", Accesses[i].Name); ReplaceOpen(Name, A, Accesses[i].Access, NULL);
        sprintf(Name, "new file open for %s", Accesses[i].Name); ReplaceOpen(Name, B, Accesses[i].Access, C);
        sprintf(Name, "backup open for %s", Accesses[i].Name); ReplaceOpen(Name, C, Accesses[i].Access, C);
    }
    Reset(); Replace("onto itself", A, A, NULL, 0);
    Reset(); Replace("onto itself, backup", A, A, C, 0);
    Reset(); Replace("backup is the old file", A, B, A, 0);
    Reset(); Replace("backup is the new file", A, B, B, 0);
    Reset(); Replace("no old file", Missing, B, NULL, 0);
    Reset(); Replace("no old file, backup", Missing, B, C, 0);
    Reset(); Replace("no new file", A, Missing, NULL, 0);
    Reset(); Replace("no new file, backup", A, Missing, C, 0);
    Reset(); Replace("neither file", Missing, Missing, NULL, 0);
    Reset(); Replace("old is a folder", Folder, B, NULL, 0);
    Reset(); Replace("new is a folder", A, Folder, NULL, 0);
    Reset(); Replace("backup is a folder", A, B, Folder, 0);
    Reset(); Replace("old below a file", Below, B, NULL, 0);
    Reset(); Replace("new below a file", A, Below, NULL, 0);
    Reset(); Replace("backup below a file", A, B, Join(B, L"\\x"), 0);
    Reset(); Replace("backup in a missing folder", A, B, Join(Dir, L"\\none\\x"), 0);
    Reset(); Replace("old null", NULL, B, NULL, 0);
    Reset(); Replace("new null", A, NULL, NULL, 0);
    Reset(); Replace("old empty", L"", B, NULL, 0);
    Reset(); Replace("new empty", A, L"", NULL, 0);
    Reset(); Replace("backup empty", A, B, L"", 0);
    CALL("exclude", ReplaceFileW(A, B, NULL, 0, (PVOID)1, NULL));
    CALL("reserved", ReplaceFileW(A, B, NULL, 0, NULL, (PVOID)1));

    CALL("find a file", TryFind(L"\\a.txt"));
    CALL("find below a file", TryFind(L"\\a.txt\\x"));
    CALL("find all below a file", TryFind(L"\\a.txt\\*"));
    CALL("find deep below a file", TryFind(L"\\a.txt\\x\\y"));
    CALL("find a file with a slash", TryFind(L"\\a.txt\\"));
    CALL("find a missing file", TryFind(L"\\none"));
    CALL("find below a missing file", TryFind(L"\\none\\x"));
    CALL("find deep below a missing file", TryFind(L"\\none\\x\\y"));
    CALL("find a folder with a slash", TryFind(L"\\folder\\"));
    CALL("find a bad name", TryFind(L"\\a|b"));
    CALL("find below a bad name", TryFind(L"\\a|b\\x"));
    CALL("find a stream", TryFind(L"\\a.txt:one"));
    CALL("find wildcards", TryFind(L"\\?.t*"));
    CALL("find a bad name with a wildcard", TryFind(L"\\a|*"));
    CALL("find a stream with a wildcard", TryFind(L"\\*:one"));
    CALL("find a control character", TryFind(L"\\a\x01"));
    CALL("move below a file", MoveFileW(B, Below));
    CALL("move below itself", MoveFileW(B, Join(B, L"\\x")));
    CALL("move below a missing folder", MoveFileW(B, Join(Dir, L"\\none\\x")));
    CALL("move deep below a file", MoveFileW(B, Join(A, L"\\x\\y")));
    CALL("move folder below a file", MoveFileW(Folder, Below));
    CALL("move below a file, replace", MoveFileExW(B, Below, MOVEFILE_REPLACE_EXISTING));
    CALL("move below a file, copy", MoveFileExW(B, Below, MOVEFILE_COPY_ALLOWED));
    CALL("move to a file with a slash", MoveFileW(B, Join(A, L"\\")));
    CALL("move to a new name with a slash", MoveFileW(B, Join(Dir, L"\\new\\")));
    CALL("move from below a file", MoveFileW(Below, C));
    CALL("copy below a file", CopyFileW(B, Below, FALSE));
    CALL("create below a file", TryCreate(Below, GENERIC_WRITE, CREATE_ALWAYS));
    CALL("open below a file", TryCreate(Below, GENERIC_READ, OPEN_EXISTING));
    CALL("create folder below a file", CreateDirectoryW(Below, NULL));
    CALL("remove folder below a file", RemoveDirectoryW(Below));
    CALL("delete below a file", DeleteFileW(Below));
    CALL("attributes below a file", GetFileAttributesW(Below) != INVALID_FILE_ATTRIBUTES);
    CALL("hard link below a file", CreateHardLinkW(Below, B, NULL));
    CALL("hard link deep below a file", CreateHardLinkW(Join(A, L"\\x\\y"), B, NULL));
    CALL("remove a file as a folder", RemoveDirectoryW(A));

    Reset();
    DeleteFileW(A);
    DeleteFileW(B);
    RemoveDirectoryW(Folder);
    RemoveDirectoryW(Dir);
}
