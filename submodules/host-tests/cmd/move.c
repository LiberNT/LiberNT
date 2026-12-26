/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Control the directory results seen by MOVE before any file is moved
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE (-1)
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define FILE_ATTRIBUTE_DIRECTORY 16
#define MOVEFILE_COPY_ALLOWED 2
#define NO_ERROR 0
#define ERROR_INVALID_FUNCTION 1
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_NO_MORE_FILES 18
#define ERROR_INVALID_NAME 123
#define ERROR_FILENAME_EXCED_RANGE 206
#define WCMD_LNT_MOVEMULTIPLE 1001
#define WCMD_LNT_NOFILEFOUND 1002
#define WCMD_LNT_SYNTAXERR 1003
#define WCMD_LNT_FILESMOVED 1004
#define WCMD_LNT_DIRSMOVED 1005
#define FAILED(hr) ((hr) < 0)

typedef int BOOL, HANDLE, RETURN_CODE;
typedef unsigned DWORD;
typedef wchar_t WCHAR;
typedef struct { DWORD dwFileAttributes; WCHAR cFileName[MAX_PATH]; } WIN32_FIND_DATAW;

enum { Changed, Interrupted, TwoSources, Directory, NoMemory };
static WCHAR param1[] = L"*.log", param2[] = L"out";
static int Case, Searches, Closes, Moves, Allocations, Live, errorlevel;
static DWORD Error, Report;

static void *
Allocate(size_t Size)
{
    if (++Allocations == 2 && Case == NoMemory)
        return NULL;
    ++Live;
    return malloc(Size);
}

static void
Release(void *Entry)
{
    if (Entry)
        --Live;
    free(Entry);
}

static BOOL
WCMD_get_fullpath(const WCHAR *Name, size_t Size, WCHAR *Path, WCHAR **Part)
{
    CHECK(wcslen(Name) < Size);
    wcscpy(Path, Name);
    if (Part)
        *Part = Path;
    return TRUE;
}

static HANDLE
FindFirstFileW(const WCHAR *Pattern, WIN32_FIND_DATAW *Data)
{
    ++Searches;
    Data->dwFileAttributes = 0;
    wcscpy(Data->cFileName, L"a.log");
    return Searches;
}

static BOOL
FindNextFileW(HANDLE Search, WIN32_FIND_DATAW *Data)
{
    if (Case == Interrupted)
    {
        Error = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    if ((Case != Changed || Search > 1) && Data->cFileName[0] == L'a')
    {
        wcscpy(Data->cFileName, L"b.log");
        return TRUE;
    }
    Error = ERROR_NO_MORE_FILES;
    return FALSE;
}

static BOOL
WCMD_move_force(void)
{
    return FALSE;
}

static BOOL
WCMD_move_one(const WCHAR *Source, const WCHAR *Dest, DWORD Flags, BOOL List, BOOL *Force, BOOL *Skipped)
{
    CHECK(Flags == MOVEFILE_COPY_ALLOWED);
    CHECK(List);
    CHECK(!*Force);
    CHECK(!wcscmp(Source, Moves ? L"b.log" : L"a.log"));
    if (Case >= Directory)
        CHECK(!wcscmp(Dest, Moves ? L"out\\b.log" : L"out\\a.log"));
    else
        CHECK(!wcscmp(Dest, L"out"));
    *Skipped = FALSE;
    ++Moves;
    return TRUE;
}

#define lstrlenW wcslen
#define lstrcpyW wcscpy
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define GetFileAttributesW(path) (Case >= Directory ? FILE_ATTRIBUTE_DIRECTORY : INVALID_FILE_ATTRIBUTES)
#define GetLastError() Error
#define FindClose(handle) do { ++Closes; Error = 0; } while (0)
#define WCMD_print_system_message(code) (Report = (code))
#define WCMD_output_stderr(message) (Report = (message))
#define WCMD_LoadMessage(id) (id)
#define WCMD_output_asis(text) ((void)0)
#define WCMD_output(id, count) CHECK((id) == WCMD_LNT_FILESMOVED && (count) == (DWORD)Moves)
#define StringCchPrintfW(dst, size, fmt, a, b) swprintf(dst, size, !wcscmp(fmt, L"%s%s") ? L"%ls%ls" : L"%ls\\%ls", a, b)
#define StringCchCopyW(dst, size, value) swprintf(dst, size, L"%ls", value)
#define malloc Allocate
#define free Release
#include "move.h"

int
main(void)
{
    int Failures = 0;

    for (Case = Changed; Case <= NoMemory; ++Case)
    {
        static const DWORD Expected[] = { 0, ERROR_ACCESS_DENIED, WCMD_LNT_MOVEMULTIPLE, 0, ERROR_NOT_ENOUGH_MEMORY };
        int Status;

        Searches = Closes = Moves = Allocations = Live = 0;
        Error = Report = 0;
        Status = WCMD_move();
        if (Searches != 1 || Closes != 1 || Live || Report != Expected[Case] ||
            Status != !!Expected[Case] || Moves != (Case == Changed ? 1 : Case == Directory ? 2 : 0))
        {
            fprintf(stderr, "case %d: searches %d, closes %d, moves %d, live %d, error %u, exit %d\n",
                    Case, Searches, Closes, Moves, Live, Report, Status);
            ++Failures;
        }
    }
    return Failures;
}
