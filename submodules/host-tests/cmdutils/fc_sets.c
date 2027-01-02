/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the FC file set walk with controlled enumeration results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

static void *MoveLines(void *Target, const void *Source, size_t Size);

#undef memmove
#define memmove MoveLines
#include "base/applications/cmdutils/fc/fc.c"
#undef memmove
#include <hostcheck.h>

#define SEARCH ((HANDLE)(ULONG_PTR)0x1234)
#define PARTNER ((HANDLE)(ULONG_PTR)0x5678)
#define OUTPUT ((HANDLE)(ULONG_PTR)0x9ABC)

typedef struct _CASE
{
    const char *Name;
    ULONG Entries;
    BOOL Directory;
    BOOL Differ;
    DWORD Stop;
    int Result;
    ULONG Pairs;
} CASE;

typedef struct _OPENED
{
    BOOL Open;
    BOOL Partner;
    BOOL Read;
} OPENED;

static const CASE *Current;
static ULONG Listed, Compared, Closed, Moves, HandlesClosed[2];
static DWORD LastError;
static OPENED Opened[2];

static void *
MoveLines(void *Target, const void *Source, size_t Size)
{
    HOST_CHECK(Target && Source);
    ++Moves;
    return memmove(Target, Source, Size);
}

static void
FillEntry(LPWIN32_FIND_DATAW Data)
{
    static const WCHAR Name[] = L"f0.txt";

    memset(Data, 0, sizeof(*Data));
    Data->dwFileAttributes = Current->Directory && Listed == 0 ? FILE_ATTRIBUTE_DIRECTORY : 0;
    memcpy(Data->cFileName, Name, sizeof(Name));
    Data->cFileName[1] = (WCHAR)(L'0' + Listed);
    ++Listed;
}

HANDLE WINAPI
FindFirstFileW(LPCWSTR Name, LPWIN32_FIND_DATAW Data)
{
    if (!wcscmp(Name, L"*.txt"))
    {
        FillEntry(Data);
        return SEARCH;
    }
    HOST_CHECK(wcsstr(Name, L".BAK") != NULL && !wcschr(Name, L'*'));
    memset(Data, 0, sizeof(*Data));
    return PARTNER;
}

BOOL WINAPI
FindNextFileW(HANDLE Find, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(Find == SEARCH);
    if (Listed < Current->Entries)
    {
        FillEntry(Data);
        return TRUE;
    }
    LastError = Current->Stop;
    return FALSE;
}

BOOL WINAPI
FindClose(HANDLE Find)
{
    if (Find == SEARCH)
        ++Closed;
    else
        HOST_CHECK(Find == PARTNER);
    LastError = ERROR_SUCCESS;
    return TRUE;
}

HANDLE WINAPI
CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    ULONG Index = Opened[0].Open;

    HOST_CHECK(Access == GENERIC_READ && Disposition == OPEN_EXISTING && !Opened[Index].Open);
    Opened[Index].Open = TRUE;
    Opened[Index].Partner = wcsstr(Name, L".BAK") != NULL;
    Opened[Index].Read = FALSE;
    HOST_CHECK(Opened[Index].Partner == (Index == 1));
    if (Index)
        ++Compared;
    return &Opened[Index];
}

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    OPENED *Entry = File;

    HOST_CHECK(Entry->Open && Size >= 3);
    *Read = 0;
    if (!Entry->Read)
    {
        memcpy(Buffer, Entry->Partner && Current->Differ ? "b\r\n" : "a\r\n", 3);
        *Read = 3;
    }
    Entry->Read = TRUE;
    return TRUE;
}

BOOL WINAPI
CloseHandle(HANDLE File)
{
    if (File == &HandlesClosed[0] || File == &HandlesClosed[1])
    {
        ++*(ULONG *)File;
        return TRUE;
    }
    HOST_CHECK(File == &Opened[0] || File == &Opened[1]);
    HOST_CHECK(((OPENED *)File)->Open);
    ((OPENED *)File)->Open = FALSE;
    return TRUE;
}

BOOL WINAPI
WriteFile(HANDLE Handle, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Handle == OUTPUT);
    *Written = Size;
    return TRUE;
}

INT WINAPI
WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Text, INT Length, LPSTR Buffer, INT Capacity, LPCSTR Default, LPBOOL Used)
{
    INT Index;

    HOST_CHECK(Length <= Capacity);
    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = (CHAR)Text[Index];
    return Length;
}

