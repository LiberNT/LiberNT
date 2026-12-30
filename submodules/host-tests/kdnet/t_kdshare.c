/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The debugger lends its adapter to kdnic without losing, reordering or overwriting a frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/kdnet/kdshare.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
UCHAR KdNicAddress[MAC_ADDRESS_SIZE] = { 2, 1, 2, 3, 4, 5 };
UCHAR KdNicLinkState = 1;
static KDNIC_SHARE Memory;
static PHYSICAL_ADDRESS Published;
static UCHAR Buffer[2048];
static ULONG Sent, SentLength, TxFree, LastSent;
static BOOLEAN SentAsync, FailPublish, Freed;

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

ULONG KdNicLinkSpeed(VOID) { return 1000; }
UCHAR KdNicLinkDuplex(VOID) { return 1; }

PUCHAR KdNicGetTxBuffer(PULONG Handle)
{
    if (!TxFree)
        return NULL;
    TxFree--;
    *Handle = 3;
    return Buffer;
}

BOOLEAN KdNicSend(ULONG Handle, ULONG Length)
{
    SentAsync = (Handle & TRANSMIT_ASYNC) && (Handle & ~TRANSMIT_ASYNC) == 3;
    SentLength = Length;
    LastSent = Buffer[0] | (Buffer[1] << 8);
    Sent++;
    return TRUE;
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High,
                                                   PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE Type)
{
    return Bytes == sizeof(Memory) ? &Memory : NULL;
}

VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID Base, SIZE_T Bytes, MEMORY_CACHING_TYPE Type) { Freed = Base == &Memory; }

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = 0x1234000;
    return Physical;
}

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source) { String->Buffer = (PWSTR)Source; }

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Title,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    *Key = (HANDLE)0x10;
    return FailPublish ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Title, ULONG Type, PVOID Data, ULONG Size)
{
    if (Type == REG_BINARY && Size == sizeof(Published))
        RtlCopyMemory(&Published, Data, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }

static void Receive(ULONG Number, ULONG Length)
{
    UCHAR Frame[2048] = { (UCHAR)Number, (UCHAR)(Number >> 8) };

    KdShareReceive(Frame, Length);
}

static void Queue(ULONG Number, ULONG Length)
{
    PKDNIC_FRAME Frame = KdNicRingFree(&Memory.Transmit);

    Frame->Data[0] = (UCHAR)Number;
    Frame->Data[1] = (UCHAR)(Number >> 8);
    Frame->Length = Length;
    KdNicRingProduce(&Memory.Transmit);
}

int main(void)
{
    PKDNIC_FRAME Frame;
    ULONG i;

    Receive(1, 60);
    KdShareService();
    CHECK(Sent == 0);

    FailPublish = TRUE;
    KdShareInitialize();
    CHECK(Freed && KdpShare == NULL);
    FailPublish = FALSE;
    KdShareInitialize();
    CHECK(KdpShare == &Memory && Published.QuadPart == 0x1234000);
    CHECK(Memory.Signature == KDNIC_SHARE_SIGNATURE && Memory.Length == sizeof(Memory) && Memory.Address[5] == 5);

    /* No miniport yet: nothing may pile up for it */
    Receive(1, 60);
    CHECK(KdNicRingNext(&Memory.Receive) == NULL);
    WriteRelease(&Memory.Connected, TRUE);

    /* Start just below the wrap of the counts */
    Memory.Receive.Produced = Memory.Receive.Consumed = -3;
    Memory.Transmit.Produced = Memory.Transmit.Consumed = -3;

    Receive(7, KDNIC_FRAME_SIZE + 1);
    CHECK(KdNicRingNext(&Memory.Receive) == NULL);

    /* A full queue drops the new frame and keeps the old ones */
    for (i = 0; i < KDNIC_RING_FRAMES + 5; i++)
        Receive(i, 60 + i);
    for (i = 0; i < KDNIC_RING_FRAMES; i++)
    {
        Frame = KdNicRingNext(&Memory.Receive);
        CHECK(Frame != NULL && Frame->Data[0] == (UCHAR)i && Frame->Length == 60 + i);
        KdNicRingConsume(&Memory.Receive);
    }
    CHECK(KdNicRingNext(&Memory.Receive) == NULL);

    /* A frame waits in the queue while the adapter has no free buffer */
    for (i = 0; i < KDNIC_RING_FRAMES; i++)
        Queue(i, 100 + i);
    CHECK(KdNicRingFree(&Memory.Transmit) == NULL);
    TxFree = 2;
    KdShareService();
    CHECK(Sent == 2 && LastSent == 1 && SentLength == 101 && SentAsync);
    CHECK(KdNicRingFree(&Memory.Transmit) != NULL);
    TxFree = 1000;
    KdShareService();
    CHECK(Sent == KDNIC_RING_FRAMES && LastSent == KDNIC_RING_FRAMES - 1);
    CHECK(KdNicRingNext(&Memory.Transmit) == NULL);
    CHECK(Memory.LinkUp == 1 && Memory.LinkSpeed == 1000 && Memory.LinkDuplex == 1);

    /* Without a link, and with a length no frame has, frames leave the queue unsent */
    KdNicLinkState = 0;
    Queue(1, 60);
    KdShareService();
    CHECK(Sent == KDNIC_RING_FRAMES && KdNicRingNext(&Memory.Transmit) == NULL && Memory.LinkUp == 0);
    KdNicLinkState = 1;
    Queue(1, KDNIC_FRAME_SIZE + 1);
    KdShareService();
    CHECK(Sent == KDNIC_RING_FRAMES && KdNicRingNext(&Memory.Transmit) == NULL);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
