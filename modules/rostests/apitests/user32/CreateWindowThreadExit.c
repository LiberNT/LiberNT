/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that exits from a user-mode callback made while its window is being created
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ntstatus.h>
#include <winternl.h>

#define CLASS_NAME L"CreateWindowThreadExit"

static PVOID ResourceBase;
static SIZE_T ResourceSize;
static DWORD VictimThreadId;
static LONG Faulted;

static LONG CALLBACK
ResourceFaultHandler(PEXCEPTION_POINTERS Info)
{
    ULONG_PTR Address;
    DWORD Old;

    if (GetCurrentThreadId() != VictimThreadId ||
        Info->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION ||
        Info->ExceptionRecord->NumberParameters < 2)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    Address = Info->ExceptionRecord->ExceptionInformation[1];
    if (Address < (ULONG_PTR)ResourceBase || Address >= (ULONG_PTR)ResourceBase + ResourceSize)
        return EXCEPTION_CONTINUE_SEARCH;

    VirtualProtect(ResourceBase, ResourceSize, PAGE_READONLY, &Old);
    InterlockedExchange(&Faulted, 1);
    ExitThread(1);
}

static DWORD WINAPI
VictimThread(LPVOID Parameter)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    HWND Window;
    DWORD Old;

    UNREFERENCED_PARAMETER(Parameter);

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(Class.hInstance, MAKEINTRESOURCEW(IDI_TEST));
    Class.lpszClassName = CLASS_NAME;
    if (!Class.hIcon || !RegisterClassExW(&Class))
        return 2;

    if (!VirtualProtect(ResourceBase, ResourceSize, PAGE_NOACCESS, &Old))
        return 3;

    Window = CreateWindowExW(0, CLASS_NAME, L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
    VirtualProtect(ResourceBase, ResourceSize, PAGE_READONLY, &Old);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

START_TEST(CreateWindowThreadExit)
{
    PIMAGE_NT_HEADERS Headers;
    PIMAGE_DATA_DIRECTORY Directory;
    HMODULE Module = GetModuleHandleW(NULL);
    SYSTEM_INFO System;
    ULONG_PTR Start, End;
    HANDLE Thread, Handler;
    DWORD ExitCode = MAXDWORD;

    GetSystemInfo(&System);
    Headers = (PIMAGE_NT_HEADERS)((PUCHAR)Module + ((PIMAGE_DOS_HEADER)Module)->e_lfanew);
    Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE];
    ok(Directory->VirtualAddress != 0 && Directory->Size != 0, "The test image has no resources\n");
    if (!Directory->VirtualAddress || !Directory->Size)
        return;

    Start = ((ULONG_PTR)Module + Directory->VirtualAddress) & ~((ULONG_PTR)System.dwPageSize - 1);
    End = ((ULONG_PTR)Module + Directory->VirtualAddress + Directory->Size + System.dwPageSize - 1) &
          ~((ULONG_PTR)System.dwPageSize - 1);
    ResourceBase = (PVOID)Start;
    ResourceSize = End - Start;

    Handler = AddVectoredExceptionHandler(TRUE, ResourceFaultHandler);
    ok(Handler != NULL, "AddVectoredExceptionHandler failed: %lu\n", GetLastError());
    if (!Handler)
        return;

    Thread = CreateThread(NULL, 0, VictimThread, NULL, CREATE_SUSPENDED, &VictimThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        ResumeThread(Thread);
        ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "The thread did not end\n");
        ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed: %lu\n", GetLastError());
        CloseHandle(Thread);
    }
    RemoveVectoredExceptionHandler(Handler);

    ok(ExitCode == 0 || ExitCode == 1, "The thread ended with %lu\n", ExitCode);
    trace("The thread %s inside the window creation\n", Faulted ? "exited" : "did not exit");
    ok(FindWindowW(CLASS_NAME, NULL) == NULL, "A window of the class survived its thread\n");
    ok(UnregisterClassW(CLASS_NAME, GetModuleHandleW(NULL)), "UnregisterClassW failed: %lu\n", GetLastError());
}
