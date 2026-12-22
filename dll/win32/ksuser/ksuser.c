/*
 * PROJECT:     LiberNT Kernel Streaming User Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens pins, clocks, allocators and nodes of streaming drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ks.h>

C_ASSERT(sizeof(KSSTRING_Pin) == sizeof(KSSTRING_Clock));
C_ASSERT(sizeof(KSSTRING_Pin) == sizeof(KSSTRING_Allocator));
C_ASSERT(sizeof(KSSTRING_Pin) == sizeof(KSSTRING_TopologyNode));

#define KIND_LENGTH (sizeof(KSSTRING_Pin) / sizeof(WCHAR) - 1)

/* The name of the new object is its kind, a separator and the parameters as they are in memory */
static
NTSTATUS
CreateObject(
    _In_ HANDLE Parent,
    _In_reads_(KIND_LENGTH) PCWSTR Kind,
    _In_reads_bytes_(Size) const VOID *Parameters,
    _In_ ULONG Size,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Handle)
{
    const ULONG Prefix = (KIND_LENGTH + 1) * sizeof(WCHAR);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (Size > UNICODE_STRING_MAX_BYTES - Prefix)
        return STATUS_INVALID_PARAMETER;
    Name.Length = Name.MaximumLength = (USHORT)(Prefix + Size);
    Name.Buffer = HeapAlloc(GetProcessHeap(), 0, Name.Length);
    if (Name.Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    CopyMemory(Name.Buffer, Kind, KIND_LENGTH * sizeof(WCHAR));
    Name.Buffer[KIND_LENGTH] = L'\\';
    CopyMemory(Name.Buffer + KIND_LENGTH + 1, Parameters, Size);

    /* Nothing waits for this handle to finish a request, so a stream can have several at a time */
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, Parent, NULL);
    Status = NtCreateFile(Handle, Access, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN, 0, NULL, 0);
    HeapFree(GetProcessHeap(), 0, Name.Buffer);
    if (!NT_SUCCESS(Status))
        *Handle = NULL;
    return Status;
}

static
DWORD
Win32Result(
    _In_ NTSTATUS Status)
{
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

DWORD
WINAPI
KsCreatePin(
    _In_ HANDLE FilterHandle,
    _In_ PKSPIN_CONNECT Connect,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE ConnectionHandle)
{
    PKSDATAFORMAT Format = (PKSDATAFORMAT)(Connect + 1);
    ULONG Size = Format->FormatSize;

    /* A list of attributes follows the format at the next multiple of eight */
    if (Format->Flags & KSDATAFORMAT_ATTRIBUTES)
    {
        Size = (Size + 7) & ~7;
        Size += ((PKSMULTIPLE_ITEM)((PUCHAR)Format + Size))->Size;
    }
    return Win32Result(CreateObject(FilterHandle, KSSTRING_Pin, Connect, sizeof(*Connect) + Size, DesiredAccess, ConnectionHandle));
}

DWORD
WINAPI
KsCreateAllocator(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSALLOCATOR_FRAMING AllocatorFraming,
    _Out_ PHANDLE AllocatorHandle)
{
    return Win32Result(CreateObject(ConnectionHandle, KSSTRING_Allocator, AllocatorFraming, sizeof(*AllocatorFraming), GENERIC_READ, AllocatorHandle));
}

DWORD
WINAPI
KsCreateClock(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSCLOCK_CREATE ClockCreate,
    _Out_ PHANDLE ClockHandle)
{
    return Win32Result(CreateObject(ConnectionHandle, KSSTRING_Clock, ClockCreate, sizeof(*ClockCreate), GENERIC_READ, ClockHandle));
}

DWORD
WINAPI
KsCreateTopologyNode(
    _In_ HANDLE ParentHandle,
    _In_ PKSNODE_CREATE NodeCreate,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE NodeHandle)
{
    return Win32Result(CreateObject(ParentHandle, KSSTRING_TopologyNode, NodeCreate, sizeof(*NodeCreate), DesiredAccess, NodeHandle));
}

/* TODO: ask the device broker for the handle when the caller runs in an application container */

HRESULT
WINAPI
KsCreatePin2(
    _In_ HANDLE FilterHandle,
    _In_ PKSPIN_CONNECT Connect,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE ConnectionHandle)
{
    return HRESULT_FROM_WIN32(KsCreatePin(FilterHandle, Connect, DesiredAccess, ConnectionHandle));
}

HRESULT
WINAPI
KsCreateAllocator2(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSALLOCATOR_FRAMING AllocatorFraming,
    _Out_ PHANDLE AllocatorHandle)
{
    return HRESULT_FROM_WIN32(KsCreateAllocator(ConnectionHandle, AllocatorFraming, AllocatorHandle));
}

HRESULT
WINAPI
KsCreateClock2(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSCLOCK_CREATE ClockCreate,
    _Out_ PHANDLE ClockHandle)
{
    return HRESULT_FROM_WIN32(KsCreateClock(ConnectionHandle, ClockCreate, ClockHandle));
}

HRESULT
WINAPI
KsCreateTopologyNode2(
    _In_ HANDLE ParentHandle,
    _In_ PKSNODE_CREATE NodeCreate,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE NodeHandle)
{
    return HRESULT_FROM_WIN32(KsCreateTopologyNode(ParentHandle, NodeCreate, DesiredAccess, NodeHandle));
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
