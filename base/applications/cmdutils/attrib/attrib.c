/*
 * PROJECT:     LiberNT Attrib Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Show or change the attributes of files and folders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <winnls.h>

#include "resource.h"

#define ATTRIB_PATH_LENGTH 32768
#define ATTRIB_NAME_LENGTH (MAX_PATH + 1)
#define ATTRIB_FIELD_WIDTH 21
#define ATTRIB_SETTABLE (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | \
                         FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_OFFLINE | \
                         FILE_ATTRIBUTE_NOT_CONTENT_INDEXED | FILE_ATTRIBUTE_NO_SCRUB_DATA | \
                         FILE_ATTRIBUTE_PINNED | FILE_ATTRIBUTE_UNPINNED)

typedef struct _ATTRIB_LETTER
{
    WCHAR Letter;
    DWORD Flag;
} ATTRIB_LETTER;

typedef struct _ATTRIB_COLUMN
{
    DWORD Flag;
    WCHAR Letter;
    ULONG Column;
} ATTRIB_COLUMN;

typedef struct _ATTRIB_STATE
{
    DWORD Set;
    DWORD Clear;
    BOOL Recurse;
    BOOL Folders;
    BOOL Link;
    BOOL Exact;
    ULONG Matches;
    WCHAR Pattern[ATTRIB_NAME_LENGTH];
    WCHAR Path[ATTRIB_PATH_LENGTH];
} ATTRIB_STATE, *PATTRIB_STATE;

static const ATTRIB_LETTER Changeable[] =
{
    { L'R', FILE_ATTRIBUTE_READONLY },
    { L'A', FILE_ATTRIBUTE_ARCHIVE },
    { L'S', FILE_ATTRIBUTE_SYSTEM },
    { L'H', FILE_ATTRIBUTE_HIDDEN },
    { L'O', FILE_ATTRIBUTE_OFFLINE },
    { L'I', FILE_ATTRIBUTE_NOT_CONTENT_INDEXED },
    { L'X', FILE_ATTRIBUTE_NO_SCRUB_DATA },
    { L'P', FILE_ATTRIBUTE_PINNED },
    { L'U', FILE_ATTRIBUTE_UNPINNED },
};

static const ATTRIB_COLUMN Columns[] =
{
    { FILE_ATTRIBUTE_ARCHIVE, L'A', 0 },
    { FILE_ATTRIBUTE_SYSTEM, L'S', 3 },
    { FILE_ATTRIBUTE_HIDDEN, L'H', 4 },
    { FILE_ATTRIBUTE_READONLY, L'R', 5 },
    { FILE_ATTRIBUTE_OFFLINE, L'O', 7 },
    { FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, L'I', 8 },
    /* TODO: the V and B columns are not checked against Windows, as NTFS cannot carry either attribute */
    { FILE_ATTRIBUTE_INTEGRITY_STREAM, L'V', 10 },
    { FILE_ATTRIBUTE_NO_SCRUB_DATA, L'X', 11 },
    { FILE_ATTRIBUTE_PINNED, L'P', 13 },
    { FILE_ATTRIBUTE_UNPINNED, L'U', 14 },
    { FILE_ATTRIBUTE_STRICTLY_SEQUENTIAL, L'B', 16 },
};

C_ASSERT(ATTRIB_FIELD_WIDTH > 16);

static DWORD
LetterFlag(_In_ WCHAR Letter)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Changeable); ++Index)
    {
        if (towupper(Letter) == Changeable[Index].Letter)
            return Changeable[Index].Flag;
    }
    return 0;
}

static SIZE_T
AppendName(_Inout_ PATTRIB_STATE State, _In_ SIZE_T Length, _In_ PCWSTR Name)
{
    SIZE_T NameLength = wcslen(Name);

    assert(Length < ATTRIB_PATH_LENGTH);
    if (NameLength >= ATTRIB_PATH_LENGTH - Length)
        return 0;
    memcpy(State->Path + Length, Name, (NameLength + 1) * sizeof(WCHAR));
    return Length + NameLength;
}

static VOID
PrintEntry(_In_ DWORD Attributes, _In_ PCWSTR Path)
{
    WCHAR Field[ATTRIB_FIELD_WIDTH + 1];
    ULONG Index;

    for (Index = 0; Index < ATTRIB_FIELD_WIDTH; ++Index)
        Field[Index] = L' ';
    Field[ATTRIB_FIELD_WIDTH] = UNICODE_NULL;
    for (Index = 0; Index < ARRAYSIZE(Columns); ++Index)
    {
        assert(Columns[Index].Column < ATTRIB_FIELD_WIDTH);
        if (Attributes & Columns[Index].Flag)
            Field[Columns[Index].Column] = Columns[Index].Letter;
    }
    CmdPrint(STD_OUTPUT_HANDLE, L"%ls%ls\n", Field, Path);
}

