/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Attribute lists of new processes and threads
 * COPYRIGHT:   Adapted from Wine dlls/kernelbase/process.c
 *              Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
WINAPI
BasepValidateThreadAttributeList(
    _In_opt_ LPPROC_THREAD_ATTRIBUTE_LIST AttributeList)
{
    PBASE_PROC_THREAD_ATTRIBUTE_LIST List = (PBASE_PROC_THREAD_ATTRIBUTE_LIST)AttributeList;
    ULONG i;

    if (!List)
        return STATUS_SUCCESS;
    if (List->Count > List->Size)
        return STATUS_INVALID_PARAMETER;

    for (i = 0; i < List->Count; i++)
    {
        SIZE_T Expected;

        if (!(List->Attributes[i].Attribute & PROC_THREAD_ATTRIBUTE_THREAD))
            return STATUS_INVALID_PARAMETER;
        if (List->Attributes[i].Attribute == PROC_THREAD_ATTRIBUTE_GROUP_AFFINITY)
            Expected = sizeof(GROUP_AFFINITY);
        else if (List->Attributes[i].Attribute == PROC_THREAD_ATTRIBUTE_IDEAL_PROCESSOR)
            Expected = sizeof(PROCESSOR_NUMBER);
        else
            return STATUS_NOT_SUPPORTED;
        if (List->Attributes[i].Size != Expected)
            return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
WINAPI
BasepApplyThreadAttributeList(
    _In_opt_ LPPROC_THREAD_ATTRIBUTE_LIST AttributeList,
    _In_ HANDLE ThreadHandle)
{
    PBASE_PROC_THREAD_ATTRIBUTE_LIST List = (PBASE_PROC_THREAD_ATTRIBUTE_LIST)AttributeList;
    NTSTATUS Status = BasepValidateThreadAttributeList(AttributeList);
    ULONG i;

    for (i = 0; NT_SUCCESS(Status) && List && i < List->Count; i++)
    {
        THREADINFOCLASS Class = List->Attributes[i].Attribute == PROC_THREAD_ATTRIBUTE_GROUP_AFFINITY ? ThreadGroupInformation :
                                                                                                        ThreadIdealProcessorEx;

        /* A group affinity without processors leaves the thread as it is */
        if (Class == ThreadGroupInformation && !((PGROUP_AFFINITY)List->Attributes[i].Value)->Mask)
            continue;
        Status = NtSetInformationThread(ThreadHandle, Class, List->Attributes[i].Value, (ULONG)List->Attributes[i].Size);
    }
    return Status;
}

static
NTSTATUS
BasepMapProtectionLevel(
    _In_ DWORD Level,
    _Out_ PPS_PROTECTION Protection)
{
    static const PS_PROTECTION Levels[] =
    {
        [PROTECTION_LEVEL_WINTCB_LIGHT] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerWinTcb },
        [PROTECTION_LEVEL_WINDOWS] = { .Type = PsProtectedTypeProtected, .Signer = PsProtectedSignerWindows },
        [PROTECTION_LEVEL_WINDOWS_LIGHT] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerWindows },
        [PROTECTION_LEVEL_ANTIMALWARE_LIGHT] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerAntimalware },
        [PROTECTION_LEVEL_LSA_LIGHT] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerLsa },
        [PROTECTION_LEVEL_WINTCB] = { .Type = PsProtectedTypeProtected, .Signer = PsProtectedSignerWinTcb },
        [PROTECTION_LEVEL_CODEGEN_LIGHT] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerCodeGen },
        [PROTECTION_LEVEL_AUTHENTICODE] = { .Type = PsProtectedTypeProtected, .Signer = PsProtectedSignerAuthenticode },
        [PROTECTION_LEVEL_PPL_APP] = { .Type = PsProtectedTypeProtectedLight, .Signer = PsProtectedSignerApp }
    };

    if (Level == PROTECTION_LEVEL_SAME)
    {
        return NtQueryInformationProcess(NtCurrentProcess(), ProcessProtectionInformation, Protection, sizeof(*Protection),
                                         NULL);
    }
    if (Level >= RTL_NUMBER_OF(Levels))
        return STATUS_INVALID_PARAMETER;
    *Protection = Levels[Level];
    return STATUS_SUCCESS;
}