INT WINAPI
MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Buffer, INT Capacity)
{
    INT Index;

    HOST_CHECK(Length <= Capacity);
    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = (UCHAR)Text[Index];
    return Length;
}

DWORD WINAPI
CharUpperBuffW(LPWSTR Text, DWORD Length)
{
    DWORD Index;

    for (Index = 0; Index < Length; ++Index)
        if (Text[Index] >= L'a' && Text[Index] <= L'z')
            Text[Index] -= L'a' - L'A';
    return Length;
}

HANDLE WINAPI GetStdHandle(DWORD Id) { HOST_CHECK(Id == STD_OUTPUT_HANDLE); return OUTPUT; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return FALSE; }
DWORD WINAPI GetFileType(HANDLE File) { return FILE_TYPE_DISK; }
DWORD WINAPI GetLastError(void) { return LastError; }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return NULL; }
UINT WINAPI GetOEMCP(void) { return 437; }
BOOL WINAPI GetCPInfo(UINT Page, LPCPINFO Info) { Info->MaxCharSize = 1; return TRUE; }
INT WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, INT Size) { Buffer[0] = L'm'; Buffer[1] = 0; return 1; }

static VOID
TestCleanup(VOID)
{
    PFC_FILE File = &Files[0];
    PFC_LINE Last;

    File->Handle = &HandlesClosed[0];
    Files[1].Handle = &HandlesClosed[1];
    CloseFiles();
    HOST_CHECK(!Moves && HandlesClosed[0] == 1 && HandlesClosed[1] == 1);
    HOST_CHECK(File->Handle == INVALID_HANDLE_VALUE && Files[1].Handle == INVALID_HANDLE_VALUE);
    File->Handle = &HandlesClosed[0];
    CloseFiles();
    HOST_CHECK(!Moves && HandlesClosed[0] == 2 && HandlesClosed[1] == 1);

    File->Lines = calloc(2, sizeof(*File->Lines));
    HOST_CHECK(File->Lines);
    File->Lines[0] = calloc(1, sizeof(FC_LINE));
    File->Lines[1] = Last = calloc(1, sizeof(FC_LINE));
    HOST_CHECK(File->Lines[0] && Last);
    File->Count = 2;
    DropLines(File, 0);
    HOST_CHECK(!Moves && File->Count == 2 && File->Lines[1] == Last);
    DropLines(File, 1);
    HOST_CHECK(Moves == 1 && File->Count == 1 && File->Lines[0] == Last);
    CloseFiles();
    HOST_CHECK(!File->Count && !File->Lines && HandlesClosed[0] == 2 && HandlesClosed[1] == 1);
}

int
main(void)
{
    static const CASE Cases[] =
    {
        { "one file, end of the set", 1, FALSE, FALSE, ERROR_NO_MORE_FILES, FC_SAME, 1 },
        { "two files, end of the set", 2, FALSE, TRUE, ERROR_NO_MORE_FILES, FC_DIFFERENT, 2 },
        { "one file, then a failure", 1, FALSE, FALSE, ERROR_ACCESS_DENIED, FC_FAILED, 1 },
        { "one difference, then a failure", 1, FALSE, TRUE, ERROR_ACCESS_DENIED, FC_DIFFERENT | FC_FAILED, 1 },
        { "a folder, a file, then a failure", 2, TRUE, FALSE, ERROR_ACCESS_DENIED, FC_FAILED, 1 },
    };
    FC_OPTIONS Options;
    ULONG Index;

    LoadOemTable();
    TestCleanup();
    memset(&Options, 0, sizeof(Options));
    Options.Buffer = FC_DEFAULT_BUFFER;
    Options.Match = FC_DEFAULT_MATCH;
    Options.Names[0] = L"*.txt";
    Options.Names[1] = L"*.bak";
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
    {
        int Result;

        Current = &Cases[Index];
        Listed = Compared = Closed = 0;
        LastError = 0;
        Result = CompareSets(&Options);
        HOST_CHECK_MSG(Result == Current->Result && Compared == Current->Pairs, "%s: result %d, %u pairs", Current->Name,
                       Result, (unsigned)Compared);
        HOST_CHECK_MSG(Closed == 1 && !Opened[0].Open && !Opened[1].Open, "%s: closed %u times", Current->Name, (unsigned)Closed);
    }
    return HOST_CHECK_DONE();
}