static HANDLE
OpenEntry(_In_ PCWSTR Path, _In_ BOOL Link, _In_ DWORD Access)
{
    return CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS | (Link ? FILE_FLAG_OPEN_REPARSE_POINT : 0), NULL);
}

static DWORD
ReadAttributes(_In_ PATTRIB_STATE State, _In_ const WIN32_FIND_DATAW *Data)
{
    BY_HANDLE_FILE_INFORMATION Information;
    HANDLE Handle;
    DWORD Attributes = Data->dwFileAttributes;

    if (State->Link || !(Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return Attributes;
    Handle = OpenEntry(State->Path, FALSE, FILE_READ_ATTRIBUTES);
    /* FIXME: a link whose target cannot be opened shows the link's own attributes */
    if (Handle == INVALID_HANDLE_VALUE)
        return Attributes;
    if (GetFileInformationByHandle(Handle, &Information))
        Attributes = Information.dwFileAttributes;
    CloseHandle(Handle);
    return Attributes;
}

static BOOL
WriteAttributes(_In_ PATTRIB_STATE State, _In_ DWORD Attributes)
{
    FILE_BASIC_INFO Basic;
    HANDLE Handle;
    BOOL Success;
    DWORD Error;

    Handle = OpenEntry(State->Path, State->Link, FILE_WRITE_ATTRIBUTES);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(&Basic, sizeof(Basic));
    Basic.FileAttributes = Attributes ? Attributes : FILE_ATTRIBUTE_NORMAL;
    Success = SetFileInformationByHandle(Handle, FileBasicInfo, &Basic, sizeof(Basic));
    Error = GetLastError();
    CloseHandle(Handle);
    SetLastError(Error);
    return Success;
}

static VOID
HandleEntry(_In_ PATTRIB_STATE State, _In_ const WIN32_FIND_DATAW *Data)
{
    DWORD Attributes = ReadAttributes(State, Data);
    DWORD Named = State->Set | State->Clear;

    if (!Named)
    {
        PrintEntry(Attributes, State->Path);
        return;
    }
    if ((Attributes & FILE_ATTRIBUTE_HIDDEN) && !(Named & FILE_ATTRIBUTE_HIDDEN))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NOT_RESET_HIDDEN, State->Path);
        return;
    }
    if ((Attributes & FILE_ATTRIBUTE_SYSTEM) && !(Named & FILE_ATTRIBUTE_SYSTEM))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NOT_RESET_SYSTEM, State->Path);
        return;
    }
    /* FIXME: the report of a change the file system refuses is not checked against Windows */
    if (!WriteAttributes(State, ((Attributes & ~State->Clear) | State->Set) & ATTRIB_SETTABLE))
        CmdPrintSystemError(GetLastError());
}

static BOOL
IsDotName(_In_ PCWSTR Name)
{
    return !wcscmp(Name, L".") || !wcscmp(Name, L"..");
}

static BOOL
IsWanted(_In_ PATTRIB_STATE State, _In_ const WIN32_FIND_DATAW *Data)
{
    if (IsDotName(Data->cFileName))
        return FALSE;
    if (!(Data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return TRUE;
    return State->Folders || (State->Exact && !State->Recurse);
}

static VOID
ProcessFolder(_Inout_ PATTRIB_STATE State, _In_ SIZE_T Length)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    SIZE_T Next;

    /* Linked folders are entered too: as on Windows, only MAX_PATH bounds a cycle */
    if (State->Recurse && Length + 1 < MAX_PATH && AppendName(State, Length, L"*"))
    {
        Find = FindFirstFileW(State->Path, &Data);
        if (Find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || IsDotName(Data.cFileName))
                    continue;
                Next = AppendName(State, Length, Data.cFileName);
                if (Next && Next < MAX_PATH && AppendName(State, Next, L"\\"))
                    ProcessFolder(State, Next + 1);
            } while (FindNextFileW(Find, &Data));
            FindClose(Find);
        }
    }

    if (Length + wcslen(State->Pattern) >= MAX_PATH || !AppendName(State, Length, State->Pattern))
        return;
    Find = FindFirstFileW(State->Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!IsWanted(State, &Data) || Length + wcslen(Data.cFileName) >= MAX_PATH ||
            !AppendName(State, Length, Data.cFileName))
            continue;
        State->Matches++;
        HandleEntry(State, &Data);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static BOOL
