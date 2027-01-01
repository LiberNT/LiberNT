/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for FindPackagesByPackageFamily
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef LONG (WINAPI *PFIND_PACKAGES_BY_PACKAGE_FAMILY)(PCWSTR, UINT32, UINT32 *, PWSTR *, UINT32 *, WCHAR *, UINT32 *);

typedef LONG (WINAPI *PGET_PACKAGES_BY_PACKAGE_FAMILY)(PCWSTR, UINT32 *, PWSTR *, UINT32 *, WCHAR *);
typedef LONG (WINAPI *PGET_PACKAGE_PATH_BY_FULL_NAME)(PCWSTR, UINT32 *, PWSTR);

static VOID
CheckRelatedFunctions(
    _In_ HMODULE Module,
    _In_ PCSTR Provider)
{
    static const WCHAR Family[] = L"OpenAI.Codex_8wekyb3d8bbwe";
    static const WCHAR FullName[] = L"OpenAI.Codex_1.0.0.0_x64__8wekyb3d8bbwe";
    PGET_PACKAGES_BY_PACKAGE_FAMILY GetPackages;
    PGET_PACKAGE_PATH_BY_FULL_NAME GetPath;
    UINT32 Count, Length;
    WCHAR Buffer[8];
    LONG Result;

    GetPackages = (PGET_PACKAGES_BY_PACKAGE_FAMILY)(PVOID)GetProcAddress(Module, "GetPackagesByPackageFamily");
    GetPath = (PGET_PACKAGE_PATH_BY_FULL_NAME)(PVOID)GetProcAddress(Module, "GetPackagePathByFullName");
    ok(GetPackages != NULL && GetPath != NULL, "%s lacks an export\n", Provider);
    if (!GetPackages || !GetPath)
        return;

    Count = Length = 0;
    Result = GetPackages(Family, &Count, NULL, &Length, NULL);
    ok(Result == ERROR_SUCCESS && !Count && !Length, "%s: result %ld, %u, %u\n", Provider, Result, Count, Length);
    Count = Length = 0;
    Result = GetPackages(NULL, &Count, NULL, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: NULL family: result %ld\n", Provider, Result);
    Result = GetPackages(L"not-a-family", &Count, NULL, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: malformed family: result %ld\n", Provider, Result);
    Result = GetPackages(Family, NULL, NULL, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: NULL count: result %ld\n", Provider, Result);
    Result = GetPackages(Family, &Count, NULL, NULL, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: NULL length: result %ld\n", Provider, Result);
    Count = 5;
    Length = 7;
    Result = GetPackages(Family, &Count, NULL, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: sizes without buffers: result %ld\n", Provider, Result);
    ok(Count == 5 && Length == 7, "%s: sizes without buffers: %u, %u\n", Provider, Count, Length);

    Length = 0;
    Result = GetPath(FullName, &Length, NULL);
    ok(Result == ERROR_NOT_FOUND && !Length, "%s: missing package: result %ld, %u\n", Provider, Result, Length);
    Length = ARRAYSIZE(Buffer);
    Result = GetPath(FullName, &Length, Buffer);
    ok(Result == ERROR_NOT_FOUND, "%s: missing package with a buffer: result %ld, %u\n", Provider, Result, Length);
    Length = 0;
    Result = GetPath(NULL, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: NULL name: result %ld\n", Provider, Result);
    Result = GetPath(L"notafullname", &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: malformed name: result %ld\n", Provider, Result);
    Result = GetPath(FullName, NULL, NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "%s: NULL path length: result %ld\n", Provider, Result);
    Length = 7;
    Result = GetPath(FullName, &Length, NULL);
    ok(Result == ERROR_INVALID_PARAMETER && Length == 7, "%s: length without a buffer: result %ld, %u\n", Provider, Result, Length);
}

static VOID
CheckFunction(
    _In_ PFIND_PACKAGES_BY_PACKAGE_FAMILY Function,
    _In_ PCSTR Provider)
{
    UINT32 Count;
    UINT32 BufferLength;
    LONG Result;

    Count = 0;
    BufferLength = 0;
    Result = Function(L"OpenAI.Codex_8wekyb3d8bbwe", 0x10, &Count, NULL, &BufferLength, NULL, NULL);
    ok_long(Result, ERROR_SUCCESS);
    ok_long(Count, 0);
    ok_long(BufferLength, 0);

    Count = 0;
    BufferLength = 0;
    Result = Function(NULL, 0x10, &Count, NULL, &BufferLength, NULL, NULL);
    ok_long(Result, ERROR_INVALID_PARAMETER);

    Result = Function(L"not-a-family", 0x10, &Count, NULL, &BufferLength, NULL, NULL);
    ok_long(Result, ERROR_INVALID_PARAMETER);

    Result = Function(L"OpenAI.Codex_8wekyb3d8bbwe", 0x10, NULL, NULL, &BufferLength, NULL, NULL);
    ok_long(Result, ERROR_INVALID_PARAMETER);

    Result = Function(L"OpenAI.Codex_8wekyb3d8bbwe", 0x10, &Count, NULL, NULL, NULL, NULL);
    ok_long(Result, ERROR_INVALID_PARAMETER);

    Count = 0x11111111;
    BufferLength = 0x22222222;
    Result = Function(L"OpenAI.Codex_8wekyb3d8bbwe", 0x10, &Count, NULL, &BufferLength, NULL, NULL);
    ok_long(Result, ERROR_INVALID_PARAMETER);
    ok_long(Count, 0x11111111);
    ok_long(BufferLength, 0x22222222);

    trace("%s package-family contract complete\n", Provider);
}

START_TEST(FindPackagesByPackageFamily)
{
    PFIND_PACKAGES_BY_PACKAGE_FAMILY Kernel32Function;
    PFIND_PACKAGES_BY_PACKAGE_FAMILY KernelBaseFunction;
    DWORD Error;
    HMODULE Kernel32;
    HMODULE KernelBase;

    Kernel32 = GetModuleHandleW(L"kernel32.dll");
    Kernel32Function = (PFIND_PACKAGES_BY_PACKAGE_FAMILY)(PVOID)GetProcAddress(Kernel32, "FindPackagesByPackageFamily");
    ok(Kernel32Function != NULL, "FindPackagesByPackageFamily is not exported by kernel32\n");
    if (Kernel32Function)
        CheckFunction(Kernel32Function, "kernel32");
    CheckRelatedFunctions(Kernel32, "kernel32");

    KernelBase = LoadLibraryW(L"kernelbase.dll");
    Error = GetLastError();
    ok(KernelBase != NULL, "Failed to load kernelbase.dll: %lu\n", Error);
    KernelBaseFunction = KernelBase ? (PFIND_PACKAGES_BY_PACKAGE_FAMILY)(PVOID)GetProcAddress(KernelBase, "FindPackagesByPackageFamily") : NULL;
    ok(KernelBaseFunction != NULL, "FindPackagesByPackageFamily is not exported by kernelbase\n");
    if (KernelBaseFunction)
        CheckFunction(KernelBaseFunction, "kernelbase");

    if (KernelBase)
        CheckRelatedFunctions(KernelBase, "kernelbase");
    if (KernelBase)
        FreeLibrary(KernelBase);
}
