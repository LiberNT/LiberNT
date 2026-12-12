/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the deprecated symbol enumeration and file search helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>

typedef BOOL (WINAPI *ENUM_SYM)(HANDLE, ULONG64, PSYM_ENUMERATESYMBOLS_CALLBACK, PVOID);
typedef BOOL (WINAPI *ENUM_W64)(HANDLE, ULONG64, PSYM_ENUMSYMBOLS_CALLBACK64W, PVOID);
typedef BOOL (WINAPI *FIND_IN_PATH)(HANDLE, PCSTR, PCSTR, PVOID, DWORD, DWORD, DWORD, PSTR);
typedef BOOL (WINAPI *FIND_IN_SEARCH_PATH)(HANDLE, PCSTR, PCSTR, DWORD, DWORD, DWORD, PSTR);

struct counter
{
    ULONG Count, StopAt;
    ULONG64 Address;
    ULONG Size;
};

static BOOL CALLBACK CountInfo(PSYMBOL_INFO Symbol, ULONG Size, PVOID Context)
{
    struct counter *Counter = Context;

    Counter->Count++;
    if (!strcmp(Symbol->Name, "CreateFileW"))
    {
        Counter->Address = Symbol->Address;
        Counter->Size = Size;
    }
    return !Counter->StopAt || Counter->Count < Counter->StopAt;
}

static BOOL CALLBACK CountWide(PCWSTR Name, DWORD64 Address, ULONG Size, PVOID Context)
{
    struct counter *Counter = Context;

    Counter->Count++;
    if (!wcscmp(Name, L"CreateFileW"))
    {
        Counter->Address = Address;
        Counter->Size = Size;
    }
    return !Counter->StopAt || Counter->Count < Counter->StopAt;
}

