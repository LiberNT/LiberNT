/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Control the directory results seen by MOVE before any file is moved
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

static void *Allocate(size_t Size);
static void Release(void *Entry);

#define malloc Allocate
#define free Release
#include "base/shell/cmd/builtins.c"
#undef malloc
#undef free
#include <hostwine.h>

enum { Changed, Interrupted, TwoSources, Directory, NoMemory };
WCHAR quals[MAXSTRING], param1[MAXSTRING], param2[MAXSTRING];
int errorlevel;
struct batch_context *context;
static int Case, Searches, Closes, Moves, Allocations, Live, Reports, Listed;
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

BOOL
WCMD_get_fullpath(const WCHAR *Name, SIZE_T Size, WCHAR *Path, WCHAR **Part)
{
    HOST_CHECK(wcslen(Name) < Size);
    wcscpy(Path, Name);
    if (Part)
        *Part = Path;
    return TRUE;
}

HANDLE WINAPI
FindFirstFileW(LPCWSTR Pattern, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(!wcscmp(Pattern, L"*.log"));
    ++Searches;
    Data->dwFileAttributes = 0;
    wcscpy(Data->cFileName, L"a.log");
    return (HANDLE)(ULONG_PTR)Searches;
}

BOOL WINAPI
FindNextFileW(HANDLE Search, LPWIN32_FIND_DATAW Data)
{
    if (Case == Interrupted)
    {
        Error = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    if ((Case != Changed || Search != (HANDLE)1) && Data->cFileName[0] == L'a')
    {
        wcscpy(Data->cFileName, L"b.log");
        return TRUE;
    }
    Error = ERROR_NO_MORE_FILES;
    return FALSE;
}

BOOL WINAPI
FindClose(HANDLE Search)
{
    ++Closes;
    Error = 0;
    return TRUE;
}

BOOL WINAPI
MoveFileExW(LPCWSTR Source, LPCWSTR Dest, DWORD Flags)
{
    HOST_CHECK(Flags == MOVEFILE_COPY_ALLOWED);
    HOST_CHECK(!wcscmp(Source, Moves ? L"b.log" : L"a.log"));
    if (Case >= Directory)
        HOST_CHECK(!wcscmp(Dest, Moves ? L"out\\b.log" : L"out\\a.log"));
    else
        HOST_CHECK(!wcscmp(Dest, L"out"));
    ++Moves;
    return TRUE;
}

DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    return Case >= Directory && !wcscmp(Path, L"out") ? FILE_ATTRIBUTE_DIRECTORY : INVALID_FILE_ATTRIBUTES;
}

DWORD WINAPI GetLastError(void) { return Error; }
DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Value, DWORD Size) { return 0; }
WCHAR *WCMD_LoadMessage(UINT Id) { return (WCHAR *)(ULONG_PTR)Id; }

DWORD WINAPI
FormatMessageW(DWORD Flags, LPCVOID Source, DWORD Id, DWORD Language, LPWSTR Buffer, DWORD Size, va_list *Arguments)
{
    Report = Id;
    ++Reports;
    return 0;
}

RETURN_CODE WCMD_output_flush(void) { return NO_ERROR; }
HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }

RETURN_CODE
WCMD_output_asis(const WCHAR *Text)
{
    if (!wcscmp(Text, Listed ? L"b.log" : L"a.log"))
        ++Listed;
    else
        HOST_CHECK(!wcscmp(Text, L"\r\n"));
    return NO_ERROR;
}

RETURN_CODE
WCMD_output_asis_stderr(const WCHAR *Text)
{
    return NO_ERROR;
}

void WINAPIV
WCMD_output_stderr(const WCHAR *Message, ...)
{
    Report = (DWORD)(ULONG_PTR)Message;
    ++Reports;
}

void WINAPIV
WCMD_output(const WCHAR *Message, ...)
{
    va_list Arguments;

    va_start(Arguments, Message);
    HOST_CHECK(Message == (const WCHAR *)WCMD_LNT_FILESMOVED && va_arg(Arguments, DWORD) == (DWORD)Moves);
    va_end(Arguments);
}

int
main(void)
{
    static const DWORD Expected[] = { 0, ERROR_ACCESS_DENIED, WCMD_LNT_MOVEMULTIPLE, 0, ERROR_NOT_ENOUGH_MEMORY };

    for (Case = Changed; Case <= NoMemory; ++Case)
    {
        int Status;

        Searches = Closes = Moves = Allocations = Live = Reports = Listed = 0;
        Error = Report = 0;
        wcscpy(param1, L"*.log");
        wcscpy(param2, L"out");
        Status = WCMD_move();
        HOST_CHECK_MSG(Searches == 1 && Closes == 1, "case %d: %d searches, %d closes", Case, Searches, Closes);
        HOST_CHECK_MSG(!Live, "case %d: %d names left", Case, Live);
        HOST_CHECK_MSG(Report == Expected[Case] && Reports == !!Expected[Case], "case %d: error %u, %d reports", Case, (unsigned)Report, Reports);
        HOST_CHECK_MSG(Status == !!Expected[Case] && errorlevel == Status, "case %d: exit %d", Case, Status);
        HOST_CHECK_MSG(Moves == (Case == Changed ? 1 : Case == Directory ? 2 : 0) && Listed == Moves, "case %d: %d moves", Case, Moves);
    }
    return HOST_CHECK_DONE();
}
