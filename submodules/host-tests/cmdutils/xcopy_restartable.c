/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record the copy call xcopy makes with and without /Z
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <hostcrt.h>
#include "base/applications/cmdutils/xcopy/xcopy.c"
#include <hostkernel32.h>
#include <hostwine.h>

#define SOURCE_FILE L"C:\\from\\a.txt"
#define TARGET_FILE L"C:\\to\\a.txt"

static const WCHAR *CommandLine;
static unsigned CopyCalls;
static DWORD CopyFlags;

BOOL WINAPI
CopyFileExW(LPCWSTR From, LPCWSTR To, LPPROGRESS_ROUTINE Progress, LPVOID Data, LPBOOL Cancel, DWORD Flags)
{
    ++CopyCalls;
    CopyFlags = Flags;
    HOST_CHECK(!wcscmp(From, SOURCE_FILE));
    HOST_CHECK(!wcscmp(To, TARGET_FILE));
    HOST_CHECK(!Progress && !Data && !Cancel);
    return TRUE;
}

HANDLE WINAPI
FindFirstFileW(LPCWSTR Path, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(!wcscmp(Path, SOURCE_FILE) || !wcscmp(Path, L"C:\\from\\*"));
    memset(Data, 0, sizeof(*Data));
    Data->dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    wcscpy(Data->cFileName, L"a.txt");
    return (HANDLE)(ULONG_PTR)1;
}

BOOL WINAPI FindNextFileW(HANDLE Find, LPWIN32_FIND_DATAW Data) { return FALSE; }
BOOL WINAPI FindClose(HANDLE Find) { return TRUE; }
BOOL WINAPI SetFileAttributesW(LPCWSTR Path, DWORD Attributes) { return TRUE; }
BOOL WINAPI CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Security) { return TRUE; }
LPWSTR WINAPI GetCommandLineW(void) { return (LPWSTR)CommandLine; }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return NULL; }
HANDLE WINAPI GetStdHandle(DWORD Id) { return (HANDLE)(ULONG_PTR)Id; }
DWORD WINAPI GetLastError(void) { return ERROR_SUCCESS; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    return INVALID_HANDLE_VALUE;
}

DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    return !wcscmp(Path, SOURCE_FILE) ? FILE_ATTRIBUTE_ARCHIVE : INVALID_FILE_ATTRIBUTES;
}

INT WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, INT Size)
{
    wcscpy(Buffer, L"Y");
    return 1;
}

DWORD WINAPI
FormatMessageW(DWORD Flags, LPCVOID Source, DWORD Id, DWORD Language, LPWSTR Buffer, DWORD Size, va_list *Arguments)
{
    Buffer[0] = 0;
    return 0;
}

BOOL WINAPI
WriteConsoleW(HANDLE Handle, CONST VOID *Text, DWORD Length, LPDWORD Written, LPVOID Reserved)
{
    HOST_CHECK_MSG(Handle == (HANDLE)(ULONG_PTR)STD_OUTPUT_HANDLE, "xcopy reported an error");
    *Written = Length;
    return TRUE;
}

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
