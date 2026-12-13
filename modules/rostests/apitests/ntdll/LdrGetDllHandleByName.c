/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test for LdrGetDllHandleByName
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *FN_LdrGetDllHandleByName)(PUNICODE_STRING, PUNICODE_STRING, PVOID *);

static FN_LdrGetDllHandleByName pLdrGetDllHandleByName;

static NTSTATUS
ByName(PCWSTR BaseName, PCWSTR FullName, PVOID *Handle)
{
    UNICODE_STRING Base, Full;

    if (BaseName)
        RtlInitUnicodeString(&Base, BaseName);
    if (FullName)
        RtlInitUnicodeString(&Full, FullName);
    *Handle = (PVOID)1;
    return pLdrGetDllHandleByName(BaseName ? &Base : NULL, FullName ? &Full : NULL, Handle);
}

static
PVOID
AllocationBase(PVOID Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!VirtualQuery(Address, &Info, sizeof(Info)))
        return NULL;
    return Info.AllocationBase;
}

static
VOID
ImageNamedNtdllChild(VOID)
{
    PVOID Ntdll = AllocationBase((PVOID)NtQueryInformationProcess);
    PVOID Image = GetModuleHandleW(NULL);
    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    NTSTATUS Status;
    PVOID Handle;

    ok(Ntdll != NULL && Ntdll != Image, "ntdll imports bound to %p, the image is at %p\n", Ntdll, Image);
    ok(GetModuleHandleW(L"ntdll.dll") == Ntdll, "GetModuleHandleW returned %p, ntdll is at %p, the image at %p\n",
       GetModuleHandleW(L"ntdll.dll"), Ntdll, Image);
    Status = ByName(L"ntdll.dll", NULL, &Handle);
    ok(Status == STATUS_SUCCESS, "base name: status 0x%08lx\n", Status);
    ok(Handle == Ntdll, "base name: handle %p, ntdll is at %p, the image at %p\n", Handle, Ntdll, Image);
    ok(hKernel32 != NULL, "kernel32 is not loaded\n");
    if (hKernel32)
        ok(AllocationBase((PVOID)GetProcAddress(hKernel32, "AcquireSRWLockExclusive")) == Ntdll,
           "kernel32 forwarder resolved into %p, ntdll is at %p, the image at %p\n",
           AllocationBase((PVOID)GetProcAddress(hKernel32, "AcquireSRWLockExclusive")), Ntdll, Image);
}

static
VOID
ImageNamedNtdll(VOID)
{
    WCHAR Self[MAX_PATH], Dir[MAX_PATH], Copy[MAX_PATH + 16], CommandLine[MAX_PATH + 48];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo = { 0 };

    ok(GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)) != 0, "GetModuleFileNameW failed: %lu\n", GetLastError());
    ok(GetTempPathW(ARRAYSIZE(Dir), Dir) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    StringCchCatW(Dir, ARRAYSIZE(Dir), L"ldrgetdllhandlebyname");
    CreateDirectoryW(Dir, NULL);
    StringCchPrintfW(Copy, ARRAYSIZE(Copy), L"%s\\ntdll.dll", Dir);
    ok(CopyFileW(Self, Copy, FALSE), "CopyFileW failed: %lu\n", GetLastError());
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" LdrGetDllHandleByName child", Copy);
    ok(CreateProcessW(Copy, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo),
       "CreateProcessW failed: %lu\n", GetLastError());
    if (ProcessInfo.hProcess)
    {
        winetest_wait_child_process(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hThread);
    }
    DeleteFileW(Copy);
    RemoveDirectoryW(Dir);
}

