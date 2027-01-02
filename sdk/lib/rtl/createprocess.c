/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creating a process from a parameter block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_CREATE_PROCESS_ATTRIBUTES 9

typedef struct _RTLP_CREATE_PROCESS_LIST
{
    SIZE_T TotalLength;
    PS_ATTRIBUTE Attributes[RTLP_CREATE_PROCESS_ATTRIBUTES];
} RTLP_CREATE_PROCESS_LIST, *PRTLP_CREATE_PROCESS_LIST;

C_ASSERT(FIELD_OFFSET(RTLP_CREATE_PROCESS_LIST, Attributes) == FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes));

static const USHORT RtlpParameterStrings[] =
{
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CurrentDirectory.DosPath),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DllPath),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ImagePathName),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CommandLine),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, WindowTitle),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DesktopInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ShellInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, RuntimeData),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, RedirectionDllName)
};

static
VOID
RtlpMoveParameterStrings(
    _Inout_ PRTL_USER_PROCESS_PARAMETERS Parameters,
    _In_ ULONG_PTR Displacement)
{
    PUNICODE_STRING String;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(RtlpParameterStrings); Index++)
    {
        String = (PUNICODE_STRING)((PUCHAR)Parameters + RtlpParameterStrings[Index]);
        if (String->Buffer != NULL)
            String->Buffer = (PWSTR)((ULONG_PTR)String->Buffer + Displacement);
    }
}

