/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the loader with empty names and missing arguments, and what a failed call does with its results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

PVOID NTAPI RtlFindExportedRoutineByName(PVOID BaseAddress, PCSTR RoutineName);
NTSTATUS NTAPI LdrResolveDelayLoadsFromDll(PVOID ParentBase, PCSTR TargetDllName, ULONG Flags);

#define BAD     ((PVOID)(ULONG_PTR)0x10)
#define PRESET  ((PVOID)(ULONG_PTR)0x5A5A0)
#define NOTHING ((NTSTATUS)0xDEADFACE)
#define AV      STATUS_ACCESS_VIOLATION

/* Neither a fault nor a failure leaves the loader lock behind */
#define CALL(Call, ExpectedStatus, ExpectedRaise) \
    do \
    { \
        NTSTATUS Got = NOTHING, Raised = STATUS_SUCCESS; \
        _SEH2_TRY \
        { \
            Got = (NTSTATUS)(Call); \
        } \
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) \
        { \
            Raised = _SEH2_GetExceptionCode(); \
        } \
        _SEH2_END; \
        ok(Got == (NTSTATUS)(ExpectedStatus) && Raised == (NTSTATUS)(ExpectedRaise), "%s: returned 0x%lx, raised 0x%lx\n", #Call, Got, Raised); \
        ok(NtCurrentPeb()->LoaderLock->OwningThread == NULL, "%s: the loader lock is held\n", #Call); \
    } while (0)
#define RETURNS(Call, Status) CALL(Call, Status, STATUS_SUCCESS)
#define RAISES(Call, Status)  CALL(Call, NOTHING, Status)
#define LEFT(Variable) ok((PVOID)(Variable) == PRESET, "line %d: result %p\n", __LINE__, (PVOID)(Variable))

static UNICODE_STRING Name(USHORT Length, USHORT MaximumLength, PCWSTR Buffer)
{
    UNICODE_STRING String = { Length, MaximumLength, (PWSTR)Buffer };
    return String;
}

static WCHAR WindowsPath[MAX_PATH], SystemPath[MAX_PATH], TextPath[MAX_PATH];

/* A length of ALL is that of the text, and a question mark is the drive of the system */
#define ALL 0xFFFF

/* What the network says to a name without a share */
#define NETWORK ((NTSTATUS)0xDEADBEE0)

static const struct
{
    PCSTR Text;
    USHORT Length;
    SHORT Room;         /* of the buffer, beyond the length */
    PCWSTR Buffer;
    NTSTATUS Status;    /* of a load */
    NTSTATUS Raised;
    NTSTATUS Lookup;
} Names[] =
{
    { "no buffer, length 0", 0, 0, NULL, NOTHING, AV, NOTHING },
    { "no buffer, length 2", 2, 0, NULL, STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "no buffer, length 8", 8, 0, NULL, NOTHING, AV, NOTHING },
    { "no buffer, room for a character", 0, 2, NULL, STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "longer than its buffer", 26, -26, L"ldrabsent.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "loaded, longer than its buffer", 24, -2, L"kernel32.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "odd room", 26, 1, L"ldrabsent.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "API set, longer than its buffer", 62, -62, L"api-ms-win-core-file-l1-1-0.dll", STATUS_SUCCESS, 0, STATUS_SUCCESS },
    { "bad buffer, length 0", 0, 0, (PCWSTR)0x10, STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "bad buffer, length 8", 8, 0, (PCWSTR)0x10, NOTHING, AV, NOTHING },
    { "empty", 0, 0, L"", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "length 0 of a name", 0, 0, L"kernel32.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "missing", ALL, 0, L"ldrabsent.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "period", 2, 0, L".", STATUS_OBJECT_TYPE_MISMATCH, 0, STATUS_DLL_NOT_FOUND },
    { "two periods", 4, 0, L"..", STATUS_OBJECT_TYPE_MISMATCH, 0, STATUS_DLL_NOT_FOUND },
    { "separator", 2, 0, L"\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "slash", 2, 0, L"/", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "two separators", 4, 0, L"\\\\", NETWORK, 0, NETWORK },
    { "space", 2, 0, L" ", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "drive", 4, 0, L"?:", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "root", 6, 0, L"?:\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory", ALL, 0, L"?:\\Windows\\System32", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory and separator", ALL, 0, L"?:\\Windows\\System32\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory and period", ALL, 0, L"?:\\Windows\\System32.", STATUS_FILE_IS_A_DIRECTORY, 0, STATUS_FILE_IS_A_DIRECTORY },
    { "no such drive", ALL, 0, L"Q:\\ldrabsent.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "no such directory", ALL, 0, L"?:\\ldrabsent\\ldrabsent.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "wildcard", ALL, 0, L"*.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "wildcard in a path", ALL, 0, L"?:\\Windows\\System32\\kernel3?.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "bar", ALL, 0, L"ldr|absent.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "device", ALL, 0, L"NUL", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "not an image", ALL, 0, TextPath, STATUS_INVALID_IMAGE_NOT_MZ, 0, STATUS_INVALID_IMAGE_NOT_MZ },
    { "odd length", 15, 0, L"ldrabsent.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "null inside", 26, 0, L"kernel32.dll\0", STATUS_SUCCESS, 0, STATUS_DLL_NOT_FOUND },
    { "null and more inside", 32, 0, L"kernel32.dll\0abc", STATUS_SUCCESS, 0, STATUS_DLL_NOT_FOUND },
    { "null inside, no known DLL", 26, 0, L"loadperf.dll\0", STATUS_SUCCESS, 0, STATUS_DLL_NOT_FOUND },
    { "null inside, no extension", 18, 0, L"kernel32\0", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
};

static UNICODE_STRING TableName(UINT Index, PWSTR Buffer, UINT Size)
{
    UNICODE_STRING String;

    if (Names[Index].Length != ALL)
    {
        String = Name(Names[Index].Length, Names[Index].Length + Names[Index].Room, Names[Index].Buffer);
    }
    else
    {
        if (wcsncmp(Names[Index].Buffer, L"?:\\Windows", 10) == 0)
            StringCchPrintfW(Buffer, Size, L"%ls%ls", WindowsPath, Names[Index].Buffer + 10);
        else
            StringCchCopyW(Buffer, Size, Names[Index].Buffer);
        if (Buffer[0] == L'?')
            Buffer[0] = WindowsPath[0];
        RtlInitUnicodeString(&String, Buffer);
    }
    return String;
}

/* The redirectors refuse a server without a share as an invalid path. Without any of them there is no such server */
static NTSTATUS NetworkStatus(void)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\??\\UNC\\.DLL");
    FILE_BASIC_INFORMATION Information;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtQueryAttributesFile(&Attributes, &Information);
    ok(Status == STATUS_OBJECT_PATH_INVALID || Status == STATUS_BAD_NETWORK_PATH, "the network gives 0x%lx\n", Status);
    return Status == STATUS_OBJECT_PATH_INVALID ? STATUS_DLL_NOT_FOUND : Status;
}

static void TestNames(void)
{
    const NTSTATUS Network = NetworkStatus();
    UNICODE_STRING String;
    WCHAR Buffer[MAX_PATH];
    NTSTATUS Status, Raised;
    PVOID Base;
    HANDLE File;
    DWORD Written;
    UINT i, k;
    static const PCSTR Calls[] = { "load", "lookup", "lookup with a reference", "load with a path" };

    GetTempPathW(_countof(TextPath) - 16, TextPath);
    StringCchCatW(TextPath, _countof(TextPath), L"ldrargs.ini");
    File = CreateFileW(TextPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with error %lu\n", GetLastError());
    WriteFile(File, "; no image\r\n", 12, &Written, NULL);
    CloseHandle(File);

    for (i = 0; i < _countof(Names); i++)
    {
        for (k = 0; k < _countof(Calls); k++)
        {
            NTSTATUS Expected = k == 1 || k == 2 ? Names[i].Lookup : Names[i].Status;

            if (Expected == NETWORK)
                Expected = Network;
            String = TableName(i, Buffer, _countof(Buffer));
            Base = PRESET;
            Status = NOTHING;
            Raised = STATUS_SUCCESS;
            _SEH2_TRY
            {
                if (k == 0)
                    Status = LdrLoadDll(NULL, NULL, &String, &Base);
                else if (k == 1)
                    Status = LdrGetDllHandle(NULL, NULL, &String, &Base);
                else if (k == 2)
                    Status = LdrGetDllHandleEx(0, NULL, NULL, &String, &Base);
                else
                    Status = LdrLoadDll(SystemPath, NULL, &String, &Base);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Raised = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            ok(Status == Expected && Raised == Names[i].Raised, "%s, %s: returned 0x%lx, raised 0x%lx\n", Names[i].Text, Calls[k], Status,
               Raised);
            if (NT_SUCCESS(Expected) && wcsncmp(Names[i].Buffer, L"kernel32", 8) == 0)
                ok(Base == GetModuleHandleW(L"kernel32.dll"), "%s, %s: result %p is another module\n", Names[i].Text, Calls[k], Base);
            ok((Base == PRESET) == !NT_SUCCESS(Expected), "%s, %s: result %p\n", Names[i].Text, Calls[k], Base);
            ok(NtCurrentPeb()->LoaderLock->OwningThread == NULL, "%s, %s: the loader lock is held\n", Names[i].Text, Calls[k]);
            if (NT_SUCCESS(Status) && k != 1)
                LdrUnloadDll(Base);
        }
    }
    DeleteFileW(TextPath);
}

static void TestLoad(void)
{
    UNICODE_STRING Kernel = RTL_CONSTANT_STRING(L"kernel32.dll"), Absent = RTL_CONSTANT_STRING(L"ldrabsent.dll");
    UNICODE_STRING Fresh = RTL_CONSTANT_STRING(L"loadperf.dll");
    ULONG Characteristics = 0;
    PVOID Base = PRESET;

    RAISES(LdrLoadDll(NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, NULL, BAD, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, BAD, &Kernel, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, BAD, &Absent, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, NULL, &Kernel, NULL), AV);
    RAISES(LdrLoadDll(NULL, NULL, &Kernel, BAD), AV);
    RETURNS(LdrLoadDll(NULL, NULL, &Absent, NULL), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrLoadDll(NULL, NULL, &Absent, BAD), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrLoadDll(NULL, &Characteristics, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrLoadDll(L"", NULL, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrLoadDll(L";;", NULL, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RAISES(LdrLoadDll(BAD, NULL, &Absent, &Base), AV);
    LEFT(Base);

    /* A bad search path is only read for a module that is not loaded */
    RETURNS(LdrLoadDll(BAD, NULL, &Kernel, &Base), STATUS_SUCCESS);
    ok(Base == GetModuleHandleW(L"kernel32.dll"), "result %p\n", Base);

    /* The module of a call that cannot return it stays */
    ok(GetModuleHandleW(L"loadperf.dll") == NULL, "loadperf.dll is loaded\n");
    RAISES(LdrLoadDll(NULL, NULL, &Fresh, NULL), AV);
    ok(GetModuleHandleW(L"loadperf.dll") != NULL, "loadperf.dll is not loaded\n");
}

static void TestLookup(void)
{
    UNICODE_STRING Kernel = RTL_CONSTANT_STRING(L"kernel32.dll"), Absent = RTL_CONSTANT_STRING(L"ldrabsent.dll");
    UNICODE_STRING Empty = Name(0, 0, NULL), Blank = Name(0, 2, L"");
    PVOID Base = PRESET;

    RAISES(LdrGetDllHandle(NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RAISES(LdrGetDllHandle(NULL, NULL, BAD, &Base), AV);
    LEFT(Base);
    RETURNS(LdrGetDllHandle(NULL, NULL, &Kernel, NULL), STATUS_INVALID_PARAMETER);
    RETURNS(LdrGetDllHandle(NULL, NULL, &Absent, NULL), STATUS_INVALID_PARAMETER);
    RAISES(LdrGetDllHandle(NULL, NULL, &Kernel, BAD), AV);
    RETURNS(LdrGetDllHandle(NULL, NULL, &Absent, BAD), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrGetDllHandle(NULL, BAD, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandle(BAD, NULL, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(8, NULL, NULL, &Kernel, &Base), STATUS_INVALID_PARAMETER);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(3, NULL, NULL, &Kernel, &Base), STATUS_INVALID_PARAMETER);
    LEFT(Base);
    RAISES(LdrGetDllHandleEx(8, NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(0, NULL, NULL, &Kernel, NULL), STATUS_INVALID_PARAMETER);
    RETURNS(LdrGetDllHandleEx(2, NULL, NULL, &Kernel, NULL), STATUS_SUCCESS);
    RETURNS(LdrGetDllHandleEx(2, NULL, NULL, &Absent, NULL), STATUS_DLL_NOT_FOUND);

    /* A fault in this function ends the process on Windows, so it is only asked with valid arguments */
    RETURNS(LdrGetDllHandleByName(&Absent, NULL, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleByName(NULL, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleByName(&Absent, NULL, NULL), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrGetDllHandleByName(&Empty, NULL, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleByName(NULL, &Empty, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleByName(&Blank, NULL, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
}

static void TestProcedure(void)
{
    static CHAR Text[] = "GetTickCount64", None[] = "LdrAbsentExport", Blank[] = "";
    ANSI_STRING Tick = { sizeof(Text) - 1, sizeof(Text), Text }, Absent = { sizeof(None) - 1, sizeof(None), None };
    ANSI_STRING Empty = { 0, 0, NULL }, Nothing = { 0, 1, Blank }, Wrong = { 8, 8, BAD };
    PVOID Module = GetModuleHandleW(L"kernel32.dll"), Address = PRESET;

    RETURNS(LdrGetProcedureAddress(Module, &Tick, 0, &Address), STATUS_SUCCESS);
    ok(Address != NULL && Address != PRESET, "address %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, &Absent, 0, &Address), STATUS_ENTRYPOINT_NOT_FOUND);
    ok(Address == NULL, "missing export: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, &Empty, 0, &Address), STATUS_ENTRYPOINT_NOT_FOUND);
    ok(Address == NULL, "empty name: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, &Nothing, 0, &Address), STATUS_ENTRYPOINT_NOT_FOUND);
    ok(Address == NULL, "blank name: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, NULL, 0, &Address), STATUS_INVALID_PARAMETER);
    ok(Address == NULL, "no name: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, NULL, 0x10001, &Address), STATUS_ORDINAL_NOT_FOUND);
    ok(Address == NULL, "large ordinal: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(NULL, &Tick, 0, &Address), STATUS_DLL_NOT_FOUND);
    ok(Address == NULL, "no module: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress((PUCHAR)Module + 0x1000, &Tick, 0, &Address), STATUS_DLL_NOT_FOUND);
    ok(Address == NULL, "inside a module: %p\n", Address);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, &Tick, 5, &Address), STATUS_SUCCESS);
    ok(Address != NULL && Address != PRESET, "name and ordinal: %p\n", Address);
    Address = PRESET;
    RAISES(LdrGetProcedureAddress(Module, &Wrong, 0, &Address), AV);
    LEFT(Address);
    RAISES(LdrGetProcedureAddress(Module, BAD, 0, &Address), AV);
    LEFT(Address);
    RAISES(LdrGetProcedureAddress(Module, &Tick, 0, NULL), AV);
    RAISES(LdrGetProcedureAddress(Module, &Absent, 0, NULL), AV);
    RETURNS(LdrGetProcedureAddressEx(Module, &Tick, 0, &Address, 0x80), STATUS_SUCCESS);

    ok(RtlFindExportedRoutineByName(Module, "LdrAbsentExport") == NULL, "missing routine found\n");
    ok(RtlFindExportedRoutineByName(Module, "") == NULL, "empty routine found\n");
    CALL((ULONG_PTR)RtlFindExportedRoutineByName(NULL, "GetTickCount64"), 0, 0);
    RAISES((ULONG_PTR)RtlFindExportedRoutineByName(Module, NULL), AV);
}

static void TestModules(void)
{
    WCHAR Buffer[MAX_PATH];
    UNICODE_STRING String = Name(4, sizeof(Buffer), Buffer), Empty = Name(0, 0, NULL), Wrong = Name(0, 100, BAD);
    PVOID Module = GetModuleHandleW(L"kernel32.dll");
    PLDR_DATA_TABLE_ENTRY Entry = PRESET;
    ULONG Needed = 0x55;

    RETURNS(LdrGetDllFullName(BAD, &String), STATUS_DLL_NOT_FOUND);
    ok(String.Length == 4, "%u bytes\n", String.Length);
    RETURNS(LdrGetDllFullName(Module, &Empty), STATUS_BUFFER_TOO_SMALL);
    RAISES(LdrGetDllFullName(Module, &Wrong), AV);
    RAISES(LdrGetDllFullName(Module, NULL), AV);
    RAISES(LdrGetDllFullName(Module, BAD), AV);
    RETURNS(LdrGetDllFullName(BAD, NULL), STATUS_DLL_NOT_FOUND);

    RETURNS(LdrFindEntryForAddress(NULL, &Entry), STATUS_DLL_NOT_FOUND);
    LEFT(Entry);
    RETURNS(LdrFindEntryForAddress(BAD, &Entry), STATUS_DLL_NOT_FOUND);
    LEFT(Entry);
    RAISES(LdrFindEntryForAddress(Module, NULL), AV);
    RETURNS(LdrFindEntryForAddress(BAD, NULL), STATUS_DLL_NOT_FOUND);

    RETURNS(LdrUnloadDll(NULL), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrUnloadDll((PUCHAR)Module + 0x1000), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrAddRefDll(0, (PUCHAR)Module + 0x1000), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrDisableThreadCalloutsForDll(NULL), STATUS_DLL_NOT_FOUND);
    ok(!RtlDllShutdownInProgress(), "shutdown\n");
    CALL(LdrUnloadAlternateResourceModule(BAD), TRUE, 0);
    CALL(LdrUnloadAlternateResourceModule(NULL), FALSE, 0);

    RETURNS(LdrQueryProcessModuleInformation(NULL, 0, &Needed), STATUS_INFO_LENGTH_MISMATCH);
    ok(Needed > sizeof(RTL_PROCESS_MODULES), "%lu bytes needed\n", Needed);
    RETURNS(LdrQueryProcessModuleInformation(NULL, 0, NULL), STATUS_INFO_LENGTH_MISMATCH);
    RAISES(LdrQueryProcessModuleInformation(NULL, 0x10000, &Needed), AV);
    RAISES(LdrQueryProcessModuleInformation(NULL, 0, BAD), AV);
    RAISES(LdrEnumerateLoadedModules(0, BAD, NULL), AV);

    RETURNS(LdrResolveDelayLoadsFromDll(Module, "ldrabsent.dll", 0), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrResolveDelayLoadsFromDll(Module, "ldrabsent.dll", 1), STATUS_INVALID_PARAMETER);
    RETURNS(LdrResolveDelayLoadsFromDll(NULL, "ldrabsent.dll", 0), STATUS_DLL_NOT_FOUND);
}

static void TestLockArguments(void)
{
    ULONG_PTR Cookie = 0x55;
    ULONG Disposition = 0x55;

    RAISES(LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS | 4, &Disposition, &Cookie), STATUS_INVALID_PARAMETER_1);
    ok(Disposition == 0 && Cookie == 0, "%lu, %p\n", Disposition, (PVOID)Cookie);
    RAISES(LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, &Disposition, NULL), STATUS_INVALID_PARAMETER_3);
    RAISES(LdrLockLoaderLock(3, NULL, &Cookie), STATUS_INVALID_PARAMETER_2);
    RAISES(LdrLockLoaderLock(0, NULL, BAD), AV);
    RAISES(LdrLockLoaderLock(0, BAD, &Cookie), AV);
    RAISES(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS | 2, 1), STATUS_INVALID_PARAMETER_1);
    RETURNS(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, 0), STATUS_SUCCESS);
    RAISES(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, (ULONG_PTR)1), STATUS_INVALID_PARAMETER_2);
}

static VOID NTAPI IgnoreImport(PVOID Context, PCHAR Text)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Text);
}

static void TestChecksumArguments(void)
{
    USHORT Characteristics = 0x55;
    WCHAR Path[MAX_PATH];
    HANDLE File;

    RETURNS(LdrVerifyImageMatchesChecksum(NULL, NULL, NULL, &Characteristics), STATUS_INVALID_PARAMETER_4);
    RETURNS(LdrVerifyImageMatchesChecksum((HANDLE)(ULONG_PTR)0x7FFC, NULL, NULL, &Characteristics), STATUS_INVALID_HANDLE);
    ok(Characteristics == 0x55, "characteristics %x\n", Characteristics);

    StringCchPrintfW(Path, _countof(Path), L"%ls\\kernel32.dll", SystemPath);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with error %lu\n", GetLastError());
    RAISES(LdrVerifyImageMatchesChecksum(File, NULL, NULL, BAD), AV);
    RETURNS(LdrVerifyImageMatchesChecksum(File, BAD, NULL, NULL), STATUS_IMAGE_CHECKSUM_MISMATCH);
    RETURNS(LdrVerifyImageMatchesChecksum(File, IgnoreImport, NULL, NULL), STATUS_SUCCESS);
    CloseHandle(File);
}

/* Each group has a process of its own, because some calls leave modules loaded */
START_TEST(LdrArguments)
{
    static VOID (* const Groups[])(void) =
        { TestNames, TestLoad, TestLookup, TestProcedure, TestModules, TestLockArguments, TestChecksumArguments };
    WCHAR Self[MAX_PATH], CommandLine[MAX_PATH + 48];
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    UINT i;

    GetWindowsDirectoryW(WindowsPath, _countof(WindowsPath));
    GetSystemDirectoryW(SystemPath, _countof(SystemPath));
    if (argc >= 3)
    {
        setvbuf(stdout, NULL, _IONBF, 0);
        i = atoi(argv[2]);
        if (i < _countof(Groups))
            Groups[i]();
        return;
    }

    GetModuleFileNameW(NULL, Self, _countof(Self));
    for (i = 0; i < _countof(Groups); i++)
    {
        STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
        PROCESS_INFORMATION ProcessInfo = { 0 };

        StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" LdrArguments %u", Self, i);
        ok(CreateProcessW(Self, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo),
           "group %u: CreateProcessW failed with error %lu\n", i, GetLastError());
        if (ProcessInfo.hProcess)
        {
            winetest_wait_child_process(ProcessInfo.hProcess);
            CloseHandle(ProcessInfo.hProcess);
            CloseHandle(ProcessInfo.hThread);
        }
    }
}
