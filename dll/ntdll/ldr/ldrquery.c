/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What is known about the loaded modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
LdrFindEntryForAddress(
    _In_ PVOID Address,
    _Out_ PLDR_DATA_TABLE_ENTRY *Module)
{
    const BOOLEAN LockList = !LdrpOwnsLoaderLock();
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    if (LockList)
        RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    LdrEntry = LdrpFindImageByAddress(Address);
    if (LockList)
        RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);

    if (LdrEntry == NULL)
        return STATUS_DLL_NOT_FOUND;
    *Module = LdrEntry;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrEnumerateLoadedModules(
    _Reserved_ ULONG ReservedFlag,
    _In_ PLDR_ENUM_CALLBACK EnumProc,
    _In_opt_ PVOID Context)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    ULONG_PTR Cookie;
    BOOLEAN Stop = FALSE;
    NTSTATUS Status;

    if (ReservedFlag != 0 || EnumProc == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = LdrLockLoaderLock(0, NULL, &Cookie);
    if (!NT_SUCCESS(Status))
        return Status;

    /* An exception of the callback is the caller's */
    _SEH2_TRY
    {
        for (Link = Head->Flink; Link != Head && !Stop; Link = Link->Flink)
            EnumProc(CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks), Context, &Stop);
    }
    _SEH2_FINALLY
    {
        LdrUnlockLoaderLock(0, Cookie);
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

static
USHORT
LdrpGetInitializationIndex(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link;
    USHORT Index = 0;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Index++;
        if (Link == &LdrEntry->InInitializationOrderLinks)
            break;
    }
    return Index;
}

static
NTSTATUS
LdrpDescribeModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _Inout_ PRTL_PROCESS_MODULE_INFORMATION Information)
{
    UNICODE_STRING FullName = LdrEntry->FullDllName;
    ANSI_STRING Path;
    NTSTATUS Status;
    ULONG i;

    /* The section, the mapped base and the load order are left as the caller has them */
    Information->ImageBase = LdrEntry->DllBase;
    Information->ImageSize = LdrEntry->SizeOfImage;
    Information->Flags = LdrEntry->Flags;
    Information->InitOrderIndex = LdrpGetInitializationIndex(LdrEntry);
    Information->LoadCount = (USHORT)min(LdrEntry->DdagNode->LoadCount, MAXUSHORT);
    Information->OffsetToFileName = 0;

    RtlInitEmptyAnsiString(&Path, Information->FullPathName, sizeof(Information->FullPathName));
    Status = RtlUnicodeStringToAnsiString(&Path, &FullName, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = Path.Length; i > 0 && Information->FullPathName[i - 1] != '\\'; i--);
    Information->OffsetToFileName = (USHORT)i;
    return STATUS_SUCCESS;
}

/* NumberOfModules and the size are those of all modules, also when the buffer ends before the last one */
static
NTSTATUS
LdrpDescribeModules(
    _Out_writes_bytes_to_(Size, *RequiredSize) PRTL_PROCESS_MODULES ModuleInformation,
    _In_ ULONG Size,
    _Out_ PULONG RequiredSize)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    ULONG Count = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *RequiredSize = FIELD_OFFSET(RTL_PROCESS_MODULES, Modules);
    if (Size < *RequiredSize)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    else
        ModuleInformation->NumberOfModules = 0;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        *RequiredSize += sizeof(RTL_PROCESS_MODULE_INFORMATION);
        if (*RequiredSize > Size)
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
        }
        else
        {
            Status = LdrpDescribeModule(CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks),
                                        &ModuleInformation->Modules[Count]);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        Count++;
        if (Size >= sizeof(RTL_PROCESS_MODULES))
            ModuleInformation->NumberOfModules = Count;
    }
    return Status;
}