PRTL_USER_PROCESS_PARAMETERS
NTAPI
RtlNormalizeProcessParams(
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters)
{
    if (Parameters != NULL && !(Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
    {
        RtlpMoveParameterStrings(Parameters, (ULONG_PTR)Parameters);
        Parameters->Flags |= RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    }

    return Parameters;
}

PRTL_USER_PROCESS_PARAMETERS
NTAPI
RtlDeNormalizeProcessParams(
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters)
{
    if (Parameters != NULL && (Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
    {
        RtlpMoveParameterStrings(Parameters, 0 - (ULONG_PTR)Parameters);
        Parameters->Flags &= ~RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    }

    return Parameters;
}

static
VOID
RtlpAddProcessAttribute(
    _Inout_ PRTLP_CREATE_PROCESS_LIST List,
    _In_ ULONG_PTR Attribute,
    _In_ SIZE_T Size,
    _In_ ULONG_PTR Value)
{
    ULONG Index = (ULONG)((List->TotalLength - FIELD_OFFSET(RTLP_CREATE_PROCESS_LIST, Attributes)) /
                          sizeof(PS_ATTRIBUTE));

    ASSERT(Index < RTL_NUMBER_OF(List->Attributes));

    List->Attributes[Index].Attribute = Attribute;
    List->Attributes[Index].Size = Size;
    List->Attributes[Index].Value = Value;
    List->Attributes[Index].ReturnLength = NULL;
    List->TotalLength += sizeof(PS_ATTRIBUTE);
}

NTSTATUS
NTAPI
RtlCreateUserProcess(
    _In_ PUNICODE_STRING ImageFileName,
    _In_ ULONG ExtendedParameters,
    _In_ PRTL_USER_PROCESS_PARAMETERS ProcessParameters,
    _In_opt_ PSECURITY_DESCRIPTOR ProcessSecurityDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR ThreadSecurityDescriptor,
    _In_opt_ HANDLE ParentProcess,
    _In_ BOOLEAN InheritHandles,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ HANDLE TokenHandle,
    _Out_ PRTL_USER_PROCESS_INFORMATION ProcessInformation)
{
    OBJECT_ATTRIBUTES ProcessAttributes, ThreadAttributes;
    PS_STD_HANDLE_INFO StandardHandles = { PsAlwaysDuplicate, 0 };
    USHORT PreferredNode = HIWORD(ExtendedParameters);
    RTLP_CREATE_PROCESS_LIST List;
    PS_PROTECTION Protection = { 0 };
    PS_CREATE_INFO CreateInfo;
    ULONG ProcessFlags = 0;
    NTSTATUS Status;

    if (ImageFileName == NULL) return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(ProcessInformation, sizeof(*ProcessInformation));
    ProcessInformation->Size = sizeof(*ProcessInformation);

    RtlNormalizeProcessParams(ProcessParameters);

    if (ProcessParameters->Flags & RTL_USER_PROCESS_PARAMETERS_SECURE_PROCESS)
    {
        /* TODO: create the process in a virtual trust level of its own */
        ProcessParameters->Flags &= ~RTL_USER_PROCESS_PARAMETERS_SECURE_PROCESS;
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    if (InheritHandles) ProcessFlags |= PROCESS_CREATE_FLAGS_INHERIT_HANDLES;
    if (ProcessParameters->Flags & RTL_USER_PROCESS_PARAMETERS_SESSION_OWNER)
        ProcessFlags |= PROCESS_CREATE_FLAGS_CREATE_SESSION;

    InitializeObjectAttributes(&ProcessAttributes, NULL, 0, NULL, ProcessSecurityDescriptor);
    InitializeObjectAttributes(&ThreadAttributes, NULL, 0, NULL, ThreadSecurityDescriptor);

    RtlZeroMemory(&CreateInfo, sizeof(CreateInfo));
    CreateInfo.Size = sizeof(CreateInfo);

    List.TotalLength = FIELD_OFFSET(RTLP_CREATE_PROCESS_LIST, Attributes);
    RtlpAddProcessAttribute(&List,
                            PS_ATTRIBUTE_IMAGE_NAME,
                            ImageFileName->Length,
                            (ULONG_PTR)ImageFileName->Buffer);
    RtlpAddProcessAttribute(&List,
                            PS_ATTRIBUTE_CLIENT_ID,
                            sizeof(ProcessInformation->ClientId),
                            (ULONG_PTR)&ProcessInformation->ClientId);
    RtlpAddProcessAttribute(&List,
                            PS_ATTRIBUTE_IMAGE_INFO,
                            sizeof(ProcessInformation->ImageInformation),
                            (ULONG_PTR)&ProcessInformation->ImageInformation);
    RtlpAddProcessAttribute(&List,
                            PS_ATTRIBUTE_STD_HANDLE_INFO,
                            sizeof(StandardHandles),
                            (ULONG_PTR)&StandardHandles);

    if (ParentProcess != NULL)
        RtlpAddProcessAttribute(&List, PS_ATTRIBUTE_PARENT_PROCESS, sizeof(HANDLE), (ULONG_PTR)ParentProcess);
    if (DebugPort != NULL)
        RtlpAddProcessAttribute(&List, PS_ATTRIBUTE_DEBUG_PORT, sizeof(HANDLE), (ULONG_PTR)DebugPort);
    if (TokenHandle != NULL)
        RtlpAddProcessAttribute(&List, PS_ATTRIBUTE_TOKEN, sizeof(HANDLE), (ULONG_PTR)TokenHandle);
    if (PreferredNode != 0)
        RtlpAddProcessAttribute(&List, PS_ATTRIBUTE_PREFERRED_NODE, sizeof(USHORT), PreferredNode - 1);
    if (ProcessParameters->Flags & RTL_USER_PROCESS_PARAMETERS_PROTECTED_PROCESS)
    {
        /* TODO: leave the level out once the kernel takes it from the signature of the image */
        Protection.Type = PsProtectedTypeProtectedLight;
        Protection.Signer = PsProtectedSignerWinTcb;
        ProcessFlags |= PROCESS_CREATE_FLAGS_PROTECTED_PROCESS;
        RtlpAddProcessAttribute(&List, PS_ATTRIBUTE_PROTECTION_LEVEL, sizeof(Protection), Protection.Level);
    }

    Status = ZwCreateUserProcess(&ProcessInformation->ProcessHandle,
                                 &ProcessInformation->ThreadHandle,
                                 PROCESS_ALL_ACCESS,
                                 THREAD_ALL_ACCESS,
                                 &ProcessAttributes,
                                 &ThreadAttributes,
                                 ProcessFlags,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED,
                                 ProcessParameters,
                                 &CreateInfo,
                                 (PPS_ATTRIBUTE_LIST)&List);
    if (!NT_SUCCESS(Status)) return Status;

    ASSERT(CreateInfo.State == PsCreateSuccess);
    ZwClose(CreateInfo.SuccessState.FileHandle);
    ZwClose(CreateInfo.SuccessState.SectionHandle);
    return Status;
}
