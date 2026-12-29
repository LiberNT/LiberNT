/*
 * PROJECT:     LiberNT Session Manager tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the environment and subsystem queries against the boot SYSTEM hive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <smss.h>

extern ULONG SmpCalledConfigEnv;
extern PWCHAR SmpDefaultLibPathBuffer;
NTSTATUS NTAPI SmpConfigureEnvironment(PWSTR, ULONG, PVOID, ULONG, PVOID, PVOID);
NTSTATUS NTAPI SmpConfigureSubSystems(PWSTR, ULONG, PVOID, ULONG, PVOID, PVOID);
PSMP_REGISTRY_VALUE NTAPI SmpFindRegistryValue(PLIST_ENTRY List, PWSTR Name);

static BOOLEAN
CheckSubsystemLists(VOID)
{
    UNICODE_STRING Command = RTL_CONSTANT_STRING(L"C:\\LiberNT\\system32\\csrss.exe ");
    UNICODE_STRING Kmode = RTL_CONSTANT_STRING(L"C:\\LiberNT\\system32\\win32k.sys");
    UNICODE_STRING Posix = RTL_CONSTANT_STRING(L"C:\\LiberNT\\system32\\psxss.exe");
    PSMP_REGISTRY_VALUE Server, Debug, Driver, Optional;

    Server = SmpFindRegistryValue(&SmpSubSystemsToLoad, L"Windows");
    Debug = SmpFindRegistryValue(&SmpSubSystemsToLoad, L"Debug");
    Driver = SmpFindRegistryValue(&SmpSubSystemList, L"Kmode");
    Optional = SmpFindRegistryValue(&SmpSubSystemsToDefer, L"Posix");
    return Server && Debug && Driver && Optional && !Debug->Value.Length &&
           SmpSubSystemsToLoad.Flink == &Debug->Entry && Debug->Entry.Flink == &Server->Entry &&
           Server->Entry.Flink == &SmpSubSystemsToLoad &&
           SmpSubSystemsToDefer.Flink == &Optional->Entry && Optional->Entry.Flink == &SmpSubSystemsToDefer &&
           SmpSubSystemList.Flink == &Driver->Entry && Driver->Entry.Flink == &SmpSubSystemList &&
           RtlPrefixUnicodeString(&Command, &Server->Value, TRUE) &&
           RtlEqualUnicodeString(&Kmode, &Driver->Value, TRUE) &&
           RtlEqualUnicodeString(&Posix, &Optional->Value, TRUE);
}

#define SMP_PARSE_FAILURE(Case, Check) ((NTSTATUS)(0xE0010000 | ((Case) << 8) | (Check)))

typedef struct _SMP_COMMAND_CASE
{
    PCWSTR Command;
    NTSTATUS Status;
    ULONG Flags;
    PCWSTR FileName;
    PCWSTR Directory;
    PCWSTR Arguments;
} SMP_COMMAND_CASE;

static BOOLEAN
CountHeapBlocks(PULONG Count)
{
    RTL_HEAP_WALK_ENTRY Entry = {0};
    NTSTATUS Status;

    *Count = 0;
    while ((Status = RtlWalkHeap(SmpHeap, &Entry)) == STATUS_SUCCESS)
    {
        if (Entry.Flags & RTL_HEAP_ENTRY_BUSY)
            ++*Count;
    }
    return Status == STATUS_NO_MORE_ENTRIES;
}

static BOOLEAN
CheckCommandString(PCUNICODE_STRING Actual, PCWSTR Expected)
{
    UNICODE_STRING String;

    if (!Expected)
        return !Actual->Buffer && !Actual->Length && !Actual->MaximumLength;
    RtlInitUnicodeString(&String, Expected);
    return Actual->Buffer && Actual->MaximumLength > Actual->Length &&
           RtlEqualUnicodeString(Actual, &String, FALSE) && !Actual->Buffer[Actual->Length / sizeof(WCHAR)];
}

static BOOLEAN
ReleaseCommandString(PUNICODE_STRING String)
{
    BOOLEAN Success = !String->Buffer || RtlFreeHeap(SmpHeap, 0, String->Buffer);

    RtlInitUnicodeString(String, NULL);
    return Success;
}

static NTSTATUS
CheckCommandCase(ULONG Index, const SMP_COMMAND_CASE *Case)
{
    UNICODE_STRING Command, FileName, Directory, Arguments;
    ULONG Flags = 0, Check = 0;
    NTSTATUS Status;

    RtlInitUnicodeString(&Command, Case->Command);
    Status = SmpParseCommandLine(&Command, &Flags, &FileName, &Directory, &Arguments);
    if (Status != Case->Status)
        Check = 1;
    else if (Flags != Case->Flags)
        Check = 2;
    else if (!CheckCommandString(&FileName, Case->FileName))
        Check = 3;
    else if (!CheckCommandString(&Directory, Case->Directory))
        Check = 4;
    else if (!CheckCommandString(&Arguments, Case->Arguments))
        Check = 5;
    if (!ReleaseCommandString(&FileName) || !ReleaseCommandString(&Directory) || !ReleaseCommandString(&Arguments))
        Check = 6;
    return Check ? SMP_PARSE_FAILURE(Index, Check) : STATUS_SUCCESS;
}

/* Expanded Session Manager Environment\Path from image/data/hivesys.inf. */
#define SMP_BOOT_PATH \
    L"C:\\LiberNT\\System32;C:\\LiberNT;C:\\LiberNT\\System32\\Wbem;" \
    L"C:\\LiberNT\\System32\\WindowsPowerShell\\v1.0\\"

