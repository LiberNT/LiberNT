/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test CheckForReadOnlyResource
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winuser.h>

typedef LONG (WINAPI *PFN_CHECK_FOR_READ_ONLY_RESOURCE)(PEXCEPTION_POINTERS, ULONG);

static LONG
Check(PFN_CHECK_FOR_READ_ONLY_RESOURCE Function, DWORD Code, DWORD Parameters, ULONG_PTR Kind, PVOID Address)
{
    EXCEPTION_RECORD Record = { 0 };
    CONTEXT Context = { 0 };
    EXCEPTION_POINTERS Pointers = { &Record, &Context };

    Record.ExceptionCode = Code;
    Record.NumberParameters = Parameters;
    Record.ExceptionInformation[0] = Kind;
    Record.ExceptionInformation[1] = (ULONG_PTR)Address;
    return Function(&Pointers, 0);
}

static DWORD
Protection(PVOID Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!VirtualQuery(Address, &Info, sizeof(Info)))
        return 0;
    return Info.Protect;
}

START_TEST(CheckForReadOnlyResource)
{
    PFN_CHECK_FOR_READ_ONLY_RESOURCE pCheck;
    HMODULE Module = GetModuleHandleW(L"kernel32.dll");
    HRSRC Resource;
    PBYTE Data, Readonly;
    LONG Result;

    pCheck = (PFN_CHECK_FOR_READ_ONLY_RESOURCE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CheckForReadOnlyResource");
    ok(pCheck != NULL, "kernel32 does not export CheckForReadOnlyResource\n");
    if (!pCheck || !Module)
        return;

    Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), (LPCWSTR)RT_VERSION);
    Data = Resource ? LockResource(LoadResource(Module, Resource)) : NULL;
    ok(Data != NULL, "no version resource in kernel32\n");

    Result = Check(pCheck, STATUS_INTEGER_OVERFLOW, 2, EXCEPTION_WRITE_FAULT, Data);
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "another exception code: %ld\n", Result);
    Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_READ_FAULT, Data);
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "read fault: %ld\n", Result);
    Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_EXECUTE_FAULT, Data);
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "execute fault: %ld\n", Result);
    Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 1, EXCEPTION_WRITE_FAULT, Data);
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "one parameter: %ld\n", Result);

    Readonly = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY);
    Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_WRITE_FAULT, Readonly);
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "private read-only page: %ld\n", Result);
    ok(Protection(Readonly) == PAGE_READONLY, "private page protection changed to 0x%lx\n", Protection(Readonly));
    VirtualFree(Readonly, 0, MEM_RELEASE);

    Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_WRITE_FAULT, (PVOID)GetProcAddress(Module, "GetOpenFileNameW"));
    ok(Result == EXCEPTION_CONTINUE_SEARCH, "code page: %ld\n", Result);

    if (Data)
    {
        ok(Protection(Data) == PAGE_READONLY, "resource page protection 0x%lx before the call\n", Protection(Data));
        Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_WRITE_FAULT, Data);
        ok(Result == EXCEPTION_CONTINUE_EXECUTION, "write to a read-only resource: %ld\n", Result);
        ok(Protection(Data) == PAGE_READWRITE || Protection(Data) == PAGE_WRITECOPY,
           "resource page protection 0x%lx after the call\n", Protection(Data));
        if (Result == EXCEPTION_CONTINUE_EXECUTION)
        {
            BYTE Saved = Data[0];

            Data[0] = Saved ^ 0xff;
            ok(Data[0] == (BYTE)(Saved ^ 0xff), "the resource page is still not writable\n");
            Data[0] = Saved;
        }
        Result = Check(pCheck, STATUS_ACCESS_VIOLATION, 2, EXCEPTION_WRITE_FAULT, Data);
        ok(Result == EXCEPTION_CONTINUE_SEARCH, "second write to the now writable page: %ld\n", Result);
    }
}
