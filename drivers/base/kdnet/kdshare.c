/*
 * PROJECT:     LiberNT Network Kernel Debugger Transport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lends the debugger's network adapter to the kdnic miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "kdnet.h"
#include <kdnicshare.h>

static PKDNIC_SHARE KdpShare;

static
BOOLEAN
KdpShareOpenKey(
    _In_opt_ HANDLE Parent,
    _In_ PCWSTR Path,
    _In_ ULONG Options,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    return NT_SUCCESS(ZwCreateKey(Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, Options, NULL));
}

static
VOID
KdpShareSetString(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ ULONG Type,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ ULONG Length)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, ValueName);
    ZwSetValueKey(Key, &Name, 0, Type, (PVOID)Text, Length);
}

/* The queues are found again at each start; the device stays, so that its connection keeps its settings */
static
BOOLEAN
KdpSharePublish(
    _In_ PHYSICAL_ADDRESS Address)
{
    static const WCHAR Hardware[] = L"root\\kdnic\0";
    static const WCHAR Description[] = L"LiberNT Kernel Debug Network Adapter";
    UNICODE_STRING Name = RTL_CONSTANT_STRING(KDNIC_SHARE_VALUE);
    HANDLE Services, Key;
    NTSTATUS Status;

    if (!KdpShareOpenKey(NULL, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\KDNET",
                         REG_OPTION_VOLATILE, &Services))
    {
        return FALSE;
    }
    if (!KdpShareOpenKey(Services, L"KDNIC", REG_OPTION_VOLATILE, &Key))
    {
        ZwClose(Services);
        return FALSE;
    }
    ZwClose(Services);
    Status = ZwSetValueKey(Key, &Name, 0, REG_BINARY, &Address, sizeof(Address));
    ZwClose(Key);
    if (!NT_SUCCESS(Status))
        return FALSE;

    if (!KdpShareOpenKey(NULL, L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\ROOT\\KDNIC",
                         REG_OPTION_NON_VOLATILE, &Services))
    {
        return FALSE;
    }
    if (!KdpShareOpenKey(Services, L"0000", REG_OPTION_NON_VOLATILE, &Key))
    {
        ZwClose(Services);
        return FALSE;
    }
    ZwClose(Services);
    KdpShareSetString(Key, L"HardwareID", REG_MULTI_SZ, Hardware, sizeof(Hardware));
    KdpShareSetString(Key, L"DeviceDesc", REG_SZ, Description, sizeof(Description));
    ZwClose(Key);
    return TRUE;
}

VOID
KdShareInitialize(VOID)
{
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    PKDNIC_SHARE Share;

    ASSERT(KdpShare == NULL);
    Lowest.QuadPart = 0;
    Boundary.QuadPart = 0;
    Highest.QuadPart = MAXLONGLONG;
    Share = MmAllocateContiguousMemorySpecifyCache(sizeof(*Share), Lowest, Highest, Boundary, MmCached);
    if (!Share)
        return;

    RtlZeroMemory(Share, sizeof(*Share));
    Share->Signature = KDNIC_SHARE_SIGNATURE;
    Share->Version = KDNIC_SHARE_VERSION;
    Share->Length = sizeof(*Share);
    RtlCopyMemory(Share->Address, KdNicAddress, sizeof(Share->Address));
    if (!KdpSharePublish(MmGetPhysicalAddress(Share)))
    {
        MmFreeContiguousMemorySpecifyCache(Share, sizeof(*Share), MmCached);
        return;
    }

    /* The caller holds the debugger port, as every reader does */
    KdpShare = Share;
}

VOID
KdShareReceive(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    PKDNIC_FRAME Free;

    if (!KdpShare || !ReadAcquire(&KdpShare->Connected) || Length > KDNIC_FRAME_SIZE)
        return;

    /* Nobody empties the queue while the machine is stopped in the debugger */
    Free = KdNicRingFree(&KdpShare->Receive);
    if (!Free)
        return;

    RtlCopyMemory(Free->Data, Frame, Length);
    Free->Length = Length;
    KdNicRingProduce(&KdpShare->Receive);
}

VOID
KdShareService(VOID)
{
    PKDNIC_FRAME Frame;
    PUCHAR Buffer;
    ULONG Handle, Count;

    if (!KdpShare)
        return;

    KdpShare->LinkSpeed = KdNicLinkSpeed();
    KdpShare->LinkDuplex = KdNicLinkDuplex();
    KdpShare->LinkUp = KdNicLinkState;
    for (Count = 0; Count < KDNIC_RING_FRAMES; Count++)
    {
        Frame = KdNicRingNext(&KdpShare->Transmit);
        if (!Frame)
            return;

        if (KdNicLinkState && Frame->Length <= KDNIC_FRAME_SIZE)
        {
            Buffer = KdNicGetTxBuffer(&Handle);
            if (!Buffer)
                return;

            RtlCopyMemory(Buffer, Frame->Data, Frame->Length);
            KdNicSend(Handle | TRANSMIT_ASYNC, Frame->Length);
        }
        KdNicRingConsume(&KdpShare->Transmit);
    }
}
