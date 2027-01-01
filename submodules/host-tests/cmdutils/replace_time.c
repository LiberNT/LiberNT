/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify replacement stops when a file timestamp cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/applications/cmdutils/replace/replace.c"
#include "sdk/lib/conutils/stream_private.h"
#include <hostkernel32.h>

enum { Source = 1, Destination = 2 };

CON_STREAM StdStreams[3];
BOOL bCtrlBreak;
static unsigned ReadMask, OpenMask, Mutations;
static unsigned FailingFile;
static const WCHAR *ErrorPath;

VOID GetPathCase(TCHAR *Path, TCHAR *OutPath) { lstrcpyW(OutPath, Path); }
BOOL IsExistingFile(LPCTSTR Path) { return Path[0] == L'd'; }
INT FilePromptYNA(UINT Id) { HOST_CHECK_MSG(FALSE, "asked a question"); return PROMPT_NO; }
DWORD WINAPI GetFileAttributesW(LPCWSTR Path) { return FILE_ATTRIBUTE_NORMAL; }
BOOL WINAPI SetFileAttributesW(LPCWSTR Path, DWORD Attributes) { ++Mutations; return TRUE; }
BOOL WINAPI DeleteFileW(LPCWSTR Path) { ++Mutations; return TRUE; }

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Sharing, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    unsigned File = Path[0] == L's' ? Source : Destination;

    if (Disposition == CREATE_ALWAYS)
    {
        ++Mutations;
        return INVALID_HANDLE_VALUE;
    }
    HOST_CHECK(Disposition == OPEN_EXISTING && Access == GENERIC_READ && !(OpenMask & File));
    OpenMask |= File;
    return (HANDLE)(ULONG_PTR)File;
}

BOOL WINAPI
CloseHandle(HANDLE Handle)
{
    HOST_CHECK(OpenMask & (ULONG_PTR)Handle);
    OpenMask &= ~(unsigned)(ULONG_PTR)Handle;
    return TRUE;
}

BOOL WINAPI
GetFileTime(HANDLE Handle, LPFILETIME Created, LPFILETIME Accessed, LPFILETIME Written)
{
    unsigned File = (unsigned)(ULONG_PTR)Handle;
    FILETIME Time = { File == Source ? 2 : 1, 0 };

    HOST_CHECK((OpenMask & File) && !(ReadMask & File));
    ReadMask |= File;
    if (Created)
        *Created = Time;
    if (Accessed)
        *Accessed = Time;
    *Written = Time;
    return File != FailingFile;
}

LONG WINAPI
CompareFileTime(const FILETIME *First, const FILETIME *Second)
{
    HOST_CHECK(!First->dwHighDateTime && !Second->dwHighDateTime);
    return (LONG)First->dwLowDateTime - (LONG)Second->dwLowDateTime;
}

INT __cdecl
ConResPrintf(PCON_STREAM Stream, UINT Id, ...)
{
    va_list Arguments;

    if (Id == STRING_COPY_ERROR1)
    {
        va_start(Arguments, Id);
        ErrorPath = va_arg(Arguments, const WCHAR *);
        va_end(Arguments);
    }
    return 0;
}

static void
TestReadFailure(const char *Name, unsigned File, DWORD Flags, unsigned ExpectedReads)
{
    WCHAR SourcePath[MAX_PATH] = L"src";
    WCHAR DestinationPath[MAX_PATH] = L"dst";
    BOOL DoMore = TRUE;
    INT Copied;

    FailingFile = File;
    ReadMask = OpenMask = Mutations = 0;
    ErrorPath = NULL;
    Copied = replace(SourcePath, DestinationPath, Flags, &DoMore);
    HOST_CHECK_MSG(Copied == 0, "%s: reported a replacement", Name);
    HOST_CHECK_MSG(ReadMask == ExpectedReads, "%s: unexpected time reads", Name);
    HOST_CHECK_MSG(OpenMask == 0, "%s: left a file open", Name);
    HOST_CHECK_MSG(Mutations == 0, "%s: changed the destination", Name);
    HOST_CHECK_MSG(DoMore, "%s: ended the remaining work", Name);
    HOST_CHECK_MSG(ErrorPath == (File == Source ? SourcePath : DestinationPath), "%s: reported the wrong file", Name);
}

int
main(void)
{
    TestReadFailure("source time in replace", Source, REPLACE_READ_ONLY, Source);
    TestReadFailure("source time in update", Source, REPLACE_UPDATE | REPLACE_READ_ONLY, Source);
    TestReadFailure("destination time in update", Destination, REPLACE_UPDATE | REPLACE_READ_ONLY, Source | Destination);
    return HOST_CHECK_DONE();
}
