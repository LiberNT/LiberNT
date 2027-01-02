/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Flags, results and errors of the module functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdeadbeef
#define IS_DATA(Module) (((ULONG_PTR)(Module) & 3) != 0)

#define EXPECT(Call, Result, Error) \
    do { ULONG_PTR Got; DWORD Last; SetLastError(KEPT); Got = (ULONG_PTR)(Call); Last = GetLastError(); \
         ok(Got == (ULONG_PTR)(Result), "%s: result %Ix, expected %Ix\n", \
            #Call, (size_t)Got, (size_t)(ULONG_PTR)(Result)); \
         ok(Last == (DWORD)(Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

static WCHAR SystemDll[MAX_PATH];

static void
CheckLoad(int Line, PCWSTR Name, DWORD Flags, BOOL Data, DWORD Error)
{
    HMODULE Module;
    DWORD Last;

    SetLastError(KEPT);
    Module = LoadLibraryExW(Name, NULL, Flags);
    Last = GetLastError();
    ok_(__FILE__, Line)((Module != NULL) == (Error == KEPT || Error == ERROR_SUCCESS), "'%S' %lx: module %p\n", Name, Flags, Module);
    ok_(__FILE__, Line)(Last == Error, "'%S' %lx: error %lu, expected %lu\n", Name, Flags, Last, Error);
    if (Module)
    {
        ok_(__FILE__, Line)(IS_DATA(Module) == Data, "'%S' %lx: module %p\n", Name, Flags, Module);
        ok_(__FILE__, Line)(FreeLibrary(Module), "'%S' %lx: not freed\n", Name, Flags);
    }
}

static void
TestLoadFlags(void)
{
    static const DWORD Code[] = { 0, DONT_RESOLVE_DLL_REFERENCES, LOAD_WITH_ALTERED_SEARCH_PATH, 0x10, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x1800 };
    static const DWORD Data[] = { 2, 3, 0x20, 0x21, 0x22, 0x40, 0x41, 0x60, 0x82, 0x802, 0x1002 };
    static const DWORD Wrong[] = { 0x42, 0x62, 0x43, 0x10000, 0x10002, 0x40002, 0x80000000 };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Code); i++)
    {
        /* Neither the directory of the program nor the added ones have it */
        CheckLoad(__LINE__, L"cabinet.dll", Code[i], FALSE,
                  Code[i] == LOAD_LIBRARY_SEARCH_APPLICATION_DIR || Code[i] == LOAD_LIBRARY_SEARCH_USER_DIRS ? ERROR_MOD_NOT_FOUND : KEPT);
        CheckLoad(__LINE__, SystemDll, Code[i], FALSE, KEPT);
        CheckLoad(__LINE__, L"nosuch.dll", Code[i], FALSE, ERROR_MOD_NOT_FOUND);
        CheckLoad(__LINE__, L"C:\\nodir\\nosuch.dll", Code[i], FALSE, ERROR_MOD_NOT_FOUND);
    }
    for (i = 0; i < ARRAYSIZE(Data); i++)
    {
        CheckLoad(__LINE__, L"cabinet.dll", Data[i], TRUE, ERROR_SUCCESS);
        CheckLoad(__LINE__, SystemDll, Data[i], TRUE, ERROR_SUCCESS);
        CheckLoad(__LINE__, L"nosuch.dll", Data[i], TRUE, ERROR_FILE_NOT_FOUND);
        CheckLoad(__LINE__, L"kernel32.dll", Data[i], FALSE, KEPT);
    }
    for (i = 0; i < ARRAYSIZE(Wrong); i++)
    {
        CheckLoad(__LINE__, L"cabinet.dll", Wrong[i], FALSE, ERROR_INVALID_PARAMETER);
        CheckLoad(__LINE__, L"nosuch.dll", Wrong[i], FALSE, ERROR_INVALID_PARAMETER);
    }
    for (i = 16; i < 32; i++)
        CheckLoad(__LINE__, L"cabinet.dll", 1UL << i, FALSE, ERROR_INVALID_PARAMETER);

    CheckLoad(__LINE__, L"cabinet.dll", 4, FALSE, APPMODEL_ERROR_NO_PACKAGE);
    CheckLoad(__LINE__, L"nosuch.dll", 4, FALSE, APPMODEL_ERROR_NO_PACKAGE);
    CheckLoad(__LINE__, L"nosuch.dll", LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR, FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(LoadLibraryExW(L"cabinet.dll", (HANDLE)5, 0), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(LoadLibraryExA("cabinet.dll", (HANDLE)5, 0), NULL, ERROR_INVALID_PARAMETER);
}

static void
TestLoadNames(void)
{
    static const DWORD Flags[] = { 0, 1, 2, 0x20, 0x40 };
    static WCHAR Long[70000];
    static CHAR LongA[70000];
    WCHAR Directory[MAX_PATH], Self[MAX_PATH];
    ULONG i;

    GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        BOOL Data = Flags[i] > 1;

        CheckLoad(__LINE__, L"", Flags[i], Data, ERROR_INVALID_PARAMETER);
        CheckLoad(__LINE__, L" ", Flags[i], Data, ERROR_INVALID_PARAMETER);
        CheckLoad(__LINE__, L"   ", Flags[i], Data, ERROR_INVALID_PARAMETER);
        CheckLoad(__LINE__, NULL, Flags[i], Data, ERROR_INVALID_PARAMETER);
        CheckLoad(__LINE__, L"cabinet", Flags[i], Data, Data ? ERROR_SUCCESS : KEPT);
        CheckLoad(__LINE__, L"cabinet.dll  ", Flags[i], Data, Data ? ERROR_SUCCESS : KEPT);
        CheckLoad(__LINE__, L"cabinet.", Flags[i], Data, Data ? ERROR_FILE_NOT_FOUND : ERROR_MOD_NOT_FOUND);
        CheckLoad(__LINE__, L"a*b", Flags[i], Data, Data ? ERROR_FILE_NOT_FOUND : ERROR_MOD_NOT_FOUND);
        CheckLoad(__LINE__, Directory, Flags[i], Data, Data ? ERROR_ACCESS_DENIED : ERROR_MOD_NOT_FOUND);
    }

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    EXPECT(LoadLibraryExW(Self, NULL, 0), GetModuleHandleW(NULL), KEPT);
    EXPECT(LoadLibraryExW(Self, NULL, LOAD_LIBRARY_AS_DATAFILE), GetModuleHandleW(NULL), KEPT);

    for (i = 0; i < 300; i++)
    {
        Long[i] = L'x';
        LongA[i] = 'x';
    }
    EXPECT(LoadLibraryW(Long), NULL, ERROR_MOD_NOT_FOUND);
    EXPECT(LoadLibraryA(LongA), NULL, ERROR_MOD_NOT_FOUND);
    EXPECT(LoadLibraryExA(LongA, NULL, LOAD_LIBRARY_AS_DATAFILE), NULL, ERROR_FILE_NOT_FOUND);
    EXPECT(GetModuleHandleW(Long), NULL, ERROR_MOD_NOT_FOUND);
    EXPECT(GetModuleHandleA(LongA), NULL, ERROR_MOD_NOT_FOUND);
    for (i = 300; i < ARRAYSIZE(Long) - 1; i++)
    {
        Long[i] = L'x';
        LongA[i] = 'x';
    }
    EXPECT(LoadLibraryW(Long), NULL, ERROR_FILENAME_EXCED_RANGE);
    EXPECT(LoadLibraryA(LongA), NULL, ERROR_FILENAME_EXCED_RANGE);
    EXPECT(GetModuleHandleW(Long), NULL, ERROR_FILENAME_EXCED_RANGE);
    EXPECT(GetModuleHandleA(LongA), NULL, ERROR_FILENAME_EXCED_RANGE);
}

static void
TestFileNames(void)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll"), Data;
    WCHAR Name[MAX_PATH], Full[MAX_PATH];
    CHAR NameA[MAX_PATH];
    DWORD Length = GetModuleFileNameW(Kernel32, Full, ARRAYSIZE(Full)), Sizes[] = { 1, 3, Length - 1, Length }, i;

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        winetest_push_context("%lu", Sizes[i]);
        memset(Name, 0x55, sizeof(Name));
        EXPECT(GetModuleFileNameW(Kernel32, Name, Sizes[i]), Sizes[i], ERROR_INSUFFICIENT_BUFFER);
        ok(!memcmp(Name, Full, (Sizes[i] - 1) * sizeof(WCHAR)) && !Name[Sizes[i] - 1] && Name[Sizes[i]] == 0x5555, "wrong buffer\n");
        memset(NameA, 0x55, sizeof(NameA));
        EXPECT(GetModuleFileNameA(Kernel32, NameA, Sizes[i]), Sizes[i], ERROR_INSUFFICIENT_BUFFER);
        ok(!NameA[Sizes[i] - 1] && NameA[Sizes[i]] == 0x55, "wrong buffer\n");
        winetest_pop_context();
    }
    EXPECT(GetModuleFileNameW(Kernel32, Name, Length + 1), Length, ERROR_SUCCESS);
    EXPECT(GetModuleFileNameA(Kernel32, NameA, Length + 1), Length, ERROR_SUCCESS);
    EXPECT(GetModuleFileNameW(Kernel32, NULL, 0), 0, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(GetModuleFileNameA(Kernel32, NULL, 0), 0, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(GetModuleFileNameW((HMODULE)0x12340000, Name, ARRAYSIZE(Name)), 0, ERROR_MOD_NOT_FOUND);
    ok(Name[0] == 0, "first %x\n", Name[0]);
    NameA[0] = 0x55;
    EXPECT(GetModuleFileNameA((HMODULE)0x12340000, NameA, ARRAYSIZE(NameA)), 0, ERROR_MOD_NOT_FOUND);
    ok(NameA[0] == 0x55, "first %x\n", NameA[0]);

    Data = LoadLibraryExW(L"cabinet.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(IS_DATA(Data), "module %p\n", Data);
    Name[0] = 0x5555;
    EXPECT(GetModuleFileNameW(Data, Name, ARRAYSIZE(Name)), 0, ERROR_MOD_NOT_FOUND);
    ok(Name[0] == 0x5555, "first %x\n", Name[0]);
    EXPECT(GetProcAddress(Data, "FDICreate"), NULL, ERROR_MOD_NOT_FOUND);
    EXPECT(DisableThreadLibraryCalls(Data), FALSE, ERROR_MOD_NOT_FOUND);
    FreeLibrary(Data);
    EXPECT(DisableThreadLibraryCalls(NULL), FALSE, ERROR_MOD_NOT_FOUND);
    EXPECT(DisableThreadLibraryCalls(GetModuleHandleW(L"ntdll.dll")), TRUE, KEPT);
}

static void
TestHandles(void)
{
    static const PCWSTR Missing[] = { L"", L"nosuch", L"kernel32.", L"kernel32 ", L" kernel32", L"kernel32.dll ", L"C:\\x\\kernel32.dll",
                                      L"\\\\?\\kernel32.dll", L"api-ms-win-core-nosuch-l1-1-0", L"kernel32.exe", L"/kernel32.dll" };
    static const PCWSTR Loaded[] = { L"kernel32", L"KERNEL32.DLL", L"system32\\kernel32.dll" };
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll"), Self = GetModuleHandleW(NULL), Module;
    PCWSTR Inside = (PCWSTR)GetProcAddress(Kernel32, "Sleep");
    PCWSTR Outside = (PCWSTR)&Module;
    DWORD Flags;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Missing); i++)
    {
        winetest_push_context("'%S'", Missing[i]);
        EXPECT(GetModuleHandleW(Missing[i]), NULL, ERROR_MOD_NOT_FOUND);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAYSIZE(Loaded); i++)
        EXPECT(GetModuleHandleW(Loaded[i]), Kernel32, KEPT);
    EXPECT(GetModuleHandleA("kernel32"), Kernel32, KEPT);
    EXPECT(GetModuleHandleA(NULL), Self, KEPT);
    EXPECT(GetModuleHandleA(""), NULL, ERROR_MOD_NOT_FOUND);

    for (Flags = 0; Flags < 16; Flags++)
    {
        BOOL Valid = !(Flags & 8) && (Flags & 3) != 3;
        BOOL FromAddress = (Flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) != 0;

        winetest_push_context("%lx", Flags);
        Module = (HMODULE)5;
        EXPECT(GetModuleHandleExW(Flags, FromAddress ? Inside : L"kernel32", &Module), Valid, Valid ? KEPT : ERROR_INVALID_PARAMETER);
        ok(Module == (Valid ? Kernel32 : NULL), "module %p\n", Module);
        Module = (HMODULE)5;
        EXPECT(GetModuleHandleExA(Flags, FromAddress ? (PCSTR)Inside : "kernel32", &Module), Valid, Valid ? KEPT : ERROR_INVALID_PARAMETER);
        ok(Module == (Valid ? Kernel32 : NULL), "module %p\n", Module);
        Module = (HMODULE)5;
        EXPECT(GetModuleHandleExW(Flags, FromAddress ? Outside : L"nosuch", &Module), FALSE, Valid ? ERROR_MOD_NOT_FOUND : ERROR_INVALID_PARAMETER);
        ok(Module == NULL, "module %p\n", Module);
        Module = (HMODULE)5;
        Valid = Valid && !FromAddress;
        EXPECT(GetModuleHandleExW(Flags, NULL, &Module), Valid, Valid ? KEPT : ERROR_INVALID_PARAMETER);
        ok(Module == (Valid ? Self : NULL), "module %p\n", Module);
        winetest_pop_context();
    }
    EXPECT(GetModuleHandleExW(0, L"kernel32", NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetModuleHandleExA(0, "kernel32", NULL), FALSE, ERROR_INVALID_PARAMETER);

    EXPECT(GetProcAddress(Kernel32, "nosuch"), NULL, ERROR_PROC_NOT_FOUND);
    EXPECT(GetProcAddress(Kernel32, "sleep"), NULL, ERROR_PROC_NOT_FOUND);
    EXPECT(GetProcAddress(Kernel32, ""), NULL, ERROR_PROC_NOT_FOUND);
    EXPECT(GetProcAddress(Kernel32, NULL), NULL, ERROR_INVALID_PARAMETER);
    EXPECT(GetProcAddress(Kernel32, (PCSTR)60000), NULL, ERROR_INVALID_ORDINAL);
    EXPECT(GetProcAddress(NULL, "nosuch"), NULL, ERROR_PROC_NOT_FOUND);
    EXPECT(GetProcAddress((HMODULE)0x1234, "nosuch"), NULL, ERROR_MOD_NOT_FOUND);
}

static DWORD WINAPI
FreeAndExit(PVOID Module)
{
    FreeLibraryAndExitThread(Module, 77);
}

static void
TestReferences(void)
{
    HMODULE Module, Same;
    HANDLE Thread;
    DWORD Code;

    ok(GetModuleHandleW(L"cabinet.dll") == NULL, "cabinet is loaded\n");
    Module = LoadLibraryW(L"cabinet.dll");
    ok(Module != NULL, "error %lu\n", GetLastError());
    ok(GetModuleHandleExW(0, L"cabinet", &Same) && Same == Module, "module %p\n", Same);
    ok(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)GetProcAddress(Module, "FDICreate"), &Same) && Same == Module, "module %p\n", Same);
    ok(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, L"cabinet", &Same) && Same == Module, "module %p\n", Same);
    FreeLibrary(Module);
    FreeLibrary(Module);
    ok(GetModuleHandleW(L"cabinet.dll") == Module, "cabinet was unloaded\n");
    Thread = CreateThread(NULL, 0, FreeAndExit, Module, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    ok(GetExitCodeThread(Thread, &Code) && Code == 77, "exit code %lu\n", Code);
    CloseHandle(Thread);
    ok(GetModuleHandleW(L"cabinet.dll") == NULL, "cabinet is still loaded\n");
    EXPECT(FreeLibrary(NULL), FALSE, ERROR_MOD_NOT_FOUND);

    Module = LoadLibraryExW(L"cabinet.dll", NULL, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    Same = LoadLibraryExW(L"cabinet.dll", NULL, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    ok(IS_DATA(Module) && IS_DATA(Same) && Module != Same, "modules %p %p\n", Module, Same);
    FreeLibrary(Same);
    FreeLibrary(Module);

    Module = LoadLibraryW(L"version.dll");
    ok(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN, L"version", &Same) && Same == Module, "module %p\n", Same);
    FreeLibrary(Module);
    FreeLibrary(Module);
    FreeLibrary(Module);
    ok(GetModuleHandleW(L"version.dll") == Module, "a pinned module was unloaded\n");
}

static void
TestLoadModule(void)
{
    struct
    {
        PSTR Environment, CommandLine;
        PWORD Show;
        DWORD Reserved;
    } Block;
    BOOL (WINAPI *Register)(HMODULE, PCSTR, PCSTR, PCSTR, PVOID, PVOID, PVOID);
    WORD Show[2] = { 2, 0 };
    CHAR Tail[] = "\7/c exit", Path[MAX_PATH], Junk[MAX_PATH];
    HANDLE File;
    DWORD Written;

    Block.Environment = NULL;
    Block.CommandLine = Tail;
    Block.Show = Show;
    Block.Reserved = 0;

    ok(LoadModule("cmd.exe", &Block) == 33, "error %lu\n", GetLastError());
    ok(LoadModule("CMD", &Block) == 33, "error %lu\n", GetLastError());
    EXPECT(LoadModule("nosuch.exe", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("nodir\\nosuch.exe", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("C:\\nodir\\nosuch.exe", &Block), 3, ERROR_PATH_NOT_FOUND);
    EXPECT(LoadModule("\\nodir\\nosuch.exe", &Block), 3, ERROR_PATH_NOT_FOUND);
    EXPECT(LoadModule("C:nodir\\nosuch.exe", &Block), 3, ERROR_PATH_NOT_FOUND);
    EXPECT(LoadModule(".\\nodir\\nosuch.exe", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("..\\nodir\\nosuch.exe", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("\\nosuch.exe", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("C:\\nodir\\", &Block), 2, ERROR_FILE_NOT_FOUND);
    EXPECT(LoadModule("C:\\", &Block), 0, ERROR_ACCESS_DENIED);
    EXPECT(LoadModule("", &Block), 2, ERROR_INVALID_PARAMETER);
    GetSystemDirectoryA(Path, ARRAYSIZE(Path));
    EXPECT(LoadModule(Path, &Block), 0, ERROR_ACCESS_DENIED);
    strcat(Path, "\\cabinet.dll");
    EXPECT(LoadModule(Path, &Block), 11, ERROR_BAD_EXE_FORMAT);

    GetTempPathA(ARRAYSIZE(Junk), Junk);
    strcat(Junk, "lntjunk.txt");
    File = CreateFileA(Junk, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(WriteFile(File, "junkjunk", 8, &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT(LoadModule(Junk, &Block), 11, ERROR_BAD_EXE_FORMAT);
    DeleteFileA(Junk);

    Block.Reserved = 1;
    EXPECT(LoadModule("cmd.exe", &Block), 0, ERROR_INVALID_PARAMETER);
    Block.Reserved = 0;
    Show[0] = 3;
    EXPECT(LoadModule("cmd.exe", &Block), 0, ERROR_INVALID_PARAMETER);

    Register = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "UTRegister");
    ok(Register != NULL, "UTRegister is missing\n");
    if (Register)
        EXPECT(Register(NULL, "a", "b", "c", NULL, NULL, NULL), FALSE, ERROR_SUCCESS);
}

START_TEST(ModuleFunctions)
{
    GetSystemDirectoryW(SystemDll, ARRAYSIZE(SystemDll));
    wcscat(SystemDll, L"\\cabinet.dll");
    TestLoadFlags();
    TestLoadNames();
    TestFileNames();
    TestHandles();
    TestReferences();
    TestLoadModule();
}