START_TEST(LdrGetDllHandleByName)
{
    static const PCWSTR Candidates[] = { L"loadperf.dll", L"t2embed.dll", L"cryptdll.dll", L"sfc.dll" };
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    WCHAR FullPath[MAX_PATH], UpperPath[MAX_PATH];
    HMODULE hLoaded;
    NTSTATUS Status;
    PVOID Handle;
    UINT i;
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    pLdrGetDllHandleByName = (FN_LdrGetDllHandleByName)GetProcAddress(hNtdll, "LdrGetDllHandleByName");
    ok(pLdrGetDllHandleByName != NULL, "ntdll!LdrGetDllHandleByName is missing\n");
    if (!pLdrGetDllHandleByName)
        return;

    if (argc >= 3 && !strcmp(argv[2], "child"))
    {
        ImageNamedNtdllChild();
        return;
    }
    ImageNamedNtdll();

    ok(GetModuleFileNameW(hNtdll, FullPath, ARRAYSIZE(FullPath)) != 0, "GetModuleFileNameW failed\n");
    for (i = 0; FullPath[i]; i++)
        UpperPath[i] = towupper(FullPath[i]);
    UpperPath[i] = UNICODE_NULL;

    Status = ByName(L"ntdll.dll", NULL, &Handle);
    ok(Status == STATUS_SUCCESS, "base name: status 0x%08lx\n", Status);
    ok(Handle == hNtdll, "base name: handle %p\n", Handle);

    Status = ByName(L"NTDLL.DLL", NULL, &Handle);
    ok(Status == STATUS_SUCCESS, "upper-case base name: status 0x%08lx\n", Status);
    ok(Handle == hNtdll, "upper-case base name: handle %p\n", Handle);

    Status = ByName(L"ntdll", NULL, &Handle);
    ok(Status == STATUS_DLL_NOT_FOUND, "base name without extension: status 0x%08lx\n", Status);
    ok(Handle == (PVOID)1, "base name without extension: handle %p\n", Handle);

    Status = ByName(L"liberntnotloaded.dll", NULL, &Handle);
    ok(Status == STATUS_DLL_NOT_FOUND, "module not loaded: status 0x%08lx\n", Status);
    ok(Handle == (PVOID)1, "module not loaded: handle %p\n", Handle);

    Status = ByName(NULL, FullPath, &Handle);
    ok(Status == STATUS_SUCCESS, "full name: status 0x%08lx\n", Status);
    ok(Handle == hNtdll, "full name: handle %p\n", Handle);

    Status = ByName(NULL, UpperPath, &Handle);
    ok(Status == STATUS_SUCCESS, "upper-case full name: status 0x%08lx\n", Status);
    ok(Handle == hNtdll, "upper-case full name: handle %p\n", Handle);

    Status = ByName(NULL, L"C:\\Windows\\ntdll.dll", &Handle);
    ok(Status == STATUS_DLL_NOT_FOUND, "full name in another directory: status 0x%08lx\n", Status);
    ok(Handle == (PVOID)1, "full name in another directory: handle %p\n", Handle);

    Status = ByName(L"ntdll.dll", FullPath, &Handle);
    ok(Status == STATUS_SUCCESS, "both names: status 0x%08lx\n", Status);
    ok(Handle == hNtdll, "both names: handle %p\n", Handle);

    Status = ByName(L"kernel32.dll", FullPath, &Handle);
    ok(Status == STATUS_DLL_NOT_FOUND, "names of different modules: status 0x%08lx\n", Status);
    ok(Handle == (PVOID)1, "names of different modules: handle %p\n", Handle);

    for (i = 0; i < ARRAYSIZE(Candidates); i++)
    {
        if (GetModuleHandleW(Candidates[i]))
            continue;
        hLoaded = LoadLibraryW(Candidates[i]);
        if (!hLoaded)
            continue;
        FreeLibrary(hLoaded);
        if (!GetModuleHandleW(Candidates[i]))
            break;
    }
    if (i == ARRAYSIZE(Candidates))
    {
        skip("no module unloads cleanly\n");
        return;
    }

    hLoaded = LoadLibraryW(Candidates[i]);
    ok(hLoaded != NULL, "LoadLibraryW(%ls) failed, error %lu\n", Candidates[i], GetLastError());
    if (!hLoaded)
        return;
    Status = ByName(Candidates[i], NULL, &Handle);
    ok(Status == STATUS_SUCCESS, "loaded module: status 0x%08lx\n", Status);
    ok(Handle == hLoaded, "loaded module: handle %p\n", Handle);
    ok(FreeLibrary(hLoaded), "FreeLibrary failed\n");
    ok(GetModuleHandleW(Candidates[i]) == hLoaded, "the lookup must take a module reference\n");
    if (GetModuleHandleW(Candidates[i]))
    {
        ok(FreeLibrary(hLoaded), "second FreeLibrary failed\n");
        ok(GetModuleHandleW(Candidates[i]) == NULL, "the second FreeLibrary must unload the module\n");
    }
}
