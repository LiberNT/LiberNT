/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test running code from a view of shared memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CODE_VIEW_SIZE 0x10000

typedef INT (WINAPI *PVIEW_FUNCTION)(VOID);

static LONG CALLBACK ViewFaultHandler(PEXCEPTION_POINTERS Information)
{
    ok(FALSE, "Exception 0x%08lx at %p\n", Information->ExceptionRecord->ExceptionCode, Information->ExceptionRecord->ExceptionAddress);
    ExitThread(1);
    return EXCEPTION_CONTINUE_SEARCH;
}

static VOID WriteFunction(PBYTE Code, UINT Value)
{
#ifdef _M_ARM64
    ((PULONG)Code)[0] = 0x52800000 | (Value << 5);
    ((PULONG)Code)[1] = 0xD65F03C0;
#else
    Code[0] = 0xB8;
    CopyMemory(Code + 1, &Value, sizeof(Value));
    Code[5] = 0xC3;
#endif
}

static DWORD WINAPI RunFromView(PVOID Parameter)
{
    DWORD Access = (DWORD)(ULONG_PTR)Parameter;
    PBYTE CodeView, DataView;
    HANDLE Section;
    UINT Value;

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_EXECUTE_READWRITE, 0, CODE_VIEW_SIZE, NULL);
    CodeView = MapViewOfFile(Section, Access, 0, 0, 0);
    DataView = MapViewOfFile(Section, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
    ok(CodeView != NULL && DataView != NULL, "MapViewOfFile failed: %lu\n", GetLastError());
    if (CodeView != NULL && DataView != NULL)
    {
        for (Value = 1; Value <= 3; Value++)
        {
            WriteFunction(DataView, Value);
            FlushInstructionCache(GetCurrentProcess(), CodeView, 16);
            ok_int(((PVIEW_FUNCTION)CodeView)(), Value);
        }
    }

    UnmapViewOfFile(CodeView);
    UnmapViewOfFile(DataView);
    CloseHandle(Section);
    return 0;
}

START_TEST(MapViewOfFileExecute)
{
    static const DWORD Access[] = { FILE_MAP_READ | FILE_MAP_EXECUTE, FILE_MAP_READ | FILE_MAP_WRITE | FILE_MAP_EXECUTE };
    PVOID Handler;
    HANDLE Thread;
    DWORD ExitCode;
    UINT i;

    Handler = AddVectoredExceptionHandler(1, ViewFaultHandler);
    for (i = 0; i < ARRAYSIZE(Access); i++)
    {
        Thread = CreateThread(NULL, 0, RunFromView, (PVOID)(ULONG_PTR)Access[i], 0, NULL);
        ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "Access 0x%lx: the thread did not end\n", Access[i]);
        ExitCode = 2;
        GetExitCodeThread(Thread, &ExitCode);
        ok(ExitCode == 0, "Access 0x%lx: the thread ended with %lu\n", Access[i], ExitCode);
        CloseHandle(Thread);
    }
    RemoveVectoredExceptionHandler(Handler);
}