static VOID TestModule(PCWSTR ModuleName)
{
    static const char *const Names[] =
    {
        "SymEnumSym", "SymEnumerateSymbolsW64", "SymEnumerateSymbolsW", "FindFileInPath", "FindFileInSearchPath",
        "SymGetLineFromName64", "SymGetLineFromName",
    };
    HMODULE Module = LoadLibraryW(ModuleName), Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)((BYTE *)Kernel32 + ((PIMAGE_DOS_HEADER)Kernel32)->e_lfanew);
    DWORD Stamp = Nt->FileHeader.TimeDateStamp, ImageSize = Nt->OptionalHeader.SizeOfImage;
    HANDLE Process = GetCurrentProcess();
    ULONG64 Base;
    char Path[MAX_PATH], System[MAX_PATH], Found[MAX_PATH + 1], Expected[MAX_PATH];
    struct counter Reference = { 0 }, Counter;
    ENUM_SYM EnumSym;
    ENUM_W64 EnumW64, EnumW;
    FIND_IN_PATH FindInPath;
    FIND_IN_SEARCH_PATH FindInSearchPath;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        ok(GetProcAddress(Module, Names[i]) != NULL, "%ls lacks %s\n", ModuleName, Names[i]);
    EnumSym = (ENUM_SYM)GetProcAddress(Module, "SymEnumSym");
    EnumW64 = (ENUM_W64)GetProcAddress(Module, "SymEnumerateSymbolsW64");
    EnumW = sizeof(void *) == 8 ? (ENUM_W64)GetProcAddress(Module, "SymEnumerateSymbolsW") : NULL;
    FindInPath = (FIND_IN_PATH)GetProcAddress(Module, "FindFileInPath");
    FindInSearchPath = (FIND_IN_SEARCH_PATH)GetProcAddress(Module, "FindFileInSearchPath");
    if (!EnumSym || !EnumW64 || !FindInPath || !FindInSearchPath)
        return;

    ok(SymInitialize(Process, NULL, FALSE), "SymInitialize failed: %lu\n", GetLastError());
    GetModuleFileNameA(Kernel32, Path, ARRAYSIZE(Path));
    Base = SymLoadModuleEx(Process, NULL, Path, NULL, (DWORD64)(ULONG_PTR)Kernel32, 0, NULL, 0);
    ok(Base == (ULONG64)(ULONG_PTR)Kernel32, "SymLoadModuleEx: %I64x\n", Base);

    ok(SymEnumSymbols(Process, Base, NULL, CountInfo, &Reference) && Reference.Count > 100 && Reference.Address,
       "%ls: reference enumeration %lu\n", ModuleName, Reference.Count);
    memset(&Counter, 0, sizeof(Counter));
    ok(EnumSym(Process, Base, CountInfo, &Counter) && Counter.Count == Reference.Count &&
       Counter.Address == Reference.Address && Counter.Size == Reference.Size,
       "%ls: SymEnumSym %lu of %lu\n", ModuleName, Counter.Count, Reference.Count);
    memset(&Counter, 0, sizeof(Counter));
    Counter.StopAt = 3;
    ok(EnumSym(Process, Base, CountInfo, &Counter) && Counter.Count == 3, "%ls: SymEnumSym stop %lu\n", ModuleName,
       Counter.Count);
    memset(&Counter, 0, sizeof(Counter));
    ok(EnumW64(Process, Base, CountWide, &Counter) && Counter.Count == Reference.Count &&
       Counter.Address == Reference.Address && Counter.Size == Reference.Size,
       "%ls: SymEnumerateSymbolsW64 %lu of %lu\n", ModuleName, Counter.Count, Reference.Count);
    memset(&Counter, 0, sizeof(Counter));
    Counter.StopAt = 3;
    ok(EnumW64(Process, Base, CountWide, &Counter) && Counter.Count == 3, "%ls: SymEnumerateSymbolsW64 stop %lu\n",
       ModuleName, Counter.Count);
    memset(&Counter, 0, sizeof(Counter));
    ok(EnumW64(Process, 0x1234, CountWide, &Counter) && !Counter.Count, "%ls: unknown base\n", ModuleName);
    memset(&Counter, 0, sizeof(Counter));
    ok(EnumSym(Process, 0x1234, CountInfo, &Counter) && !Counter.Count, "%ls: SymEnumSym unknown base\n", ModuleName);
    memset(&Counter, 0, sizeof(Counter));
    ok(SymEnumSymbols(Process, 0x1234, NULL, CountInfo, &Counter) && !Counter.Count,
       "%ls: SymEnumSymbols unknown base\n", ModuleName);
    SetLastError(0xdeadbeef);
    ok(!EnumW64((HANDLE)(ULONG_PTR)0x1234, Base, CountWide, &Counter) && GetLastError() == ERROR_INVALID_HANDLE,
       "%ls: unknown process %lu\n", ModuleName, GetLastError());
    if (EnumW)
    {
        memset(&Counter, 0, sizeof(Counter));
        ok(EnumW(Process, Base, CountWide, &Counter) && Counter.Count == Reference.Count,
           "%ls: SymEnumerateSymbolsW %lu of %lu\n", ModuleName, Counter.Count, Reference.Count);
    }

    GetSystemDirectoryA(System, ARRAYSIZE(System));
    snprintf(Expected, sizeof(Expected), "%s\\kernel32.dll", System);
    Found[0] = 0;
    ok(FindInPath(Process, System, "kernel32.dll", (PVOID)(ULONG_PTR)Stamp, ImageSize, 0, SSRVOPT_DWORD, Found) &&
       !_stricmp(Found, Expected), "%ls: FindFileInPath [%s]\n", ModuleName, Found);
    Found[0] = 0;
    ok(FindInPath(Process, System, "kernel32.dll", (PVOID)(ULONG_PTR)(Stamp + 1), ImageSize, 0, SSRVOPT_DWORD, Found) &&
       !_stricmp(Found, Expected), "%ls: FindFileInPath other stamp [%s]\n", ModuleName, Found);
    SetLastError(0xdeadbeef);
    ok(!FindInPath(Process, System, "nosuchfile.dll", (PVOID)(ULONG_PTR)Stamp, ImageSize, 0, SSRVOPT_DWORD, Found) &&
       GetLastError() == ERROR_FILE_NOT_FOUND, "%ls: FindFileInPath missing %lu\n", ModuleName, GetLastError());
    Found[0] = 0;
    ok(FindInSearchPath(Process, System, "kernel32.dll", Stamp, ImageSize, 0, Found) && !_stricmp(Found, Expected),
       "%ls: FindFileInSearchPath [%s]\n", ModuleName, Found);
    Found[0] = 0;
    ok(FindInSearchPath(Process, System, "kernel32.dll", 0, 0, 0, Found) && !_stricmp(Found, Expected),
       "%ls: FindFileInSearchPath without id [%s]\n", ModuleName, Found);
    SetLastError(0xdeadbeef);
    ok(!FindInSearchPath(Process, System, "nosuchfile.dll", Stamp, ImageSize, 0, Found) &&
       GetLastError() == ERROR_FILE_NOT_FOUND, "%ls: FindFileInSearchPath missing %lu\n", ModuleName, GetLastError());
    Found[0] = 0;
    ok(SymFindFileInPath(Process, System, "kernel32.dll", (PVOID)(ULONG_PTR)Stamp, ImageSize, 0, SSRVOPT_DWORD, Found,
                         NULL, NULL) && !_stricmp(Found, Expected), "%ls: SymFindFileInPath [%s]\n", ModuleName, Found);
    SymCleanup(Process);
}

START_TEST(LegacyHelpers)
{
    TestModule(L"dbghelp.dll");
    TestModule(L"imagehlp.dll");
}
