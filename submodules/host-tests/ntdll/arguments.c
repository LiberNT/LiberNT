/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Empty names and missing arguments, calls that end in a fault, and results of calls that fail
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"

#define PRESET  ((PVOID)(ULONG_PTR)0x5A5A0)
#define NOTHING ((NTSTATUS)0xDEADFACE)
#define AV      STATUS_ACCESS_VIOLATION
#define LOADED  L"C:\\App\\one.dll"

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
        HOST_CHECK_MSG(Got == (NTSTATUS)(ExpectedStatus) && Raised == (NTSTATUS)(ExpectedRaise), \
                       "%s: returned %#x, raised %#x", #Call, Got, Raised); \
        CheckLocks(#Call); \
    } while (0)
#define RETURNS(Call, Status) CALL(Call, Status, STATUS_SUCCESS)
#define RAISES(Call, Status)  CALL(Call, NOTHING, Status)
#define LEFT(Variable) HOST_CHECK_MSG((PVOID)(Variable) == PRESET, "line %d: result %p", __LINE__, (PVOID)(Variable))

/* The thread owned the loader lock this often before the call */
static LONG Held;

static void CheckLocks(PCSTR Call)
{
    HOST_CHECK_MSG(LdrpLoaderLock.RecursionCount == Held, "%s: the loader lock is held %d times", Call, LdrpLoaderLock.RecursionCount);
    HOST_CHECK_MSG(LdrpModuleDatatableLock.Ptr == NULL, "%s: the module list is locked", Call);
    HOST_CHECK_MSG(LdrpTopLevelDllBeingLoaded == NULL, "%s: a module is still being loaded", Call);
    LdrpModuleDatatableLock.Ptr = NULL;
    LdrpLoaderLock.RecursionCount = Held;
    LdrpTopLevelDllBeingLoaded = NULL;
}

static UNICODE_STRING Name(USHORT Length, USHORT MaximumLength, PCWSTR Buffer)
{
    UNICODE_STRING String = { Length, MaximumLength, (PWSTR)Buffer };
    return String;
}

/* A length of ALL is that of the text */
#define ALL 0xFFFF

static const struct
{
    PCSTR Text;
    USHORT Length;
    SHORT Room;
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
    { "longer than its buffer", 20, -20, L"absent.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "loaded, longer than its buffer", 14, -2, L"one.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "odd length", 13, 0, L"one.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "odd room", 14, 1, L"one.dll", STATUS_INVALID_PARAMETER, 0, STATUS_INVALID_PARAMETER },
    { "bad buffer, length 0", 0, 0, BAD, STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "bad buffer, length 8", 8, 0, BAD, NOTHING, AV, NOTHING },
    { "empty", 0, 2, L"", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "length 0 of a name", 0, 0, L"one.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "missing", ALL, 0, L"absent.dll", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "period", ALL, 0, L".", STATUS_OBJECT_TYPE_MISMATCH, 0, STATUS_DLL_NOT_FOUND },
    { "two periods", ALL, 0, L"..", STATUS_OBJECT_TYPE_MISMATCH, 0, STATUS_DLL_NOT_FOUND },
    { "separator", ALL, 0, L"\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "slash", ALL, 0, L"/", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "two separators", ALL, 0, L"\\\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "space", ALL, 0, L" ", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "drive", ALL, 0, L"C:", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "root", ALL, 0, L"C:\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory", ALL, 0, L"C:\\App", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory and separator", ALL, 0, L"C:\\App\\", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "directory and period", ALL, 0, L"C:\\App.", STATUS_FILE_IS_A_DIRECTORY, 0, STATUS_FILE_IS_A_DIRECTORY },
    { "device", ALL, 0, L"NUL", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "not an image", ALL, 0, L"C:\\App\\text.ini", STATUS_INVALID_IMAGE_NOT_MZ, 0, STATUS_INVALID_IMAGE_NOT_MZ },
    { "null inside", 16, 0, L"one.dll\0", STATUS_SUCCESS, 0, STATUS_DLL_NOT_FOUND },
    { "null and more inside", 22, 0, L"one.dll\0abc", STATUS_SUCCESS, 0, STATUS_DLL_NOT_FOUND },
    { "null inside, no extension", 8, 0, L"one\0", STATUS_DLL_NOT_FOUND, 0, STATUS_DLL_NOT_FOUND },
    { "loaded", ALL, 0, L"one.dll", STATUS_SUCCESS, 0, STATUS_SUCCESS },
};

static PVOID SetUp(void)
{
    PLIST_ENTRY Head = &World.Ldr.InLoadOrderModuleList;
    PVOID Base = NULL;

    LdrpLoaderLock.RecursionCount = 0;
    LdrpLoaderLock.OwningThread = NULL;
    while (Head->Flink != NULL && !IsListEmpty(Head))
        LdrUnloadDll(CONTAINING_RECORD(Head->Flink, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks)->DllBase);
    Reset();
    Held = 0;
    AddFile(LOADED);
    AddFile(L"C:\\App")->OpenStatus = STATUS_FILE_IS_A_DIRECTORY;
    AddFile(L"C:\\App\\text.ini")->Image->Dos.e_magic = 0x3B20;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    return Base;
}

/* What a thread that owns the loader lock asks goes another way */
static void TestName(BOOLEAN Owned)
{
    static const PCSTR Calls[] = { "load", "lookup", "lookup with a reference", "load with a path" };
    UNICODE_STRING String;
    PVOID Base, Module;
    ULONG i, k, Count;
    LONG Blocks;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        for (k = 0; k < RTL_NUMBER_OF(Calls); k++)
        {
            const NTSTATUS Expected = k == 1 || k == 2 ? Names[i].Lookup : Names[i].Status;
            const USHORT Length = Names[i].Length == ALL ? Characters(Names[i].Buffer) * sizeof(WCHAR) : Names[i].Length;
            NTSTATUS Status = NOTHING, Raised = STATUS_SUCCESS;

            Module = SetUp();
            Count = EntryOf(Module)->DdagNode->LoadCount;
            Blocks = World.Blocks;
            String = Name(Length, Length + Names[i].Room, Names[i].Buffer);
            if (Owned)
            {
                RtlEnterCriticalSection(&LdrpLoaderLock);
                Held = 1;
            }
            Base = PRESET;
            _SEH2_TRY
            {
                if (k == 0)
                    Status = LdrLoadDll(NULL, NULL, &String, &Base);
                else if (k == 1)
                    Status = LdrGetDllHandle(NULL, NULL, &String, &Base);
                else if (k == 2)
                    Status = LdrGetDllHandleEx(0, NULL, NULL, &String, &Base);
                else
                    Status = LdrLoadDll(L"C:\\App", NULL, &String, &Base);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Raised = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            HOST_CHECK_MSG(Status == Expected && Raised == Names[i].Raised, "%s, %s: returned %#x, raised %#x", Names[i].Text,
                           Calls[k], Status, Raised);
            HOST_CHECK_MSG(Base == (NT_SUCCESS(Expected) ? Module : PRESET), "%s, %s: result %p", Names[i].Text, Calls[k], Base);
            CheckLocks(Names[i].Text);
            HOST_CHECK_MSG(World.Blocks == Blocks, "%s, %s: %d blocks left", Names[i].Text, Calls[k], World.Blocks - Blocks);
            HOST_CHECK_MSG(World.Mapped == 1 && World.Handles == 0, "%s, %s: %d views, %d handles", Names[i].Text, Calls[k],
                           World.Mapped, World.Handles);
            HOST_CHECK_MSG(EntryOf(Module)->DdagNode->LoadCount == Count + (NT_SUCCESS(Expected) && k != 1),
                           "%s, %s: %d references", Names[i].Text, Calls[k], EntryOf(Module)->DdagNode->LoadCount);
        }
    }
}
static void TestNames(void) { TestName(FALSE); }
static void TestNamesWithLock(void) { TestName(TRUE); }

static void TestLoad(void)
{
    UNICODE_STRING One = RTL_CONSTANT_STRING(L"one.dll"), Absent = RTL_CONSTANT_STRING(L"absent.dll");
    UNICODE_STRING Fresh = RTL_CONSTANT_STRING(L"two.dll");
    ULONG Characteristics = 0;
    PVOID Module = SetUp(), Base = PRESET;

    RAISES(LdrLoadDll(NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, NULL, BAD, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, BAD, &One, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, BAD, &Absent, &Base), AV);
    LEFT(Base);
    RAISES(LdrLoadDll(NULL, NULL, &One, NULL), AV);
    RAISES(LdrLoadDll(NULL, NULL, &One, BAD), AV);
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
    RETURNS(LdrLoadDll(BAD, NULL, &One, &Base), STATUS_SUCCESS);
    HOST_CHECK(Base == Module);

    /* The module of a call that cannot return it stays */
    AddFile(L"C:\\App\\two.dll");
    RAISES(LdrLoadDll(NULL, NULL, &Fresh, NULL), AV);
    HOST_CHECK(World.Mapped == 2);
    Base = PRESET;
    RETURNS(LdrGetDllHandle(NULL, NULL, &Fresh, &Base), STATUS_SUCCESS);
    HOST_CHECK(Base != PRESET && Base != Module);
}

/* An image that cannot be used leaves the result alone too */
static void TestFailedLoad(void)
{
    UNICODE_STRING Fresh = RTL_CONSTANT_STRING(L"two.dll");
    ULONG Case;
    PVOID Base;

    for (Case = 0; Case < 4; Case++)
    {
        PFAKE_FILE File;

        SetUp();
        File = AddFile(L"C:\\App\\two.dll");
        if (Case == 0) File->MapStatus = STATUS_INVALID_IMAGE_FORMAT;
        if (Case == 1) World.ImportStatus = STATUS_ENTRYPOINT_NOT_FOUND;
        if (Case == 2) World.InitStatus = STATUS_DLL_INIT_FAILED;
        if (Case == 3) File->SectionStatus = STATUS_ACCESS_DENIED;
        Base = PRESET;
        HOST_CHECK(!NT_SUCCESS(LdrLoadDll(NULL, NULL, &Fresh, &Base)));
        LEFT(Base);
        CheckLocks("failed load");
        HOST_CHECK(World.Mapped == 1);
    }
}

/* A lookup by path that cannot look at the file says why */
static void TestFailedLookup(void)
{
    static const struct { NTSTATUS File, Expected; } Cases[] =
    {
        { STATUS_OBJECT_NAME_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { STATUS_OBJECT_PATH_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { STATUS_OBJECT_NAME_INVALID, STATUS_DLL_NOT_FOUND },
        { STATUS_FILE_IS_A_DIRECTORY, STATUS_FILE_IS_A_DIRECTORY },
        { STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED },
        { STATUS_SHARING_VIOLATION, STATUS_SHARING_VIOLATION },
        { STATUS_SUCCESS, STATUS_DLL_NOT_FOUND },
    };
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"C:\\App\\two.dll");
    PVOID Base;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        SetUp();
        AddFile(L"C:\\App\\two.dll")->OpenStatus = Cases[i].File;
        Base = PRESET;
        RETURNS(LdrGetDllHandle(NULL, NULL, &Path, &Base), Cases[i].Expected);
        LEFT(Base);
        RETURNS(LdrGetDllHandleEx(LDR_GET_DLL_HANDLE_EX_PIN, NULL, NULL, &Path, NULL), Cases[i].Expected);
        HOST_CHECK(World.Mapped == 1 && World.Handles == 0);
    }
}

static void TestLookup(void)
{
    UNICODE_STRING One = RTL_CONSTANT_STRING(L"one.dll"), Absent = RTL_CONSTANT_STRING(L"absent.dll");
    UNICODE_STRING Empty = Name(0, 0, NULL), Blank = Name(0, 2, L"");
    PVOID Base = PRESET;

    SetUp();
    RAISES(LdrGetDllHandle(NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RAISES(LdrGetDllHandle(NULL, NULL, BAD, &Base), AV);
    LEFT(Base);
    RETURNS(LdrGetDllHandle(NULL, NULL, &One, NULL), STATUS_INVALID_PARAMETER);
    RETURNS(LdrGetDllHandle(NULL, NULL, &Absent, NULL), STATUS_INVALID_PARAMETER);
    RAISES(LdrGetDllHandle(NULL, NULL, &One, BAD), AV);
    RETURNS(LdrGetDllHandle(NULL, NULL, &Absent, BAD), STATUS_DLL_NOT_FOUND);
    RETURNS(LdrGetDllHandle(NULL, BAD, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandle(BAD, NULL, &Absent, &Base), STATUS_DLL_NOT_FOUND);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(8, NULL, NULL, &One, &Base), STATUS_INVALID_PARAMETER);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(3, NULL, NULL, &One, &Base), STATUS_INVALID_PARAMETER);
    LEFT(Base);
    RAISES(LdrGetDllHandleEx(8, NULL, NULL, NULL, &Base), AV);
    LEFT(Base);
    RETURNS(LdrGetDllHandleEx(0, NULL, NULL, &One, NULL), STATUS_INVALID_PARAMETER);
    RETURNS(LdrGetDllHandleEx(2, NULL, NULL, &One, NULL), STATUS_SUCCESS);
    RETURNS(LdrGetDllHandleEx(2, NULL, NULL, &Absent, NULL), STATUS_DLL_NOT_FOUND);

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
    static CHAR Text[] = "Export", Blank[] = "";
    ANSI_STRING Export = { sizeof(Text) - 1, sizeof(Text), Text };
    ANSI_STRING Empty = { 0, 0, NULL }, Nothing = { 0, 1, Blank }, Wrong = { 8, 8, BAD };
    PVOID Module = SetUp(), Address = PRESET;

    RETURNS(LdrGetProcedureAddress(Module, &Export, 0, &Address), STATUS_SUCCESS);
    HOST_CHECK(Address != NULL && Address != PRESET);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, NULL, 0, &Address), STATUS_INVALID_PARAMETER);
    HOST_CHECK(Address == NULL);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(NULL, &Export, 0, &Address), STATUS_DLL_NOT_FOUND);
    HOST_CHECK(Address == NULL);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress((PUCHAR)Module + 0x1000, &Export, 0, &Address), STATUS_DLL_NOT_FOUND);
    HOST_CHECK(Address == NULL);
    Address = PRESET;
    RAISES(LdrGetProcedureAddress(Module, &Wrong, 0, &Address), AV);
    LEFT(Address);
    RAISES(LdrGetProcedureAddress(Module, BAD, 0, &Address), AV);
    LEFT(Address);
    RAISES(LdrGetProcedureAddress(Module, &Export, 0, NULL), AV);
    World.SnapStatus = STATUS_ENTRYPOINT_NOT_FOUND;
    RAISES(LdrGetProcedureAddress(Module, &Export, 0, NULL), AV);
    RETURNS(LdrGetProcedureAddress(Module, &Empty, 0, &Address), STATUS_ENTRYPOINT_NOT_FOUND);
    HOST_CHECK(Address == NULL);
    Address = PRESET;
    RETURNS(LdrGetProcedureAddress(Module, &Nothing, 0, &Address), STATUS_ENTRYPOINT_NOT_FOUND);
    HOST_CHECK(Address == NULL);
}

static void TestModules(void)
{
    WCHAR Buffer[64] = L"";
    UNICODE_STRING String = Name(4, sizeof(Buffer), Buffer), Empty = Name(0, 0, NULL), Wrong = Name(0, 100, BAD);
    PLDR_DATA_TABLE_ENTRY Entry = PRESET;
    PVOID Module = SetUp();
    ULONG Needed;

    RETURNS(LdrGetDllFullName(BAD, &String), STATUS_DLL_NOT_FOUND);
    HOST_CHECK(String.Length == 4);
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
    CALL(LdrUnloadAlternateResourceModule(BAD), TRUE, 0);
    CALL(LdrUnloadAlternateResourceModule(NULL), FALSE, 0);

    RETURNS(LdrQueryProcessModuleInformation(NULL, 0, &Needed), STATUS_INFO_LENGTH_MISMATCH);
    RETURNS(LdrQueryProcessModuleInformation(NULL, 0, NULL), STATUS_INFO_LENGTH_MISMATCH);
    RAISES(LdrQueryProcessModuleInformation(NULL, 0x10000, &Needed), AV);
    RAISES(LdrQueryProcessModuleInformation(NULL, 0, BAD), AV);
    RAISES(LdrEnumerateLoadedModules(0, BAD, NULL), AV);
}

static void TestLockArguments(void)
{
    ULONG_PTR Cookie = 0x55;
    ULONG Disposition = 0x55;

    SetUp();
    RAISES(LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS | 4, &Disposition, &Cookie), STATUS_INVALID_PARAMETER_1);
    HOST_CHECK(Disposition == 0 && Cookie == 0);
    RAISES(LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, &Disposition, NULL), STATUS_INVALID_PARAMETER_3);
    RAISES(LdrLockLoaderLock(3, NULL, &Cookie), STATUS_INVALID_PARAMETER_2);
    RAISES(LdrLockLoaderLock(0, NULL, BAD), AV);
    RAISES(LdrLockLoaderLock(0, BAD, &Cookie), AV);
    RAISES(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS | 2, 1), STATUS_INVALID_PARAMETER_1);
    RETURNS(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, 0), STATUS_SUCCESS);
    RAISES(LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, (ULONG_PTR)1), STATUS_INVALID_PARAMETER_2);
}

