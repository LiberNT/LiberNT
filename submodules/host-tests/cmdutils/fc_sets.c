/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the FC file set walk with controlled enumeration results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef void VOID;
typedef int BOOL;
typedef void *HANDLE;
typedef uint32_t DWORD, ULONG;
typedef int32_t LONG;
typedef wchar_t WCHAR;
typedef const wchar_t *PCWSTR;

#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define ERROR_ACCESS_DENIED 5
#define ERROR_NO_MORE_FILES 18
#define STD_ERROR_HANDLE 2
#define IDS_OUT_OF_MEMORY 1
#define IDS_CANT_OPEN 2
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

typedef struct _WIN32_FIND_DATAW
{
    DWORD dwFileAttributes;
    WCHAR cFileName[260];
} WIN32_FIND_DATAW;

typedef struct _CASE
{
    const char *Name;
    ULONG Entries;
    BOOL Directory;
    int Pair;
    DWORD Stop;
    int Result;
    ULONG Pairs;
} CASE;

struct _FC_OPTIONS;

static WCHAR Upper1[64], Upper2[64];
static const CASE *Current;
static ULONG Listed, Compared, Closed, Printed;
static DWORD LastError;
static HANDLE const Handle = (HANDLE)(intptr_t)0x1234;

static BOOL
CopyUpper(WCHAR *Target, PCWSTR Source, size_t Length)
{
    CHECK(Length < 64);
    wmemcpy(Target, Source, Length);
    Target[Length] = 0;
    return TRUE;
}

static BOOL
HasWildcard(PCWSTR Name)
{
    return wcschr(Name, L'*') != NULL;
}

static BOOL
IsDevice(PCWSTR Name)
{
    (void)Name;
    return FALSE;
}

static size_t
FolderLength(PCWSTR Name)
{
    (void)Name;
    return 0;
}

static VOID
Fill(WIN32_FIND_DATAW *Data)
{
    Data->dwFileAttributes = Current->Directory && Listed == 0 ? FILE_ATTRIBUTE_DIRECTORY : 0;
    swprintf(Data->cFileName, 260, L"f%u.txt", (unsigned)Listed);
    ++Listed;
}

static HANDLE
FindFirstFileW(PCWSTR Name, WIN32_FIND_DATAW *Data)
{
    CHECK(!wcscmp(Name, L"*.txt"));
    Fill(Data);
    return Handle;
}

static BOOL
FindNextFileW(HANDLE Find, WIN32_FIND_DATAW *Data)
{
    CHECK(Find == Handle);
    if (Listed < Current->Entries)
    {
        Fill(Data);
        return TRUE;
    }
    LastError = Current->Stop;
    return FALSE;
}

static DWORD
GetLastError(VOID)
{
    return LastError;
}

static BOOL
FindClose(HANDLE Find)
{
    CHECK(Find == Handle);
    ++Closed;
    return TRUE;
}

static VOID
Print(DWORD Stream, ULONG Id, ...)
{
    CHECK(Stream == STD_ERROR_HANDLE);
    (void)Id;
    ++Printed;
}

static int
ComparePair(struct _FC_OPTIONS *Options, const WIN32_FIND_DATAW *First, size_t Prefix1)
{
    (void)Options;
    (void)Prefix1;
    CHECK(!(First->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
    ++Compared;
    return Current->Pair;
}

#include "fc_sets.h"

int
main(void)
{
    static const CASE Cases[] =
    {
        { "one file, end of the set", 1, FALSE, FC_SAME, ERROR_NO_MORE_FILES, FC_SAME, 1 },
        { "two files, end of the set", 2, FALSE, FC_DIFFERENT, ERROR_NO_MORE_FILES, FC_DIFFERENT, 2 },
        { "one file, then a failure", 1, FALSE, FC_SAME, ERROR_ACCESS_DENIED, FC_FAILED, 1 },
        { "one difference, then a failure", 1, FALSE, FC_DIFFERENT, ERROR_ACCESS_DENIED, FC_DIFFERENT | FC_FAILED, 1 },
        { "a folder, a file, then a failure", 2, TRUE, FC_SAME, ERROR_ACCESS_DENIED, FC_FAILED, 1 },
    };
    FC_OPTIONS Options;
    int Failures = 0;
    ULONG Index;

    memset(&Options, 0, sizeof(Options));
    Options.Names[0] = L"*.txt";
    Options.Names[1] = L"*.bak";
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
    {
        int Result;

        Current = &Cases[Index];
        Listed = Compared = Closed = Printed = 0;
        LastError = 0;
        Result = CompareSets(&Options);
        if (Result != Current->Result || Compared != Current->Pairs || Closed != 1 || Printed)
        {
            fprintf(stderr, "%s: result %d, %u pairs, closed %u times, %u messages\n", Current->Name, Result,
                    (unsigned)Compared, (unsigned)Closed, (unsigned)Printed);
            ++Failures;
        }
    }
    return Failures != 0;
}
