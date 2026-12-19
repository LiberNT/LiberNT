/*
 * PROJECT:     LiberNT Raspberry Pi mailbox
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Serialize firmware transactions independently of RPIQ PnP startup
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntddk.h>
#include <libernt/rpiq_mailbox.h>
#include <debug.h>

enum
{
    RpiqRead = 0x00, RpiqStatus = 0x18, RpiqConfig = 0x1c,
    RpiqWrite = 0x20, RpiqTxStatus = 0x38, RpiqRegisterBytes = 0x40,
    RpiqEmpty = 0x40000000, RpiqFull = 0x80000000,
    RpiqBusAlias = 0xc0000000, RpiqPropertyChannel = 8, RpiqVchiqChannel = 3,
    RpiqPolls = 100000
};

static RTL_RUN_ONCE RpiqOnce = RTL_RUN_ONCE_INIT;
static KMUTEX RpiqMutex;
static struct
{
    PHYSICAL_ADDRESS Address;
    PUCHAR Registers;
    PVOID Buffer;
    ULONG Capacity, Message, References;
    BOOLEAN Outstanding;
} RpiqFirmware;

static ULONG NTAPI
RpiqInitializeMutex(PRTL_RUN_ONCE Once, PVOID Parameter, PVOID *Context)
{
    UNREFERENCED_PARAMETER(Once);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);
    KeInitializeMutex(&RpiqMutex, 0);
    return TRUE;
}

static VOID
RpiqAcquire(VOID)
{
    NTSTATUS Status;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = KeWaitForSingleObject(&RpiqMutex, Executive, KernelMode, FALSE, NULL);
    NT_ASSERT(NT_SUCCESS(Status));
}

static BOOLEAN
RpiqDrain(VOID)
{
    NT_ASSERT(KeReadStateMutex(&RpiqMutex) == 0 && RpiqFirmware.Registers);
    for (ULONG Poll = 0; Poll < RpiqPolls; ++Poll)
    {
        ULONG Message;
        if (READ_REGISTER_ULONG((PULONG)(RpiqFirmware.Registers + RpiqStatus)) & RpiqEmpty)
            return !RpiqFirmware.Outstanding;
        Message = READ_REGISTER_ULONG((PULONG)(RpiqFirmware.Registers + RpiqRead));
        if (RpiqFirmware.Outstanding && Message == RpiqFirmware.Message)
        {
            KeMemoryBarrier();
            RpiqFirmware.Outstanding = FALSE;
        }
        else
            DPRINT1("RPIQ: unexpected mailbox reply %08lx\n", Message);
    }
    return FALSE;
}

static VOID
RpiqDestroy(VOID)
{
    NT_ASSERT(KeReadStateMutex(&RpiqMutex) == 0 &&
              !RpiqFirmware.References && !RpiqFirmware.Outstanding);
    if (RpiqFirmware.Buffer)
        MmFreeContiguousMemorySpecifyCache(RpiqFirmware.Buffer, RpiqFirmware.Capacity, MmNonCached);
    if (RpiqFirmware.Registers)
        MmUnmapIoSpace(RpiqFirmware.Registers, RpiqRegisterBytes);
    RtlZeroMemory(&RpiqFirmware, sizeof(RpiqFirmware));
}

NTSTATUS NTAPI
DllInitialize(PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return RtlRunOnceExecuteOnce(&RpiqOnce, RpiqInitializeMutex, NULL, NULL);
}

NTSTATUS NTAPI
DllUnload(VOID)
{
    NTSTATUS Status = STATUS_SUCCESS;
    RpiqAcquire();
    if (RpiqFirmware.References || (RpiqFirmware.Registers && !RpiqDrain()))
        Status = STATUS_DEVICE_BUSY;
    else
        RpiqDestroy();
    KeReleaseMutex(&RpiqMutex, FALSE);
    if (!NT_SUCCESS(Status)) DPRINT1("RPIQ: mailbox library still owns live firmware state\n");
    return Status;
}

NTSTATUS NTAPI
RpiqFirmwareOpen(PHYSICAL_ADDRESS Address, PVOID *Context)
{
    NTSTATUS Status;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Context || Address.QuadPart <= 0 || (Address.LowPart & 3))
    {
        DPRINT1("RPIQ: invalid mailbox address or context\n");
        return STATUS_INVALID_PARAMETER;
    }
    *Context = NULL;
    Status = RtlRunOnceExecuteOnce(&RpiqOnce, RpiqInitializeMutex, NULL, NULL);
    if (!NT_SUCCESS(Status)) return Status;
    RpiqAcquire();
    if (RpiqFirmware.Registers && RpiqFirmware.Address.QuadPart != Address.QuadPart)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else if (RpiqFirmware.References == MAXULONG)
        Status = STATUS_INTEGER_OVERFLOW;
    else
    {
        if (!RpiqFirmware.Registers)
        {
            NT_ASSERT(!RpiqFirmware.Buffer && !RpiqFirmware.Outstanding && !RpiqFirmware.References);
            RpiqFirmware.Registers = MmMapIoSpace(Address, RpiqRegisterBytes, MmNonCached);
            if (!RpiqFirmware.Registers)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Exit;
            }
            RpiqFirmware.Address = Address;
            WRITE_REGISTER_ULONG((PULONG)(RpiqFirmware.Registers + RpiqConfig), 0);
        }
        ++RpiqFirmware.References;
        *Context = &RpiqFirmware;
        Status = STATUS_SUCCESS;
    }
Exit:
    KeReleaseMutex(&RpiqMutex, FALSE);
    if (!NT_SUCCESS(Status)) DPRINT1("RPIQ: mailbox open failed %08lx\n", Status);
    return Status;
}

VOID NTAPI
RpiqFirmwareClose(PVOID Context)
{
    NT_ASSERT(Context == &RpiqFirmware);
    RpiqAcquire();
    NT_ASSERT(RpiqFirmware.References && RpiqFirmware.Registers);
    if (!--RpiqFirmware.References)
    {
        if (!RpiqDrain())
            DPRINT1("RPIQ: retaining firmware-owned mailbox buffer for a late reply\n");
        else
            RpiqDestroy();
    }
    KeReleaseMutex(&RpiqMutex, FALSE);
}

static NTSTATUS
RpiqSubmit(ULONG Message)
{
    NT_ASSERT(KeReadStateMutex(&RpiqMutex) == 0 && RpiqFirmware.References && RpiqFirmware.Registers);
    NT_ASSERT(!RpiqFirmware.Outstanding);
    for (ULONG Poll = 0; Poll < RpiqPolls; ++Poll)
    {
        if (!(READ_REGISTER_ULONG((PULONG)(RpiqFirmware.Registers + RpiqTxStatus)) & RpiqFull))
        {
            KeMemoryBarrier();
            WRITE_REGISTER_ULONG((PULONG)(RpiqFirmware.Registers + RpiqWrite), Message);
            return STATUS_SUCCESS;
        }
        KeStallExecutionProcessor(10);
    }
    return STATUS_IO_TIMEOUT;
}

NTSTATUS NTAPI
RpiqFirmwareProperty(PVOID Context, PVOID Buffer, ULONG Bytes)
{
    PHYSICAL_ADDRESS Low = {0}, High, Boundary = {0}, Physical;
    NTSTATUS Status = STATUS_SUCCESS;
    NT_ASSERT(Context == &RpiqFirmware && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Buffer || ((ULONG_PTR)Buffer & 3) || Bytes < 3 * sizeof(ULONG) || (Bytes & 3) ||
        *(PULONG)Buffer != Bytes || ((PULONG)Buffer)[1] != 0)
    {
        DPRINT1("RPIQ: invalid property buffer\n");
        return STATUS_INVALID_PARAMETER;
    }
    RpiqAcquire();
    NT_ASSERT(RpiqFirmware.References && RpiqFirmware.Registers);
    if (!RpiqDrain())
    {
        Status = STATUS_DEVICE_BUSY;
        goto Exit;
    }
    if (Bytes > RpiqFirmware.Capacity)
    {
        PVOID Allocation;
        High.QuadPart = 0x3fffffff;
        Allocation = MmAllocateContiguousMemorySpecifyCache(Bytes, Low, High, Boundary, MmNonCached);
        if (!Allocation)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Exit;
        }
        if (RpiqFirmware.Buffer)
            MmFreeContiguousMemorySpecifyCache(RpiqFirmware.Buffer, RpiqFirmware.Capacity, MmNonCached);
        RpiqFirmware.Buffer = Allocation;
        RpiqFirmware.Capacity = Bytes;
    }
    Physical = MmGetPhysicalAddress(RpiqFirmware.Buffer);
    NT_ASSERT(Physical.QuadPart && Physical.QuadPart + Bytes <= 0x40000000 && !(Physical.LowPart & 15));
    RtlCopyMemory(RpiqFirmware.Buffer, Buffer, Bytes);
    RpiqFirmware.Message = Physical.LowPart | RpiqBusAlias | RpiqPropertyChannel;
    Status = RpiqSubmit(RpiqFirmware.Message);
    if (!NT_SUCCESS(Status)) goto Exit;
    RpiqFirmware.Outstanding = TRUE;
    for (ULONG Poll = 0; Poll < RpiqPolls; ++Poll)
    {
        if (RpiqDrain())
        {
            RtlCopyMemory(Buffer, RpiqFirmware.Buffer, Bytes);
            goto Exit;
        }
        KeStallExecutionProcessor(10);
    }
    Status = STATUS_IO_TIMEOUT;
Exit:
    if (!RpiqFirmware.Outstanding && RpiqFirmware.Buffer)
    {
        MmFreeContiguousMemorySpecifyCache(RpiqFirmware.Buffer, RpiqFirmware.Capacity, MmNonCached);
        RpiqFirmware.Buffer = NULL;
        RpiqFirmware.Capacity = 0;
    }
    KeReleaseMutex(&RpiqMutex, FALSE);
    if (!NT_SUCCESS(Status)) DPRINT1("RPIQ: property transaction failed %08lx\n", Status);
    return Status;
}

NTSTATUS NTAPI
RpiqFirmwareVchiq(PVOID Context, ULONG Value)
{
    NTSTATUS Status;
    NT_ASSERT(Context == &RpiqFirmware && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Value & 15)
    {
        DPRINT1("RPIQ: unaligned VCHIQ mailbox value %08lx\n", Value);
        return STATUS_INVALID_PARAMETER;
    }
    RpiqAcquire();
    Status = RpiqDrain() ? RpiqSubmit(Value | RpiqVchiqChannel) : STATUS_DEVICE_BUSY;
    KeReleaseMutex(&RpiqMutex, FALSE);
    if (!NT_SUCCESS(Status)) DPRINT1("RPIQ: VCHIQ transaction failed %08lx\n", Status);
    return Status;
}