static VOID NTAPI IgnoreImport(PVOID Context, PCHAR Text) { }

static void TestChecksumArguments(void)
{
    HANDLE File = HANDLE_OF(FILE_HANDLES, 0);
    USHORT Characteristics = 0;

    SetUp();
    RAISES(LdrVerifyImageMatchesChecksum(File, NULL, NULL, BAD), AV);
    HOST_CHECK(World.Mapped == 1);
    RETURNS(LdrVerifyImageMatchesChecksum(File, BAD, NULL, NULL), STATUS_SUCCESS);
    World.Files[0].Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = (IMAGE_DATA_DIRECTORY){ 0x2000, 0x28 };
    *(PULONG)((PUCHAR)World.Files[0].Image + 0x2000 + FIELD_OFFSET(IMAGE_IMPORT_DESCRIPTOR, Name)) = 0x2100;
    RETURNS(LdrVerifyImageMatchesChecksum(File, BAD, NULL, NULL), STATUS_IMAGE_CHECKSUM_MISMATCH);
    RETURNS(LdrVerifyImageMatchesChecksum(File, IgnoreImport, NULL, NULL), STATUS_SUCCESS);
    RETURNS(LdrVerifyImageMatchesChecksum(File, IgnoreImport, NULL, &Characteristics), STATUS_SUCCESS);
    HOST_CHECK(Characteristics == (IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL));
    Characteristics = 0x55;
    World.Files[0].Image->Nt.OptionalHeader.CheckSum = 1;
    RETURNS(LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics), STATUS_IMAGE_CHECKSUM_MISMATCH);
    HOST_CHECK(Characteristics == 0x55 && World.Mapped == 1);
}

int main(void)
{
    RUN(TestNames);
    RUN(TestNamesWithLock);
    RUN(TestLoad);
    RUN(TestFailedLoad);
    RUN(TestFailedLookup);
    RUN(TestLookup);
    RUN(TestProcedure);
    RUN(TestModules);
    RUN(TestLockArguments);
    RUN(TestChecksumArguments);
    return HOST_CHECK_DONE();
}