NTSTATUS
NTAPI
LdrQueryProcessModuleInformationEx(
    _In_opt_ ULONG ProcessId,
    _Reserved_ ULONG Reserved,
    _Out_writes_bytes_to_(Size, *ReturnedSize) PRTL_PROCESS_MODULES ModuleInformation,
    _In_ ULONG Size,
    _Out_opt_ PULONG ReturnedSize)
{
    ULONG RequiredSize = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    /* TODO: another process is not looked at */
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(Reserved);

    RtlEnterCriticalSection(&LdrpLoaderLock);
    _SEH2_TRY
    {
        Status = LdrpDescribeModules(ModuleInformation, Size, &RequiredSize);
        if (ReturnedSize != NULL)
            *ReturnedSize = RequiredSize;
    }
    _SEH2_FINALLY
    {
        RtlLeaveCriticalSection(&LdrpLoaderLock);
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NTAPI
LdrQueryProcessModuleInformation(
    _Out_writes_bytes_to_(Size, *ReturnedSize) PRTL_PROCESS_MODULES ModuleInformation,
    _In_ ULONG Size,
    _Out_opt_ PULONG ReturnedSize)
{
    return LdrQueryProcessModuleInformationEx(0, 0, ModuleInformation, Size, ReturnedSize);
}

static
BOOLEAN
LdrpIsNamed(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_opt_ PCUNICODE_STRING BaseDllName,
    _In_opt_ PCUNICODE_STRING FullDllName)
{
    /* A module on its way out has left this list already */
    if (LdrEntry->InMemoryOrderLinks.Flink == NULL)
        return FALSE;
    if (BaseDllName != NULL && !RtlEqualUnicodeString(BaseDllName, &LdrEntry->BaseDllName, TRUE))
        return FALSE;
    if (FullDllName != NULL)
        return RtlEqualUnicodeString(FullDllName, &LdrEntry->FullDllName, TRUE);

    /* The base name of ntdll.dll always means the system's */
    return LdrpNtDllDataTableEntry == NULL || LdrEntry == LdrpNtDllDataTableEntry ||
           !RtlEqualUnicodeString(BaseDllName, &LdrpNtDllDataTableEntry->BaseDllName, TRUE);
}

NTSTATUS
NTAPI
LdrGetDllHandleByName(
    _In_opt_ PUNICODE_STRING BaseDllName,
    _In_opt_ PUNICODE_STRING FullDllName,
    _Out_ PVOID *DllHandle)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PVOID DllBase = NULL;
    ULONG_PTR Cookie;
    NTSTATUS Status;

    if (BaseDllName == NULL && FullDllName == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = LdrLockLoaderLock(0, NULL, &Cookie);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Link = Head->Flink; Link != Head && DllBase == NULL; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (LdrpIsNamed(LdrEntry, BaseDllName, FullDllName) && LdrpReferenceModule(LdrEntry, FALSE))
            DllBase = LdrEntry->DllBase;
    }
    LdrUnlockLoaderLock(0, Cookie);

    if (DllBase == NULL)
        return STATUS_DLL_NOT_FOUND;
    *DllHandle = DllBase;
    return STATUS_SUCCESS;
}

/* The module can go away after the lock is released, so its name is copied before. Memory for it is taken without the lock. */
static
NTSTATUS
LdrpCopyFullDllName(
    _In_ PVOID DllBase,
    _Inout_ PLDRP_NAME_BUFFER FullName)
{
    const BOOLEAN LockList = !LdrpOwnsLoaderLock();
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status;
    USHORT Missing;

    do
    {
        Missing = 0;
        Status = STATUS_DLL_NOT_FOUND;
        if (LockList)
            RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
        if (LdrpCheckForLoadedDllHandle(DllBase, &LdrEntry))
        {
            Status = STATUS_SUCCESS;
            if (LdrEntry->FullDllName.Length + sizeof(UNICODE_NULL) > FullName->Name.MaximumLength)
                Missing = LdrEntry->FullDllName.Length;
            else
                Status = LdrpAppendName(FullName, LdrEntry->FullDllName.Buffer, LdrEntry->FullDllName.Length);
        }
        if (LockList)
            RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);
        if (Missing != 0)
            Status = LdrpReserveName(FullName, Missing);
    } while (NT_SUCCESS(Status) && Missing != 0);
    return Status;
}

/* What fits is copied */
NTSTATUS
NTAPI
LdrGetDllFullName(
    _In_opt_ PVOID DllHandle,
    _Inout_ PUNICODE_STRING FullDllName)
{
    LDRP_NAME_BUFFER FullName;
    NTSTATUS Status;

    LdrpInitializeNameBuffer(&FullName);
    Status = LdrpCopyFullDllName(DllHandle != NULL ? DllHandle : NtCurrentPeb()->ImageBaseAddress, &FullName);
    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            /* FIXME: a name that fits without its null is no failure, but GetModuleFileNameW relies on that */
            RtlCopyUnicodeString(FullDllName, &FullName.Name);
            if (FullName.Name.Length + sizeof(UNICODE_NULL) > FullDllName->MaximumLength)
                Status = STATUS_BUFFER_TOO_SMALL;
        }
        _SEH2_FINALLY
        {
            LdrpFreeNameBuffer(&FullName);
        }
        _SEH2_END;
    }
    return Status;
}