ParseArguments(_Inout_ PATTRIB_STATE State, _In_ int Count, _In_reads_(Count) PWSTR *Arguments,
               _Out_ PCWSTR *Typed, _Out_ PBOOL Help)
{
    int Index;

    *Typed = NULL;
    *Help = FALSE;
    for (Index = 1; Index < Count; ++Index)
    {
        PCWSTR Argument = Arguments[Index];

        if (Argument[0] == L'+' || Argument[0] == L'-')
        {
            DWORD Flag = Argument[1] && !Argument[2] ? LetterFlag(Argument[1]) : 0;

            if (!Flag)
            {
                CmdPrintResource(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Argument);
                return FALSE;
            }
            /* TODO: +X and -X given together are not checked against Windows; the later one wins */
            if (Argument[0] == L'+')
            {
                State->Set |= Flag;
                State->Clear &= ~Flag;
            }
            else
            {
                State->Clear |= Flag;
                State->Set &= ~Flag;
            }
        }
        else if (Argument[0] == L'/')
        {
            if (!wcscmp(Argument + 1, L"?"))
            {
                *Help = TRUE;
                return TRUE;
            }
            if (!_wcsicmp(Argument + 1, L"S"))
                State->Recurse = TRUE;
            else if (!_wcsicmp(Argument + 1, L"D"))
                State->Folders = TRUE;
            else if (!_wcsicmp(Argument + 1, L"L"))
                State->Link = TRUE;
            else
            {
                CmdPrintResource(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Argument);
                return FALSE;
            }
        }
        else if (*Typed || wcslen(Argument) >= MAX_PATH)
        {
            CmdPrintResource(STD_OUTPUT_HANDLE, IDS_PARAMETER_FORMAT);
            return FALSE;
        }
        else
        {
            *Typed = Argument;
        }
    }
    return TRUE;
}

static BOOL
IsRelativePath(_In_ PCWSTR Path)
{
    if (Path[0] == L'\\' || Path[0] == L'/')
        return FALSE;
    return !(Path[0] && Path[1] == L':');
}

static BOOL
FitsSearchPath(_In_ PATTRIB_STATE State, _In_ PCWSTR Typed)
{
    DWORD Length;

    /* TODO: drive-relative and root-relative paths are not checked against Windows; only their own length counts */
    if (!IsRelativePath(Typed))
        return wcslen(Typed) < MAX_PATH;
    Length = GetCurrentDirectoryW(ATTRIB_PATH_LENGTH, State->Path);
    if (!Length || Length >= ATTRIB_PATH_LENGTH)
        return FALSE;
    if (State->Path[Length - 1] != L'\\')
        Length++;
    return Length + wcslen(Typed) < MAX_PATH;
}

static VOID
RunAttrib(_Inout_ PATTRIB_STATE State, _In_ PCWSTR Typed)
{
    PWSTR FilePart = NULL;
    DWORD Length;
    SIZE_T Folder;
    DWORD Attributes;

    if (!FitsSearchPath(State, Typed))
        return;
    Length = GetFullPathNameW(Typed, ATTRIB_PATH_LENGTH, State->Path, &FilePart);
    if (!Length || Length >= ATTRIB_PATH_LENGTH)
    {
        CmdPrintSystemError(Length ? ERROR_FILENAME_EXCED_RANGE : GetLastError());
        return;
    }
    /* TODO: a path that ends with a separator is not checked against Windows; it stands for all its entries */
    if (!FilePart || !*FilePart)
        FilePart = State->Path + Length;
    if (wcslen(FilePart) >= ARRAYSIZE(State->Pattern))
    {
        CmdPrintSystemError(ERROR_FILENAME_EXCED_RANGE);
        return;
    }
    wcscpy(State->Pattern, *FilePart ? FilePart : L"*");
    State->Exact = !wcspbrk(State->Pattern, L"*?");
    Folder = FilePart - State->Path;
    assert(Folder > 0);
    assert(State->Path[Folder - 1] == L'\\');

    State->Path[Folder] = UNICODE_NULL;
    Attributes = GetFileAttributesW(State->Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        if (Folder > 3)
            State->Path[Folder - 1] = UNICODE_NULL;
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_PATH_NOT_FOUND, State->Path);
        return;
    }

    ProcessFolder(State, Folder);
    if (!State->Matches)
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FILE_NOT_FOUND, Typed);
}

int
wmain(int argc, WCHAR **argv)
{
    PATTRIB_STATE State;
    PCWSTR Typed;
    BOOL Help;

    CmdSetOutputCodePage(CP_ACP);
    State = calloc(1, sizeof(*State));
    if (!State)
    {
        CmdPrintSystemError(ERROR_NOT_ENOUGH_MEMORY);
        return 1;
    }
    if (ParseArguments(State, argc, argv, &Typed, &Help))
    {
        if (Help)
            CmdPrintResource(STD_OUTPUT_HANDLE, IDS_HELP);
        else
            RunAttrib(State, Typed ? Typed : L"*");
    }
    free(State);
    return 0;
}
