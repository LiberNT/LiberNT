/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a thread in a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
RtlCreateUserThread(
    _In_ HANDLE ProcessHandle,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN CreateSuspended,
    _In_ ULONG StackZeroBits,
    _In_ SIZE_T StackReserve,
    _In_ SIZE_T StackCommit,
    _In_ PTHREAD_START_ROUTINE StartAddress,
    _In_ PVOID Parameter,
    _Out_opt_ PHANDLE ThreadHandle,
    _Out_opt_ PCLIENT_ID ClientId)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PS_ATTRIBUTE_LIST Attributes;
    CLIENT_ID NewClientId;
    HANDLE NewThread;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, SecurityDescriptor);

    Attributes.TotalLength = sizeof(Attributes);
    Attributes.Attributes[0].Attribute = PS_ATTRIBUTE_CLIENT_ID;
    Attributes.Attributes[0].Size = sizeof(NewClientId);
    Attributes.Attributes[0].ValuePtr = &NewClientId;
    Attributes.Attributes[0].ReturnLength = NULL;

    Status = ZwCreateThreadEx(&NewThread,
                              THREAD_ALL_ACCESS,
                              &ObjectAttributes,
                              ProcessHandle,
                              StartAddress,
                              Parameter,
                              (CreateSuspended & 1) ? THREAD_CREATE_FLAGS_CREATE_SUSPENDED : 0,
                              StackZeroBits,
                              StackCommit,
                              StackReserve,
                              &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    if (ClientId != NULL)
        *ClientId = NewClientId;

    if (ThreadHandle != NULL)
        *ThreadHandle = NewThread;
    else
        ZwClose(NewThread);

    return Status;
}

PTEB
NTAPI
_NtCurrentTeb(VOID)
{
    return NtCurrentTeb();
}
