/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the error dir reports when the volume under a letter cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define MAXSTRING 8192
#define NO_ERROR 0
#define ERROR_INVALID_FUNCTION 1
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_INVALID_PARAMETER 87
#define ERROR_PATH_NOT_FOUND 3
#define STATUS_CONTROL_C_EXIT ((RETURN_CODE)0xC0000135)
#define FILE_ATTRIBUTE_DIRECTORY 16
#define FILE_ATTRIBUTE_HIDDEN 2
#define FILE_ATTRIBUTE_SYSTEM 4
#define FILE_ATTRIBUTE_READONLY 1
#define FILE_ATTRIBUTE_ARCHIVE 32
#define INVALID_FILE_ATTRIBUTES ((DWORD)0xffffffff)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define WCMD_VOLUMELABEL 1
#define WCMD_VOLUMENOLABEL 2
#define WCMD_VOLUMESERIALNO 3
#define HIWORD(l) ((WORD)((((DWORD)(l)) >> 16) & 0xffff))
#define LOWORD(l) ((WORD)((DWORD)(l) & 0xffff))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

typedef int BOOL, HANDLE, RETURN_CODE;
typedef unsigned short WORD;
typedef unsigned DWORD, ULONG;
typedef unsigned long long ULONGLONG;
typedef wchar_t WCHAR;

typedef struct
{
    struct { short X, Y; } dwSize;
} CONSOLE_SCREEN_BUFFER_INFO;

typedef struct _DIRECTORY_STACK
{
    struct _DIRECTORY_STACK *next;
    WCHAR *dirName;
    WCHAR *fileName;
} DIRECTORY_STACK;

typedef enum _DISPLAYTIME
{
    Creation = 0,
    Access,
    Written
} DISPLAYTIME;

typedef enum _DISPLAYORDER
{
    Unspecified = 0,
    Name,
    Extension,
    Size,
    Date
} DISPLAYORDER;

static WCHAR quals[MAXSTRING];
static int file_total, dir_total, max_width;
static ULONGLONG byte_total;
static DISPLAYTIME dirTime;
static DISPLAYORDER dirOrder;
static BOOL orderReverse, orderGroupDirs, orderGroupDirsReverse, orderByCol;
static BOOL paged_mode, recurse, wide, bare, lower, shortname, usernames, separator;
static ULONG showattrs, attrsbits;
static int errorlevel;

/* Test state: CaseVol decides whether GetVolumeInformationW succeeds */
static int CaseVol, ErrorPrinted, ListCalls, TrailerCalls, Allocations, Live;
static DWORD LastError;

