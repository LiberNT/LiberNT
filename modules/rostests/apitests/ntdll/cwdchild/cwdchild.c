/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native child that reports the current directory it was started with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#define NTOS_MODE_USER
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>

#include "cwdchild.h"

int
_cdecl
_main(
    int argc,
    char *argv[],
    char *envp[],
    ULONG DebugFlag)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\");
    UNICODE_STRING Current;
    NTSTATUS Code;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    UNREFERENCED_PARAMETER(envp);
    UNREFERENCED_PARAMETER(DebugFlag);

    Current = Parameters->CurrentDirectory.DosPath;
    if (Parameters->CurrentDirectory.Handle != NULL)
        Code = CWDCHILD_HANDLE_OPEN;
    else if (RtlEqualUnicodeString(&Current, &Expected, TRUE))
        Code = CWDCHILD_PATH_ONLY;
    else
        Code = CWDCHILD_NO_PATH;
    NtTerminateProcess(NtCurrentProcess(), Code);
    return 0;
}