static NTSTATUS
CheckCommandParser(VOID)
{
    static const SMP_COMMAND_CASE Cases[] =
    {
        {L"smss /x  y ", STATUS_SUCCESS, 0,
         L"\\??\\C:\\LiberNT\\System32\\smss.exe", L"C:\\LiberNT\\System32", L"/x  y "},
        {L" debug ASYNC AutoCheck\tnative.exe", STATUS_SUCCESS, SMP_DEBUG_FLAG | SMP_ASYNC_FLAG | SMP_AUTOCHK_FLAG,
         L"\\??\\C:\\LiberNT\\System32\\native.exe", L"C:\\LiberNT\\System32", NULL},
        {L"C:\\LiberNT\\System32\\SMSS.EXE -p", STATUS_SUCCESS, 0,
         L"\\??\\C:\\LiberNT\\System32\\SMSS.EXE", L"C:\\LiberNT\\System32", L"-p"},
        {L"missing -q", STATUS_SUCCESS, SMP_INVALID_PATH, L"missing", NULL, NULL},
        {L" \t", STATUS_UNSUCCESSFUL, 0, NULL, NULL, NULL},
    };
    UNICODE_STRING Root = RTL_CONSTANT_STRING(L"C:\\LiberNT");
    UNICODE_STRING LibPath = RTL_CONSTANT_STRING(
        L"C:\\LiberNT\\system32;" SMP_BOOT_PATH);
    UNICODE_STRING Command = RTL_CONSTANT_STRING(L"smss -x");
    UNICODE_STRING FileName, Directory, Arguments;
    RTL_HEAP_PARAMETERS Parameters = {0};
    ULONG Index, Before, After, Flags = 0;
    HANDLE Limited;
    NTSTATUS Status;

    RtlInitUnicodeString(&SmpDebugKeyword, L"debug");
    RtlInitUnicodeString(&SmpASyncKeyword, L"async");
    RtlInitUnicodeString(&SmpAutoChkKeyword, L"autocheck");
    if (!CountHeapBlocks(&Before))
        return STATUS_HEAP_CORRUPTION;
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        Status = CheckCommandCase(Index, &Cases[Index]);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!RtlEqualUnicodeString(&SmpSystemRoot, &Root, FALSE))
            return SMP_PARSE_FAILURE(Index, 7);
        if (!RtlEqualUnicodeString(&SmpDefaultLibPath, &LibPath, FALSE))
            return SMP_PARSE_FAILURE(Index, 8);
        if (!CountHeapBlocks(&After) || After != Before)
            return SMP_PARSE_FAILURE(Index, 9);
    }

    /* The token fits the limited heap, the PATH buffer does not. */
    Parameters.Length = sizeof(Parameters);
    Parameters.MaximumAllocationSize = 64;
    Limited = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, &Parameters);
    if (!Limited)
        return STATUS_NO_MEMORY;
    SmpHeap = Limited;
    Status = SmpParseCommandLine(&Command, &Flags, &FileName, &Directory, &Arguments);
    Index = (CountHeapBlocks(&After) && !After) ? 0 : 1;
    SmpHeap = RtlGetProcessHeap();
    if (RtlDestroyHeap(Limited) || Index || Status != STATUS_INSUFFICIENT_RESOURCES || Flags ||
        !CheckCommandString(&FileName, NULL) || !CheckCommandString(&Directory, NULL) ||
        !CheckCommandString(&Arguments, NULL))
    {
        return SMP_PARSE_FAILURE(RTL_NUMBER_OF(Cases), 1);
    }
    return STATUS_SUCCESS;
}

static BOOLEAN
ReleaseSubsystemList(PLIST_ENTRY List)
{
    BOOLEAN Success = TRUE;

    while (!IsListEmpty(List))
    {
        PLIST_ENTRY Link = RemoveHeadList(List);
        PSMP_REGISTRY_VALUE Entry = CONTAINING_RECORD(Link, SMP_REGISTRY_VALUE, Entry);

        if (Entry->Value.Buffer && !RtlFreeHeap(SmpHeap, 0, Entry->Value.Buffer))
            Success = FALSE;
        if (!RtlFreeHeap(SmpHeap, 0, Entry))
            Success = FALSE;
    }
    return Success;
}

