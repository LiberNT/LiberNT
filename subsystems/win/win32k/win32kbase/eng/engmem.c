/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine memory, semaphores and device control for display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

#define W32K_TAG_SEMAPHORE 'sK3W'

static
POOL_TYPE
W32kEngPoolType(
    _In_ ULONG Flags)
{
    if (Flags & FL_NONPAGED_MEMORY)
        return (Flags & FL_NON_SESSION) ? NonPagedPoolNx : NonPagedPoolSessionNx;
    return (Flags & FL_NON_SESSION) ? PagedPool : PagedPoolSession;
}

ENGAPI
PVOID
APIENTRY
EngAllocMem(
    _In_ ULONG Flags,
    _In_ ULONG Size,
    _In_ ULONG Tag)
{
    PVOID Memory;

    if (Size == 0)
        return NULL;

    Memory = ExAllocatePoolWithTag(W32kEngPoolType(Flags), Size, Tag);
    if (Memory != NULL && (Flags & FL_ZERO_MEMORY))
        RtlZeroMemory(Memory, Size);
    return Memory;
}

ENGAPI
VOID
APIENTRY
EngFreeMem(
    _In_ _Post_invalid_ PVOID Memory)
{
    if (Memory != NULL)
        ExFreePool(Memory);
}

ENGAPI
PVOID
APIENTRY
EngAllocUserMem(
    _In_ SIZE_T Size,
    _In_ ULONG Tag)
{
    PVOID Base = NULL;
    SIZE_T RegionSize = Size;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Tag);
    PAGED_CODE();

    if (Size == 0)
        return NULL;

    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegionSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return NT_SUCCESS(Status) ? Base : NULL;
}

ENGAPI
VOID
APIENTRY
EngFreeUserMem(
    _Pre_notnull_ __drv_freesMem(UserMem) PVOID Memory)
{
    PVOID Base = Memory;
    SIZE_T RegionSize = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (Memory == NULL)
        return;
    Status = ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &RegionSize, MEM_RELEASE);
    ASSERT(NT_SUCCESS(Status));
}

ENGAPI
HSEMAPHORE
APIENTRY
EngCreateSemaphore(VOID)
{
    PERESOURCE Resource;

    Resource = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(ERESOURCE), W32K_TAG_SEMAPHORE);
    if (Resource == NULL)
        return NULL;
    if (!NT_SUCCESS(ExInitializeResourceLite(Resource)))
    {
        ExFreePoolWithTag(Resource, W32K_TAG_SEMAPHORE);
        return NULL;
    }
    return (HSEMAPHORE)Resource;
}

ENGAPI
VOID
APIENTRY
EngDeleteSemaphore(
    _Inout_ __drv_freesMem(Mem) HSEMAPHORE Semaphore)
{
    PERESOURCE Resource = (PERESOURCE)Semaphore;
    NTSTATUS Status;

    if (Resource == NULL)
        return;
    ASSERT(!ExIsResourceAcquiredLite(Resource));
    Status = ExDeleteResourceLite(Resource);
    ASSERT(NT_SUCCESS(Status));
    ExFreePoolWithTag(Resource, W32K_TAG_SEMAPHORE);
}

