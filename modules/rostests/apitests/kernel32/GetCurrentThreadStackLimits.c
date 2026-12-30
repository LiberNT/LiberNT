/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for GetCurrentThreadStackLimits
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef VOID (WINAPI *PGET_CURRENT_THREAD_STACK_LIMITS)(PULONG_PTR, PULONG_PTR);

static VOID
CheckFunction(
    _In_ PGET_CURRENT_THREAD_STACK_LIMITS Function,
    _In_ PCSTR Provider)
{
    ULONG_PTR Low = 0;
    ULONG_PTR High = 0;
    ULONG_PTR Marker = (ULONG_PTR)&Low;

    Function(&Low, &High);
    ok(Low == (ULONG_PTR)NtCurrentTeb()->DeallocationStack, "%s returned low limit %p, expected %p\n", Provider, (PVOID)Low, NtCurrentTeb()->DeallocationStack);
    ok(High == (ULONG_PTR)NtCurrentTeb()->NtTib.StackBase, "%s returned high limit %p, expected %p\n", Provider, (PVOID)High, NtCurrentTeb()->NtTib.StackBase);
    ok(Low < Marker && Marker < High, "%s returned limits %p..%p outside marker %p\n", Provider, (PVOID)Low, (PVOID)High, (PVOID)Marker);
}

static BOOL
WriteImageWithStackReserve(
    _In_ PCWSTR Path,
    _In_ SIZE_T StackReserve)
{
    WCHAR Self[MAX_PATH];
    PIMAGE_NT_HEADERS Headers;
    PUCHAR Image = NULL;
    DWORD Size, Done = 0;
    HANDLE File;
    BOOL Success = FALSE;

    if (!GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)) || !CopyFileW(Self, Path, FALSE))
        return FALSE;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Size = GetFileSize(File, NULL);
    Image = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Image && ReadFile(File, Image, Size, &Done, NULL) && Done == Size)
    {
        Headers = (PIMAGE_NT_HEADERS)(Image + ((PIMAGE_DOS_HEADER)Image)->e_lfanew);
        Headers->OptionalHeader.SizeOfStackReserve = StackReserve;
        Success = SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 &&
                  WriteFile(File, Image, Size, &Done, NULL) && Done == Size;
    }

    HeapFree(GetProcessHeap(), 0, Image);
    CloseHandle(File);
    return Success;
}

static VOID
CheckInitialThreadReserve(
    _In_ SIZE_T HeaderReserve,
    _In_ DWORD ExpectedKilobytes)
{
    WCHAR TempPath[MAX_PATH], Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0;
    BOOL Success;

    GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    Success = GetTempFileNameW(TempPath, L"stk", 0, Path) && WriteImageWithStackReserve(Path, HeaderReserve);
    ok(Success, "Failed to write the test image, error %lu\n", GetLastError());
    if (!Success)
        return;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" GetCurrentThreadStackLimits child", Path);
    Success = CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Success, "CreateProcessW failed, error %lu\n", GetLastError());
    if (Success)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == ExpectedKilobytes, "Header reserve %lu: child returned %lu (0x%lx), expected %lu KB\n",
           (ULONG)HeaderReserve, ExitCode, ExitCode, ExpectedKilobytes);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    DeleteFileW(Path);
}

START_TEST(GetCurrentThreadStackLimits)
{
    PGET_CURRENT_THREAD_STACK_LIMITS Kernel32Function;
    PGET_CURRENT_THREAD_STACK_LIMITS KernelBaseFunction;
    HMODULE Kernel32;
    HMODULE KernelBase;
    DWORD Error;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        ExitProcess((DWORD)(((ULONG_PTR)NtCurrentTeb()->NtTib.StackBase -
                             (ULONG_PTR)NtCurrentTeb()->DeallocationStack) / 1024));
    }

    CheckInitialThreadReserve(20000, 256);
    CheckInitialThreadReserve(0x10000, 256);
    CheckInitialThreadReserve(0x100000, 1024);

    Kernel32 = GetModuleHandleW(L"kernel32.dll");
    Kernel32Function = (PGET_CURRENT_THREAD_STACK_LIMITS)(PVOID)GetProcAddress(Kernel32, "GetCurrentThreadStackLimits");
    ok(Kernel32Function != NULL, "GetCurrentThreadStackLimits is not exported by kernel32\n");
    if (Kernel32Function)
        CheckFunction(Kernel32Function, "kernel32");

    KernelBase = LoadLibraryW(L"kernelbase.dll");
    Error = GetLastError();
    ok(KernelBase != NULL, "Failed to load kernelbase.dll: %lu\n", Error);
    KernelBaseFunction = NULL;
    if (KernelBase)
        KernelBaseFunction = (PGET_CURRENT_THREAD_STACK_LIMITS)(PVOID)GetProcAddress(KernelBase, "GetCurrentThreadStackLimits");
    ok(KernelBaseFunction != NULL, "GetCurrentThreadStackLimits is not exported by kernelbase\n");
    if (KernelBaseFunction)
        CheckFunction(KernelBaseFunction, "kernelbase");

    if (KernelBase)
        FreeLibrary(KernelBase);
}