NTSTATUS
CheckSessionConfiguration(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Params = NtCurrentPeb()->ProcessParameters;
    PVOID Original = Params->Environment;
    ULONG_PTR OriginalSize = Params->EnvironmentSize;
    UNICODE_STRING Root = RTL_CONSTANT_STRING(L"SystemRoot");
    UNICODE_STRING Directory = RTL_CONSTANT_STRING(L"C:\\LiberNT");
    UNICODE_STRING Path = RTL_CONSTANT_STRING(SMP_BOOT_PATH);
    RTL_QUERY_REGISTRY_TABLE Query[] =
    {
        {SmpConfigureEnvironment, RTL_QUERY_REGISTRY_SUBKEY, L"Environment", NULL, REG_NONE, NULL, 0},
        {SmpConfigureEnvironment, RTL_QUERY_REGISTRY_SUBKEY, L"Environment", NULL, REG_NONE, NULL, 0},
        {SmpConfigureSubSystems, RTL_QUERY_REGISTRY_SUBKEY, L"SubSystems", &SmpSubSystemList, REG_NONE, NULL, 0},
        {SmpConfigureSubSystems, RTL_QUERY_REGISTRY_NOEXPAND, L"Required", &SmpSubSystemList, REG_NONE, NULL, 0},
        {SmpConfigureSubSystems, RTL_QUERY_REGISTRY_NOEXPAND, L"Optional", &SmpSubSystemList, REG_NONE, NULL, 0},
        {SmpConfigureSubSystems, 0, L"Kmode", &SmpSubSystemList, REG_NONE, NULL, 0},
        {0}
    };
    NTSTATUS Status;

    InitializeListHead(&SmpSubSystemList);
    InitializeListHead(&SmpSubSystemsToLoad);
    InitializeListHead(&SmpSubSystemsToDefer);
    Status = RtlCreateEnvironment(TRUE, &SmpDefaultEnvironment);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlSetEnvironmentVariable(&SmpDefaultEnvironment, &Root, &Directory);
    if (NT_SUCCESS(Status))
    {
        /* Use the private environment for both expansion and the callbacks. */
        Params->Environment = SmpDefaultEnvironment;
        Params->EnvironmentSize = RtlSizeHeap(SmpHeap, 0, SmpDefaultEnvironment);
        Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"Session Manager", Query, NULL, NULL);
        SmpDefaultEnvironment = Params->Environment;
        Params->Environment = Original;
        Params->EnvironmentSize = OriginalSize;
        if (Status == STATUS_OBJECT_NAME_EXISTS)
            Status = STATUS_SUCCESS;
        else if (NT_SUCCESS(Status))
            Status = STATUS_REGISTRY_CORRUPT;
    }
    if (NT_SUCCESS(Status) && (SmpCalledConfigEnv != 2 || !SmpDefaultLibPathBuffer ||
                               !RtlEqualUnicodeString(&SmpDefaultLibPath, &Path, TRUE)))
    {
        Status = STATUS_VARIABLE_NOT_FOUND;
    }
    if (NT_SUCCESS(Status) && !CheckSubsystemLists())
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    /* The generated SYSTEM hive requests automatic dumps and has no LastCrashTime. */
    if (NT_SUCCESS(Status) && SmpQueryCrashDumpPageFileSize(1ULL << 30))
        Status = STATUS_DATA_ERROR;
    if (NT_SUCCESS(Status))
        Status = CheckCommandParser();

    if (!ReleaseSubsystemList(&SmpSubSystemList))
        Status = STATUS_HEAP_CORRUPTION;
    if (!ReleaseSubsystemList(&SmpSubSystemsToLoad))
        Status = STATUS_HEAP_CORRUPTION;
    if (!ReleaseSubsystemList(&SmpSubSystemsToDefer))
        Status = STATUS_HEAP_CORRUPTION;
    if (SmpDefaultLibPath.Buffer && !RtlFreeHeap(SmpHeap, 0, SmpDefaultLibPath.Buffer))
        Status = STATUS_HEAP_CORRUPTION;
    SmpDefaultLibPathBuffer = NULL;
    RtlInitUnicodeString(&SmpDefaultLibPath, NULL);
    RtlInitUnicodeString(&SmpSystemRoot, NULL);
    if (!NT_SUCCESS(RtlDestroyEnvironment(SmpDefaultEnvironment)))
        Status = STATUS_HEAP_CORRUPTION;
    SmpDefaultEnvironment = NULL;
    return Status;
}
