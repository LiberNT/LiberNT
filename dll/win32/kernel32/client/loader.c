/*
 * COPYRIGHT: See COPYING in the top level directory
 * PROJECT  : ReactOS system libraries
 * MODULE   : kernel32.dll
 * FILE     : reactos/dll/win32/kernel32/misc/ldr.c
 * AUTHOR   : Aleksey Bragin <aleksey@reactos.org>
 * COPYRIGHT: Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

/* The parameter block LoadModule documents */
typedef struct _BASEP_LOAD_PARAMETERS
{
    PSTR Environment;
    PSTR CommandLine;
    PWORD ShowWindow;
    DWORD Reserved;
} BASEP_LOAD_PARAMETERS, *PBASEP_LOAD_PARAMETERS;

#define LOAD_MODULE_SUCCESS 33

/* Results up to 31 are error codes; only the ones LoadModule documents are given back */
static DWORD
BasepLoadModuleError(VOID)
{
    switch (GetLastError())
    {
        case ERROR_FILE_NOT_FOUND: return ERROR_FILE_NOT_FOUND;
        case ERROR_PATH_NOT_FOUND: return ERROR_PATH_NOT_FOUND;
        case ERROR_BAD_EXE_FORMAT: return ERROR_BAD_FORMAT;
        default: return 0;
    }
}

static PSTR
BasepFindModuleFile(
    _In_ PCSTR Name)
{
    DWORD Length, Copied;
    PSTR Path = NULL;

    Length = SearchPathA(NULL, Name, ".exe", 0, NULL, NULL);
    if (Length)
    {
        Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (!Path)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        Copied = SearchPathA(NULL, Name, ".exe", Length, Path, NULL);
        if (Copied && Copied < Length)
            return Path;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
        SetLastError(ERROR_FILE_NOT_FOUND);
        return NULL;
    }

    /* A name that no search applies to fails with the error of the path itself */
    if (Name[0] == '\\' || Name[0] == '/' || (Name[0] && Name[1] == ':'))
    {
        if (GetFileAttributesA(Name) != INVALID_FILE_ATTRIBUTES)
            SetLastError(ERROR_ACCESS_DENIED);
    }
    return NULL;
}

DWORD
WINAPI
LoadModule(LPCSTR lpModuleName, LPVOID lpParameterBlock)
{
    PBASEP_LOAD_PARAMETERS Parameters = lpParameterBlock;
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    SIZE_T PathLength;
    ULONG TailLength;
    PSTR Path, CommandLine;
    DWORD Result;

    if (Parameters->Reserved || (Parameters->ShowWindow && Parameters->ShowWindow[0] != 2))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Path = BasepFindModuleFile(lpModuleName);
    if (!Path)
        return GetLastError() == ERROR_INVALID_PARAMETER ? ERROR_FILE_NOT_FOUND : BasepLoadModuleError();

    /* The command tail starts with its own length, as in a DOS program segment prefix */
    PathLength = strlen(Path);
    TailLength = Parameters->CommandLine ? (UCHAR)Parameters->CommandLine[0] : 0;
    CommandLine = RtlAllocateHeap(RtlGetProcessHeap(), 0, PathLength + TailLength + 2);
    if (!CommandLine)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    RtlCopyMemory(CommandLine, Path, PathLength);
    CommandLine[PathLength] = ' ';
    if (TailLength)
        RtlCopyMemory(&CommandLine[PathLength + 1], &Parameters->CommandLine[1], TailLength);
    CommandLine[PathLength + 1 + TailLength] = ANSI_NULL;

    if (Parameters->ShowWindow)
    {
        Startup.dwFlags = STARTF_USESHOWWINDOW;
        Startup.wShowWindow = Parameters->ShowWindow[1];
    }
    if (CreateProcessA(Path, CommandLine, NULL, NULL, FALSE, 0, Parameters->Environment, NULL, &Startup, &Process))
    {
        if (UserWaitForInputIdleRoutine)
            UserWaitForInputIdleRoutine(Process.hProcess, 30000);
        NtClose(Process.hThread);
        NtClose(Process.hProcess);
        Result = LOAD_MODULE_SUCCESS;
    }
    else
    {
        Result = BasepLoadModuleError();
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, CommandLine);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    return Result;
}

/* Universal thunks only exist in the 16-bit subsystem of Win32s */
BOOL
WINAPI
UTRegister(HMODULE hModule, LPSTR lpsz16BITDLL, LPSTR lpszInitName, LPSTR lpszProcName,
           FARPROC *ppfn32Thunk, FARPROC pfnUT32CallBack, LPVOID lpBuff)
{
    SetLastError(ERROR_SUCCESS);
    return FALSE;
}

VOID
WINAPI
UTUnRegister(HMODULE hModule)
{
}

BOOL
WINAPI
BaseQueryModuleData(LPSTR ModuleName, LPSTR Name, PVOID Data1, PVOID Data2, PVOID Data3)
{
    return FALSE;
}

/* TODO: load the application compatibility layer of a terminal server (VER_SUITE_TERMINAL without VER_SUITE_SINGLEUSERTS) */
NTSTATUS
WINAPI
BaseProcessInitPostImport(VOID)
{
    return STATUS_SUCCESS;
}

/* EOF */