static void *
Allocate(size_t Size)
{
    ++Allocations;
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

static WCHAR *
DuplicateString(const WCHAR *Str)
{
    size_t Len = wcslen(Str);
    WCHAR *Copy = Allocate((Len + 1) * sizeof(WCHAR));
    wmemcpy(Copy, Str, Len + 1);
    return Copy;
}

static void *
xalloc(size_t Size)
{
    return Allocate(Size);
}

static WCHAR *
xstrdupW(const WCHAR *Str)
{
    return DuplicateString(Str);
}

static inline BOOL
ends_with_backslash(const WCHAR *Path)
{
    size_t Len = wcslen(Path);
    return Len > 0 && Path[Len - 1] == L'\\';
}

static void
wcsupr(WCHAR *Str)
{
    WCHAR *P;
    for (P = Str; *P; P++)
        *P = towupper(*P);
}

static void
_wsplitpath(const WCHAR *Path, WCHAR *Drive, WCHAR *Dir, WCHAR *File, WCHAR *Ext)
{
    (void)Path;
    (void)Drive;
    (void)Dir;
    (void)File;
    (void)Ext;
}

static DWORD
GetEnvironmentVariableW(const WCHAR *Name, WCHAR *Buffer, DWORD Size)
{
    (void)Name;
    (void)Buffer;
    (void)Size;
    return 0; /* no DIRCMD and no per-drive environment variable */
}

static BOOL
GetCurrentDirectoryW(DWORD BufferLength, WCHAR *Buffer)
{
    CHECK(BufferLength >= MAX_PATH);
    wcscpy(Buffer, L"Q:");
    return TRUE;
}

static BOOL
GetVolumeInformationW(const WCHAR *RootPath, WCHAR *VolumeLabel, DWORD LabelSize,
                      DWORD *VolumeSerial, DWORD *MaxNameLength, DWORD *FileSystemFlags,
                      WCHAR *FileSystemName, DWORD NameSize)
{
    (void)RootPath;
    (void)LabelSize;
    (void)MaxNameLength;
    (void)FileSystemFlags;
    (void)FileSystemName;
    (void)NameSize;
    VolumeLabel[0] = L'\0';
    if (!CaseVol)
        LastError = ERROR_PATH_NOT_FOUND;
    else
        *VolumeSerial = 0x12345678;
    return CaseVol;
}

static DWORD
GetFileAttributesW(const WCHAR *Path)
{
    (void)Path;
    return INVALID_FILE_ATTRIBUTES;
}

static HANDLE
GetStdHandle(DWORD Which)
{
    (void)Which;
    return 0;
}

static BOOL
GetConsoleScreenBufferInfo(HANDLE Console, CONSOLE_SCREEN_BUFFER_INFO *Info)
{
    (void)Console;
    (void)Info;
    return FALSE;
}

static void
WCMD_print_error(void)
{
    ++ErrorPrinted;
}

static void
WCMD_output(const WCHAR *Format, ...)
{
    (void)Format;
}

static void
WCMD_dir_trailer(const WCHAR *Path)
{
    (void)Path;
    ++TrailerCalls;
}

static RETURN_CODE
WCMD_list_directory(DIRECTORY_STACK *Input, int Level, DIRECTORY_STACK **Output)
{
    (void)Input;
    (void)Level;
    ++ListCalls;
    *Output = NULL;
    return NO_ERROR;
}

static WCHAR *
WCMD_parameter(WCHAR *S, int Index, WCHAR **Start, BOOL Raw, BOOL WholeCmdLine)
{
    (void)S;
    (void)Index;
    (void)Raw;
    (void)WholeCmdLine;
    *Start = NULL; /* no parameter: dir inserts its default '*' entry */
    return NULL;
}

static BOOL
WCMD_get_fullpath(const WCHAR *In, size_t OutSize, WCHAR *Out, WCHAR **Start)
{
    (void)In;
    (void)OutSize;
    (void)Out;
    (void)Start;
    return TRUE;
}

static void
init_date_format(void)
{
}

static void
init_time_format(void)
{
}

static void
WCMD_enter_paged_mode(const void *Unused)
{
    (void)Unused;
}

static void
WCMD_leave_paged_mode(void)
{
}

#define lstrlenW wcslen
#define lstrcpyW wcscpy
#define lstrcatW wcscat
#define lstrcmpW wcscmp
#define SetLastError(Value) ((void)(Value))
#define WCMD_output_asis(Message) ((RETURN_CODE)NO_ERROR)
#define WCMD_LoadMessage(Id) ((const WCHAR *)(size_t)(Id))
#define wsprintfW(Dst, Format, ...) ((void)(Dst), (void)(Format), 0)
#define WINE_TRACE(...) ((void)0)
#define malloc Allocate
#define free Release

#include "vol.h"
#include "dir.h"

int
main(void)
{
    int Failures = 0;
    RETURN_CODE Result;

    /* The volume under the letter cannot be read: dir must report the error
       through WCMD_print_error, exactly once, and return non-zero. Before the
       fix nothing was printed and the return was still non-zero. */
    CaseVol = FALSE;
    ErrorPrinted = ListCalls = TrailerCalls = Allocations = Live = 0;
    LastError = 0;
    errorlevel = -1;
    Result = WCMD_directory(L"");
    if (Result == NO_ERROR || ErrorPrinted != 1 || errorlevel != ERROR_INVALID_FUNCTION ||
        ListCalls != 0 || TrailerCalls != 0 || Live != 0 || LastError != ERROR_PATH_NOT_FOUND)
    {
        fprintf(stderr, "volume unreadable: return %d, errors printed %d, errorlevel %d, "
                        "listings %d, trailers %d, live %d\n",
                Result, ErrorPrinted, errorlevel, ListCalls, TrailerCalls, Live);
        ++Failures;
    }

    /* Control: the volume reads, dir lists it once, prints no error and returns 0. */
    CaseVol = TRUE;
    ErrorPrinted = ListCalls = TrailerCalls = Allocations = Live = 0;
    LastError = 0;
    errorlevel = -1;
    Result = WCMD_directory(L"");
    if (Result != NO_ERROR || ErrorPrinted != 0 || errorlevel != NO_ERROR ||
        ListCalls != 1 || TrailerCalls != 1 || Live != 0)
    {
        fprintf(stderr, "volume readable: return %d, errors printed %d, errorlevel %d, "
                        "listings %d, trailers %d, live %d\n",
                Result, ErrorPrinted, errorlevel, ListCalls, TrailerCalls, Live);
        ++Failures;
    }

    return Failures;
}