/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A module loaded from a file handle with an image path longer than MAX_PATH
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>

#define IMAGE_BASE 0x10000000ULL

static
VOID
CheckModule(ULONG Characters, DWORD64 Base)
{
    IMAGEHLP_MODULEW64 Module;

    ok(Base == IMAGE_BASE, "%lu characters: base 0x%I64x, error %lu\n", Characters, Base, GetLastError());
    if (Base == 0)
        return;

    ZeroMemory(&Module, sizeof(Module));
    Module.SizeOfStruct = sizeof(Module);
    ok(SymGetModuleInfoW64(GetCurrentProcess(), Base, &Module), "%lu characters: no module, error %lu\n", Characters, GetLastError());
    ok(!_wcsicmp(Module.ModuleName, L"image"), "%lu characters: module name '%S'\n", Characters, Module.ModuleName);
    ok(SymUnloadModule64(GetCurrentProcess(), Base), "%lu characters: not unloaded, error %lu\n", Characters, GetLastError());
}

START_TEST(LongImageName)
{
    static const ULONG Lengths[] = { 20, MAX_PATH - 1, MAX_PATH, MAX_PATH + 1, 300, 2000 };
    static const WCHAR FileName[] = L"\\image.dll";
    WCHAR Path[2048];
    CHAR PathA[2048];
    ULONG Index, Directory, Character;
    HANDLE File;

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The test program could not be opened, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    SymSetOptions(SYMOPT_DEFERRED_LOADS);
    ok(SymInitializeW(GetCurrentProcess(), L".", FALSE), "SymInitializeW failed with %lu\n", GetLastError());

    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        Directory = Lengths[Index] - (RTL_NUMBER_OF(FileName) - 1);
        for (Character = 0; Character < Directory; Character++)
            Path[Character] = L'd';
        CopyMemory(Path, L"C:\\", 3 * sizeof(WCHAR));
        CopyMemory(&Path[Directory], FileName, sizeof(FileName));
        for (Character = 0; Character <= Lengths[Index]; Character++)
            PathA[Character] = (CHAR)Path[Character];

        CheckModule(Lengths[Index], SymLoadModuleExW(GetCurrentProcess(), File, Path, NULL, IMAGE_BASE, 0, NULL, 0));
        CheckModule(Lengths[Index], SymLoadModuleEx(GetCurrentProcess(), File, PathA, NULL, IMAGE_BASE, 0, NULL, 0));
    }

    SymCleanup(GetCurrentProcess());
    CloseHandle(File);
}