static
NTSTATUS
BasepCaptureCreateAttribute(
    _In_ const BASE_PROC_THREAD_ATTRIBUTE *Attribute,
    _In_ BOOL InheritHandles,
    _Inout_ PBASEP_CREATE_ATTRIBUTES Create)
{
    PVOID Value = Attribute->Value;
    SIZE_T Size = Attribute->Size;

    if (Attribute->Attribute & PROC_THREAD_ATTRIBUTE_THREAD)
        return STATUS_INVALID_PARAMETER;

    switch (Attribute->Attribute)
    {
        case PROC_THREAD_ATTRIBUTE_PARENT_PROCESS:
            Create->ParentProcess = *(PHANDLE)Value;
            return Create->ParentProcess ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;

        case PROC_THREAD_ATTRIBUTE_HANDLE_LIST:
            if (!InheritHandles)
                return STATUS_INVALID_PARAMETER;
            Create->HandleList = Value;
            Create->HandleListSize = Size;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_JOB_LIST:
            if (!Size || Size % sizeof(HANDLE))
                return STATUS_INVALID_PARAMETER;
            Create->JobList = Value;
            Create->JobCount = (ULONG)(Size / sizeof(HANDLE));
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY:
            if (Size != sizeof(DWORD) && Size != sizeof(ULONGLONG) && Size != 2 * sizeof(ULONGLONG) &&
                Size != 3 * sizeof(ULONGLONG))
            {
                return STATUS_INVALID_PARAMETER;
            }
            RtlCopyMemory(Create->MitigationOptions, Value, Size);
            Create->MitigationSize = max(Size, sizeof(ULONGLONG));
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY:
            if (Size != sizeof(DWORD))
                return STATUS_INVALID_PARAMETER;
            Create->ChildPolicy = *(PDWORD)Value;
            Create->HasChildPolicy = TRUE;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY:
            if (Size != sizeof(DWORD))
                return STATUS_INVALID_PARAMETER;
            Create->AllPackagesPolicy = *(PDWORD)Value;
            Create->HasAllPackagesPolicy = TRUE;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY:
            if (Size != sizeof(DWORD))
                return STATUS_INVALID_PARAMETER;
            Create->DesktopAppPolicy = *(PDWORD)Value;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES:
            if (Size != sizeof(SECURITY_CAPABILITIES))
                return STATUS_INVALID_PARAMETER;
            Create->Capabilities = Value;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_BNO_ISOLATION:
            if (Size != sizeof(PROC_THREAD_BNOISOLATION_ATTRIBUTE))
                return STATUS_INVALID_PARAMETER;
            Create->Isolation = Value;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_COMPONENT_FILTER:
            if (Size != sizeof(COMPONENT_FILTER))
                return STATUS_INVALID_PARAMETER;
            Create->ComponentFilter = *(PCOMPONENT_FILTER)Value;
            Create->HasComponentFilter = TRUE;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_PROTECTION_LEVEL:
            if (Size != sizeof(DWORD))
                return STATUS_INVALID_PARAMETER;
            Create->HasProtection = TRUE;
            return BasepMapProtectionLevel(*(PDWORD)Value, &Create->Protection);

        case PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE:
            if (Size != sizeof(HPCON) || !Value)
                return STATUS_INVALID_PARAMETER;
            Create->PseudoConsole = ((PBASE_PSEUDO_CONSOLE)Value)->Reference;
            return STATUS_SUCCESS;

        case PROC_THREAD_ATTRIBUTE_CONSOLE_REFERENCE:
            if (Size != sizeof(HANDLE))
                return STATUS_INVALID_PARAMETER;
            Create->ConsoleReference = *(PHANDLE)Value;
            return STATUS_SUCCESS;
    }

    /* TODO: attributes without a case here are ignored */
    return STATUS_SUCCESS;
}

BOOL
BasepCaptureCreateAttributes(
    _In_ const STARTUPINFOEXW *StartupInfo,
    _In_ BOOL InheritHandles,
    _Out_ PBASEP_CREATE_ATTRIBUTES Create)
{
    PBASE_PROC_THREAD_ATTRIBUTE_LIST List = (PBASE_PROC_THREAD_ATTRIBUTE_LIST)StartupInfo->lpAttributeList;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    if (!List)
        return TRUE;
    if (List->Count > List->Size)
        Status = STATUS_INVALID_PARAMETER;
    for (i = 0; NT_SUCCESS(Status) && i < List->Count; i++)
        Status = BasepCaptureCreateAttribute(&List->Attributes[i], InheritHandles, Create);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

VOID
BasepCloseIsolationObjects(
    _In_reads_(BASEP_ISOLATION_OBJECTS) const HANDLE *Handles,
    _In_ ULONG Count)
{
    ASSERT(Count <= BASEP_ISOLATION_OBJECTS);
    while (Count)
        NtClose(Handles[--Count]);
}

/* The directory a prefix stands for, and the links a process expects to find in it. The new token keeps them open */
NTSTATUS
BasepCreateIsolationObjects(
    _In_opt_ HANDLE Token,
    _In_ PCWSTR Prefix,
    _Out_writes_(BASEP_ISOLATION_OBJECTS) PHANDLE Handles)
{
    static const PCWSTR Links[] = { L"Local", L"Global", L"Session", L"AppContainerNamedObjects" };
    WCHAR Root[48], Directory[256], Target[96];
    ULONG SessionId = NtCurrentPeb()->SessionId, Length, i;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name, TargetName;
    NTSTATUS Status;

    C_ASSERT(RTL_NUMBER_OF(Links) + 1 == BASEP_ISOLATION_OBJECTS);

    if (Token)
    {
        Status = NtQueryInformationToken(Token, TokenSessionId, &SessionId, sizeof(SessionId), &Length);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (SessionId)
        RtlStringCbPrintfW(Root, sizeof(Root), L"\\Sessions\\%lu\\BaseNamedObjects", SessionId);
    else
        RtlStringCbCopyW(Root, sizeof(Root), L"\\BaseNamedObjects");
    Status = RtlStringCbPrintfW(Directory, sizeof(Directory), L"%s\\%s", Root, Prefix);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&Name, Directory);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_OPENIF, NULL, NULL);
    Status = NtCreateDirectoryObject(&Handles[0], DIRECTORY_ALL_ACCESS, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < RTL_NUMBER_OF(Links); i++)
    {
        if (i == 0)
        {
            RtlInitUnicodeString(&TargetName, Directory);
        }
        else if (i == 1)
        {
            RtlInitUnicodeString(&TargetName, L"\\BaseNamedObjects");
        }
        else
        {
            RtlStringCbPrintfW(Target, sizeof(Target), L"%s\\%s", Root, Links[i]);
            RtlInitUnicodeString(&TargetName, Target);
        }
        RtlInitUnicodeString(&Name, Links[i]);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_OPENIF, Handles[0], NULL);
        Status = NtCreateSymbolicLinkObject(&Handles[i + 1], SYMBOLIC_LINK_ALL_ACCESS, &Attributes, &TargetName);
        if (!NT_SUCCESS(Status))
        {
            BasepCloseIsolationObjects(Handles, i + 1);
            return Status;
        }
    }
    return STATUS_SUCCESS;
}
