/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record the copy call xcopy makes with and without /Z
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctype.h>
#include <string.h>
#include <hostcheck.h>
#include "base/applications/cmdutils/xcopy/xcopy.h"

#define SOURCE_FILE L"C:\\from\\a.txt"
#define TARGET_FILE L"C:\\to\\a.txt"

typedef struct _EXCLUDELIST
{
    struct _EXCLUDELIST *next;
    WCHAR *name;
} EXCLUDELIST;

static EXCLUDELIST *excludeList;
static FILETIME dateRange;
static WCHAR copyFrom[MAX_PATH], copyTo[MAX_PATH];
static ULONG filesCopied, filesFound;
static BOOL copyAborted, excludeFailed;

static const WCHAR *CommandLine;
static unsigned CopyCalls;
static DWORD CopyFlags;

static BOOL
RecordCopy(LPCWSTR From, LPCWSTR To, LPPROGRESS_ROUTINE Progress, LPVOID Data, LPBOOL Cancel, DWORD Flags)
{
    ++CopyCalls;
    CopyFlags = Flags;
    HOST_CHECK(!wcscmp(From, SOURCE_FILE));
    HOST_CHECK(!wcscmp(To, TARGET_FILE));
    HOST_CHECK(!Progress && !Data && !Cancel);
    return TRUE;
}

static HANDLE
FindOneFile(LPCWSTR Path, WIN32_FIND_DATAW *Data)
{
    memset(Data, 0, sizeof(*Data));
    Data->dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    wcscpy(Data->cFileName, L"a.txt");
    return (HANDLE)1;
}

static int
ReportError(const WCHAR *Format, ...)
{
    HOST_CHECK_MSG(FALSE, "xcopy reported an error");
    return 0;
}

#define GetCommandLineW() CommandLine
#define FindFirstFileW FindOneFile
#define FindNextFileW(h, d) FALSE
#define FindClose(h) ((void)0)
#define GetFileAttributesW(p) (!wcscmp((p), SOURCE_FILE) ? FILE_ATTRIBUTE_ARCHIVE : INVALID_FILE_ATTRIBUTES)
#define SetFileAttributesW(p, a) ((void)0)
#define CopyFileExW RecordCopy
#define CreateFileW(...) (abort(), INVALID_HANDLE_VALUE)
#define GetFileTime(...) abort()
#define CompareFileTime(a, b) (abort(), 0)
#define CloseHandle(h) abort()
#define GetLastError() (abort(), 0)
#define GetProcessHeap() NULL
#define HeapAlloc(h, f, s) malloc(s)
#define HeapFree(h, f, p) free(p)
#define lstrcpyW wcscpy
#define lstrcatW wcscat
#define lstrcmpW wcscmp
#define lstrlenW (int)wcslen
#define CharUpperBuffW(s, n) abort()
#define CompareStringW(...) (abort(), 0)
#define SystemTimeToFileTime(s, f) (abort(), FALSE)
#define FileTimeToSystemTime(f, s) abort()
#define GetDateFormatW(...) abort()
#define GetTimeFormatW(...) abort()
#define towupper toupper
#define _wtol(s) (abort(), 0)
#define WINE_TRACE(...) ((void)0)
#define WINE_FIXME(...) ((void)0)
#define XCOPY_LoadMessage(id) L"Y"
#define XCOPY_wprintf(...) ((void)0)
#define XCOPY_ewprintf ReportError
#define XCOPY_FailMessage(e) abort()
#define XCOPY_ReportCopyError(e) abort()
#define XCOPY_CreateDirectory(p) ((void)0)
#define XCOPY_IsSameFile(a, b) FALSE
#define XCOPY_ReadAnswer(a) (abort(), FALSE)
#define XCOPY_ProcessExcludeList(p) (abort(), TRUE)
#define XCOPY_ParseDate(t, d) (abort(), FALSE)

#include "xcopy_restartable.h"

static void
TestCopyCall(const char *Name, const WCHAR *Arguments, unsigned ExpectedCalls, DWORD ExpectedFlags)
{
    WCHAR Source[MAX_PATH] = L"", Destination[MAX_PATH] = L"";
    DWORD Flags = OPT_COPYHIDSYS;
    BOOL Prompt = FALSE;

    CommandLine = Arguments;
    CopyCalls = 0;
    CopyFlags = 0xDEADBEEF;
    filesCopied = 0;
    HOST_CHECK(XCOPY_ParseCommandLine(Source, Destination, &Flags) == RC_OK);
    HOST_CHECK(XCOPY_DoCopy(L"C:\\from\\", L"a.txt", L"C:\\to\\", L"", Flags, &Prompt) == RC_OK);
    HOST_CHECK_MSG(filesCopied == 1, "%s counted %u files", Name, (unsigned)filesCopied);
    HOST_CHECK_MSG(CopyCalls == ExpectedCalls, "%s made %u copy calls", Name, CopyCalls);
    if (ExpectedCalls)
        HOST_CHECK_MSG(CopyFlags == ExpectedFlags, "%s passed copy flags %#x", Name, (unsigned)CopyFlags);
}

int
main(void)
{
    TestCopyCall("no /Z", L"xcopy C:\\from\\a.txt C:\\to\\ /y", 1, 0);
    TestCopyCall("/Z", L"xcopy C:\\from\\a.txt C:\\to\\ /y /z", 1, COPY_FILE_RESTARTABLE);
    TestCopyCall("the RustDesk installer's switches", L"xcopy C:\\from\\a.txt C:\\to\\ /Y /E /H /C /I /K /R /Z", 1,
                 COPY_FILE_RESTARTABLE);
    TestCopyCall("/L", L"xcopy C:\\from\\a.txt C:\\to\\ /y /l", 0, 0);
    TestCopyCall("/Z /L", L"xcopy C:\\from\\a.txt C:\\to\\ /y /z /l", 0, 0);
    return HOST_CHECK_DONE();
}
