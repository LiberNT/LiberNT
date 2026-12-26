/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify replacement stops when a file timestamp cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, HANDLE, INT;
typedef uint32_t DWORD;
typedef unsigned char *LPBYTE;
typedef char TCHAR;

typedef struct
{
    DWORD dwLowDateTime, dwHighDateTime;
} FILETIME;

enum { FALSE, TRUE };
enum { Source = 1, Destination = 2 };
enum { GENERIC_READ, GENERIC_WRITE, FILE_SHARE_READ, OPEN_EXISTING, CREATE_ALWAYS };
enum
{
    STRING_COPY_ERROR1, STRING_REPLACE_ERROR7, STRING_ERROR_OUT_OF_MEMORY,
    STRING_REPLACE_HELP5, STRING_REPLACE_HELP9, STRING_REPLACE_HELP10, STRING_REPLACE_HELP11
};

#define MAX_PATH 260
#define FILE_ATTRIBUTE_NORMAL 0
#define INVALID_HANDLE_VALUE (-1)
#define _totupper toupper
#define _tcscmp strcmp

static unsigned ReadMask, OpenMask, Mutations, Failures, Checks;
static HANDLE FailingHandle;
static const TCHAR *ErrorPath;
static const char *Case;

static void
Check(int Passed, const char *Description)
{
    ++Checks;
    if (!Passed)
    {
        fprintf(stderr, "%s: %s\n", Case, Description);
        ++Failures;
    }
}

static void
GetPathCase(const TCHAR *Path, TCHAR *Output)
{
    strcpy(Output, Path);
}

static HANDLE
CreateFile(const TCHAR *Path, DWORD Access, DWORD Sharing, const void *Security,
           DWORD Disposition, DWORD Attributes, const void *Template)
{
    HANDLE File = Path[0] == 's' ? Source : Destination;
    if (Disposition == CREATE_ALWAYS)
    {
        ++Mutations;
        return INVALID_HANDLE_VALUE;
    }
    if (Disposition != OPEN_EXISTING || Access != GENERIC_READ || (OpenMask & File))
        abort();
    OpenMask |= File;
    return File;
}

static void
CloseHandle(HANDLE File)
{
    if (!(OpenMask & File))
        abort();
    OpenMask &= ~File;
}

static BOOL
GetFileTime(HANDLE File, FILETIME *Created, FILETIME *Accessed, FILETIME *Written)
{
    FILETIME Time = { File == Source ? 2 : 1, 0 };
    if (!(OpenMask & File) || (ReadMask & File))
        abort();
    ReadMask |= File;
    if (Created)
        *Created = Time;
    if (Accessed)
        *Accessed = Time;
    *Written = Time;
    return File != FailingHandle;
}

static INT
CompareFileTime(const FILETIME *First, const FILETIME *Second)
{
    uint64_t A = ((uint64_t)First->dwHighDateTime << 32) | First->dwLowDateTime;
    uint64_t B = ((uint64_t)Second->dwHighDateTime << 32) | Second->dwLowDateTime;
    return (A > B) - (A < B);
}

static void
ConOutResPrintf(unsigned Message, ...)
{
    va_list Arguments;
    if (Message == STRING_COPY_ERROR1)
    {
        va_start(Arguments, Message);
        ErrorPath = va_arg(Arguments, TCHAR *);
        va_end(Arguments);
    }
}

#define IsExistingFile(Path) ((Path)[0] == 'd')
#define GetFileAttributes(Path) ((void)(Path), FILE_ATTRIBUTE_NORMAL)
#define SetFileAttributes(Path, Attributes) ((void)(Path), (void)(Attributes), ++Mutations)
#define DeleteFile(Path) ((void)(Path), ++Mutations)
#define FilePromptYNA(...) (abort(), FALSE)
#define VirtualAlloc(...) (abort(), (LPBYTE)NULL)
#define VirtualFree(...) abort()
#define SetFileTime(...) abort()
#define ReadFile(...) abort()
#define WriteFile(...) abort()
#define ConOutResPuts(...) abort()
#define bCtrlBreak FALSE

#include "replace_time.h"

static void
TestReadFailure(const char *Name, HANDLE File, DWORD Flags, unsigned ExpectedReads)
{
    TCHAR SourcePath[MAX_PATH] = "src";
    TCHAR DestinationPath[MAX_PATH] = "dst";
    BOOL DoMore = TRUE;
    INT Copied;

    Case = Name;
    FailingHandle = File;
    ReadMask = OpenMask = Mutations = 0;
    ErrorPath = NULL;
    Copied = replace(SourcePath, DestinationPath, Flags, &DoMore);
    Check(Copied == 0, "reported a replacement");
    Check(ReadMask == ExpectedReads, "unexpected timestamp reads");
    Check(OpenMask == 0, "left a file open");
    Check(Mutations == 0, "attempted to modify the destination after a failed timestamp read");
    Check(DoMore, "prevented later files from being processed");
    Check(ErrorPath == (File == Source ? SourcePath : DestinationPath), "reported the wrong file");
}

int
main(void)
{
    TestReadFailure("source time in replace", Source, REPLACE_READ_ONLY, Source);
    TestReadFailure("source time in update", Source, REPLACE_UPDATE | REPLACE_READ_ONLY, Source);
    TestReadFailure("destination time in update", Destination, REPLACE_UPDATE | REPLACE_READ_ONLY,
                    Source | Destination);
    printf("cmdutils.replace_time: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
