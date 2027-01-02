/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scenario driver of the resource-list size exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ULONG NTAPI PnpDetermineResourceListSize(PCM_RESOURCE_LIST ResourceList);

static int Failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); Failures++; } \
} while (0)

/* Independently lay out a resource list byte by byte and return its true end offset */
static ULONG
TrueListEnd(UCHAR *Buf, ULONG FullCount, const ULONG *PartialCounts, const ULONG *DataSizes)
{
    UCHAR *Cursor = Buf + FIELD_OFFSET(CM_RESOURCE_LIST, List);
    ULONG f, p;

    for (f = 0; f < FullCount; f++)
    {
        CM_FULL_RESOURCE_DESCRIPTOR *Full = (CM_FULL_RESOURCE_DESCRIPTOR *)Cursor;
        CM_PARTIAL_RESOURCE_DESCRIPTOR *Partial;
        ULONG Count = PartialCounts[f];

        Full->InterfaceType = 0;
        Full->BusNumber = 0;
        Full->PartialResourceList.Version = 1;
        Full->PartialResourceList.Revision = 1;
        Full->PartialResourceList.Count = Count;
        Partial = &Full->PartialResourceList.PartialDescriptors[0];
        Cursor += FIELD_OFFSET(CM_FULL_RESOURCE_DESCRIPTOR, PartialResourceList.PartialDescriptors);

        for (p = 0; p < Count; p++)
        {
            memset(Partial, 0, sizeof(*Partial));
            if (p + 1 == Count && DataSizes[f] != 0)
            {
                Partial->Type = CmResourceTypeDeviceSpecific;
                Partial->u.DeviceSpecificData.DataSize = DataSizes[f];
                memset(Partial + 1, 0xD5, DataSizes[f]);
            }
            else
            {
                Partial->Type = CmResourceTypePort;
                Partial->u.Port.Start.QuadPart = 0x3f8;
                Partial->u.Port.Length = 8;
            }
            Cursor += sizeof(*Partial);
            Partial++;
        }
        if (DataSizes[f] != 0)
            Cursor += DataSizes[f];
    }
    return (ULONG)(Cursor - Buf);
}

int
main(void)
{
    static const ULONG Zero = 0;
    UCHAR Buffer[4096];

    /* LiberNT never defines NT_PROCESSOR_GROUPS, so the kernel compiles the
       no-groups union layout everywhere; verify the harness replicates it */
    if (sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) != 24)
    {
        printf("FAIL harness layout: sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)=%zu != 24\n",
               sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));
        return 2;
    }
    if (FIELD_OFFSET(CM_FULL_RESOURCE_DESCRIPTOR, PartialResourceList.PartialDescriptors) != 16 ||
        FIELD_OFFSET(CM_RESOURCE_LIST, List) != 4)
    {
        printf("FAIL harness layout: header offsets\n");
        return 2;
    }

    /* Scenario A: one full descriptor, two partials, DeviceSpecific last with 24 appended bytes */
    {
        ULONG Counts[1] = { 2 };
        ULONG Sizes[1] = { 24 };
        ULONG TrueSize, Reported;

        memset(Buffer, 0, sizeof(Buffer));
        TrueSize = TrueListEnd(Buffer, 1, Counts, Sizes);
        ((CM_RESOURCE_LIST *)Buffer)->Count = 1;
        Reported = PnpDetermineResourceListSize((CM_RESOURCE_LIST *)Buffer);
        printf("A: true=%lu reported=%lu\n", (unsigned long)TrueSize, (unsigned long)Reported);
        CHECK(Reported == TrueSize);

        /* registry-write witness: ZwSetValueKey stores exactly Reported bytes */
        {
            UCHAR Copy[4096];
            CM_PARTIAL_RESOURCE_DESCRIPTOR *Last;
            UCHAR *AppendedSrc, *AppendedDst;

            memset(Copy, 0, sizeof(Copy));
            memcpy(Copy, Buffer, Reported);
            Last = &((CM_RESOURCE_LIST *)Copy)->List[0].PartialResourceList.PartialDescriptors[1];
            AppendedSrc = (UCHAR *)(&((CM_RESOURCE_LIST *)Buffer)->List[0].PartialResourceList.PartialDescriptors[1] + 1);
            AppendedDst = (UCHAR *)(Last + 1);
            CHECK(memcmp(AppendedDst, AppendedSrc, 24) == 0);
        }
    }

    /* Scenario B: one full descriptor, three fixed-size partials, no device data (normal path must not regress) */
    {
        ULONG Counts[1] = { 3 };
        ULONG TrueSize, Reported;

        memset(Buffer, 0, sizeof(Buffer));
        TrueSize = TrueListEnd(Buffer, 1, Counts, &Zero);
        ((CM_RESOURCE_LIST *)Buffer)->Count = 1;
        Reported = PnpDetermineResourceListSize((CM_RESOURCE_LIST *)Buffer);
        printf("B: true=%lu reported=%lu\n", (unsigned long)TrueSize, (unsigned long)Reported);
        CHECK(Reported == TrueSize);
    }

    /* Scenario C: two full descriptors; first ends with DeviceSpecific (16 bytes), second has one partial */
    {
        ULONG Counts[2] = { 2, 1 };
        ULONG Sizes[2] = { 16, 0 };
        ULONG TrueSize, Reported;

        memset(Buffer, 0, sizeof(Buffer));
        TrueSize = TrueListEnd(Buffer, 2, Counts, Sizes);
        ((CM_RESOURCE_LIST *)Buffer)->Count = 2;
        /* the device-specific payload encodes a zero where a misaligned cursor reads Count, keeping the walk deterministic */
        memset(Buffer + FIELD_OFFSET(CM_RESOURCE_LIST, List) + 16 + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR), 0, 16);
        Reported = PnpDetermineResourceListSize((CM_RESOURCE_LIST *)Buffer);
        printf("C: true=%lu reported=%lu\n", (unsigned long)TrueSize, (unsigned long)Reported);
        CHECK(Reported == TrueSize);
    }

    if (Failures == 0)
        printf("PASS: all resource-list size checks\n");
    return Failures != 0;
}
