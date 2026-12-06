/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Caller-owned completion packets and IoSetIoCompletionEx
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct _TEST_MINI_PACKET
{
    LIST_ENTRY ListEntry;
    ULONG PacketType;
    PVOID KeyContext;
    PVOID ApcContext;
    NTSTATUS IoStatus;
    ULONG_PTR IoStatusInformation;
    PVOID MiniPacketCallback;
    PVOID Context;
    BOOLEAN Allocated;
} TEST_MINI_PACKET, *PTEST_MINI_PACKET;

typedef VOID (NTAPI *PMINI_CALLBACK)(PTEST_MINI_PACKET, PVOID);
typedef PTEST_MINI_PACKET (NTAPI *PALLOCATE)(PMINI_CALLBACK, PVOID);
typedef VOID (NTAPI *PINITIALIZE)(PTEST_MINI_PACKET, PMINI_CALLBACK, PVOID);
typedef VOID (NTAPI *PFREE)(PTEST_MINI_PACKET);
typedef NTSTATUS (NTAPI *PCREATE_PORT)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG);
typedef NTSTATUS (NTAPI *PREMOVE)(HANDLE, PVOID *, PVOID *, PIO_STATUS_BLOCK, PLARGE_INTEGER);
typedef NTSTATUS (NTAPI *PSET_EX)(PVOID, PVOID, PVOID, NTSTATUS, ULONG_PTR, BOOLEAN, PTEST_MINI_PACKET);

static volatile LONG Calls;
static PTEST_MINI_PACKET volatile CalledPacket;
static PVOID volatile CalledContext;
static ULONG CalledPacketType;
static KIRQL CalledIrql;

static
VOID
NTAPI
MiniCallback(
    _In_ PTEST_MINI_PACKET Packet,
    _In_opt_ PVOID Context)
{
    InterlockedIncrement(&Calls);
    CalledPacket = Packet;
    CalledContext = Context;
    CalledPacketType = Packet->PacketType;
    CalledIrql = KeGetCurrentIrql();
}

START_TEST(IoMiniCompletionPacket)
{
    UNICODE_STRING Name;
    PALLOCATE pAllocate;
    PINITIALIZE pInitialize;
    PFREE pFree;
    PSET_EX pSetEx;
    PCREATE_PORT ZwCreateIoCompletion;
    PREMOVE ZwRemoveIoCompletion;
    PTEST_MINI_PACKET Packet;
    TEST_MINI_PACKET Local;
    HANDLE Port;
    PVOID PortObject;
    PVOID Key, Apc;
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER Zero;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"IoAllocateMiniCompletionPacket");
    pAllocate = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"IoInitializeMiniCompletionPacket");
    pInitialize = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"IoFreeMiniCompletionPacket");
    pFree = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"IoSetIoCompletionEx");
    pSetEx = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ZwCreateIoCompletion");
    ZwCreateIoCompletion = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ZwRemoveIoCompletion");
    ZwRemoveIoCompletion = MmGetSystemRoutineAddress(&Name);
    if (!ZwCreateIoCompletion || !ZwRemoveIoCompletion)
    {
        skip(FALSE, "completion port routines missing\n");
        return;
    }
    if (!pAllocate || !pInitialize || !pFree || !pSetEx)
    {
        skip(FALSE, "mini completion packet routines missing\n");
        return;
    }

    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(Port, IO_COMPLETION_ALL_ACCESS, NULL, KernelMode, &PortObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Zero.QuadPart = 0;

    Packet = pAllocate(MiniCallback, (PVOID)0x77);
    ok(Packet != NULL, "no packet\n");
    if (Packet)
    {
        ok_eq_ulong(Packet->PacketType, 4UL);
        ok_eq_pointer(Packet->MiniPacketCallback, (PVOID)MiniCallback);
        ok_eq_pointer(Packet->Context, (PVOID)0x77);
        ok_eq_uint(Packet->Allocated, TRUE);
        Status = pSetEx(PortObject, (PVOID)0x11, (PVOID)0x22, STATUS_PENDING, 0x33, FALSE, Packet);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_long(Calls, 0L);
        ok_eq_ulong(Packet->PacketType, 4UL);
        ok_eq_pointer(Packet->KeyContext, (PVOID)0x11);
        ok_eq_pointer(Packet->ApcContext, (PVOID)0x22);
        ok_eq_hex(Packet->IoStatus, STATUS_PENDING);
        ok_eq_ulongptr(Packet->IoStatusInformation, 0x33);
        Key = Apc = NULL;
        Status = ZwRemoveIoCompletion(Port, &Key, &Apc, &Iosb, &Zero);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_pointer(Key, (PVOID)0x11);
        ok_eq_pointer(Apc, (PVOID)0x22);
        ok_eq_hex(Iosb.Status, STATUS_PENDING);
        ok_eq_ulongptr(Iosb.Information, 0x33);
        ok_eq_long(Calls, 1L);
        ok_eq_pointer(CalledPacket, Packet);
        ok_eq_pointer(CalledContext, (PVOID)0x77);
        ok_eq_ulong(CalledPacketType, 4UL);
        ok_eq_uint(CalledIrql, PASSIVE_LEVEL);
        Status = ZwRemoveIoCompletion(Port, &Key, &Apc, &Iosb, &Zero);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        ok_eq_long(Calls, 1L);
        pFree(Packet);
    }

    RtlFillMemory(&Local, sizeof(Local), 0xcc);
    pInitialize(&Local, MiniCallback, (PVOID)0x99);
    ok_eq_ulong(Local.PacketType, 4UL);
    ok_eq_pointer(Local.MiniPacketCallback, (PVOID)MiniCallback);
    ok_eq_pointer(Local.Context, (PVOID)0x99);
    ok_eq_uint(Local.Allocated, FALSE);
    ok_eq_pointer(Local.ListEntry.Flink, (PVOID)(ULONG_PTR)0xCCCCCCCCCCCCCCCCULL);
    Calls = 0;
    Status = pSetEx(PortObject, (PVOID)0x44, NULL, STATUS_SUCCESS, 0, FALSE, &Local);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObDereferenceObject(PortObject);
    ZwClose(Port);
    ok_eq_long(Calls, 1L);
    ok_eq_pointer(CalledPacket, &Local);
    ok_eq_pointer(CalledContext, (PVOID)0x99);
}