ENGAPI
VOID
APIENTRY
EngAcquireSemaphore(
    _Inout_ HSEMAPHORE Semaphore)
{
    BOOLEAN Acquired;

    ASSERT(Semaphore != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeEnterCriticalRegion();
    Acquired = ExAcquireResourceExclusiveLite((PERESOURCE)Semaphore, TRUE);
    ASSERT(Acquired);
}

ENGAPI
BOOL
APIENTRY
EngAcquireSemaphoreNoWait(
    _Inout_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeEnterCriticalRegion();
    if (ExAcquireResourceExclusiveLite((PERESOURCE)Semaphore, FALSE))
        return TRUE;
    KeLeaveCriticalRegion();
    return FALSE;
}

ENGAPI
VOID
NTAPI
EngAcquireSemaphoreShared(
    _Inout_ HSEMAPHORE Semaphore)
{
    BOOLEAN Acquired;

    ASSERT(Semaphore != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeEnterCriticalRegion();
    Acquired = ExAcquireResourceSharedLite((PERESOURCE)Semaphore, TRUE);
    ASSERT(Acquired);
}

ENGAPI
BOOL
APIENTRY
EngAcquireSemaphoreSharedNoWait(
    _Inout_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeEnterCriticalRegion();
    if (ExAcquireResourceSharedLite((PERESOURCE)Semaphore, FALSE))
        return TRUE;
    KeLeaveCriticalRegion();
    return FALSE;
}

ENGAPI
BOOL
APIENTRY
EngIsSemaphoreSharedByCurrentThread(
    _In_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    return ExIsResourceAcquiredSharedLite((PERESOURCE)Semaphore) != 0;
}

ENGAPI
VOID
APIENTRY
EngReleaseSemaphore(
    _Inout_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    ASSERT(ExIsResourceAcquiredLite((PERESOURCE)Semaphore));
    ExReleaseResourceLite((PERESOURCE)Semaphore);
    KeLeaveCriticalRegion();
}

ENGAPI
BOOL
APIENTRY
EngIsSemaphoreOwned(
    _In_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    return ((volatile ERESOURCE *)Semaphore)->ActiveCount != 0;
}

ENGAPI
BOOL
APIENTRY
EngIsSemaphoreOwnedByCurrentThread(
    _In_ HSEMAPHORE Semaphore)
{
    ASSERT(Semaphore != NULL);
    return ExIsResourceAcquiredExclusiveLite((PERESOURCE)Semaphore);
}

ENGAPI
DWORD
APIENTRY
EngDeviceIoControl(
    _In_ HANDLE Device,
    _In_ DWORD IoControlCode,
    _In_reads_bytes_opt_(InputSize) LPVOID Input,
    _In_ DWORD InputSize,
    _Out_writes_bytes_opt_(OutputSize) LPVOID Output,
    _In_ DWORD OutputSize,
    _Out_ LPDWORD BytesReturned)
{
    PDEVICE_OBJECT DeviceObject = (PDEVICE_OBJECT)Device;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(BytesReturned != NULL);

    *BytesReturned = 0;
    if (DeviceObject == NULL)
        return ERROR_INVALID_HANDLE;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoStatus.Status = STATUS_SUCCESS;
    IoStatus.Information = 0;
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, DeviceObject, Input, InputSize, Output, OutputSize, FALSE,
                                        &Event, &IoStatus);
    if (Irp == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    *BytesReturned = (DWORD)IoStatus.Information;
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

ENGAPI
HANDLE
APIENTRY
EngGetCurrentProcessId(VOID)
{
    return PsGetCurrentProcessId();
}

ENGAPI
HANDLE
APIENTRY
EngGetCurrentThreadId(VOID)
{
    return PsGetCurrentThreadId();
}

ENGAPI
VOID
APIENTRY
EngQueryPerformanceCounter(
    _Out_ LONGLONG *Counter)
{
    LARGE_INTEGER Value = KeQueryPerformanceCounter(NULL);

    *Counter = Value.QuadPart;
}

ENGAPI
VOID
APIENTRY
EngQueryPerformanceFrequency(
    _Out_ LONGLONG *Frequency)
{
    LARGE_INTEGER Value;

    KeQueryPerformanceCounter(&Value);
    *Frequency = Value.QuadPart;
}

ENGAPI
ULONG
APIENTRY
EngGetLastError(VOID)
{
    PTEB Teb = PsGetCurrentThreadTeb();
    ULONG Error = ERROR_SUCCESS;
    struct _TEB32 *Teb32;

    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return ERROR_SUCCESS;

    _SEH2_TRY
    {
        if (PsGetCurrentProcessWow64Process() != NULL)
        {
            Teb32 = (struct _TEB32 *)((PUCHAR)Teb + Teb->WowTebOffset);
            ProbeForRead(&Teb32->LastErrorValue, sizeof(Teb32->LastErrorValue), sizeof(ULONG));
            Error = *(volatile ULONG *)&Teb32->LastErrorValue;
        }
        else
        {
            Error = Teb->LastErrorValue;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ERROR_SUCCESS;
    }
    _SEH2_END;
    return Error;
}

ENGAPI
VOID
APIENTRY
EngSetLastError(
    _In_ ULONG Error)
{
    W32kSetLastError(Error);
}
