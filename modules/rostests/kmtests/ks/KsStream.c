/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the stream requests of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

#define STREAM_HEADERS 2
#define STREAM_FRAME 256

typedef struct _STREAM_HEADER
{
    KSSTREAM_HEADER Header;
    ULONGLONG Extension;
} STREAM_HEADER, *PSTREAM_HEADER;

static STREAM_HEADER Headers[STREAM_HEADERS];
static PUCHAR Frames;

static ULONG ProbeFlags;
static ULONG ProbeHeaderSize;

static
VOID
FillHeaders(
    _In_ ULONG DataUsed)
{
    ULONG i;

    RtlZeroMemory(Headers, sizeof(Headers));
    for (i = 0; i < STREAM_HEADERS; i++)
    {
        Headers[i].Header.Size = sizeof(Headers[i]);
        Headers[i].Header.Data = Frames + i * STREAM_FRAME;
        Headers[i].Header.FrameExtent = STREAM_FRAME;
        Headers[i].Header.DataUsed = DataUsed;
        Headers[i].Extension = 0xE0 + i;
    }
}

static
NTSTATUS
Probe(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_ ULONG HeaderSize,
    _In_ ULONG DataUsed)
{
    ULONG Information;

    FillHeaders(ControlCode == IOCTL_KS_WRITE_STREAM ? 100 : 0);
    Headers[0].Header.DataUsed = DataUsed;
    ProbeFlags = Flags;
    ProbeHeaderSize = HeaderSize;
    return KstDeviceCall(Handler, ControlCode, Headers, Length, &Information);
}

static
BOOLEAN
StreamBegin(VOID)
{
    Frames = ExAllocatePoolWithTag(NonPagedPoolNx, STREAM_HEADERS * STREAM_FRAME, 'tsKK');
    if (Frames == NULL)
        return FALSE;
    if (KstStartDevice())
        return TRUE;
    ExFreePoolWithTag(Frames, 'tsKK');
    return FALSE;
}

static
VOID
StreamEnd(VOID)
{
    KstStopDevice();
    ExFreePoolWithTag(Frames, 'tsKK');
}

static
NTSTATUS
WriteHandler(
    _In_ PIRP Irp)
{
    PSTREAM_HEADER Captured;
    NTSTATUS Status;
    PMDL Mdl;

    Status = KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
    Captured = Irp->AssociatedIrp.SystemBuffer;
    ok_eq_pointer(Captured, Headers);
    Mdl = Irp->MdlAddress;
    ok(Mdl != NULL && Mdl->Next != NULL && Mdl->Next->Next == NULL, "Not one MDL for each header\n");
    if (NT_SUCCESS(Status) && Captured != NULL && Mdl != NULL && Mdl->Next != NULL)
    {
        ok_eq_size(RtlCompareMemory(Captured, Headers, sizeof(Headers)), sizeof(Headers));
        ok_eq_ulong(MmGetMdlByteCount(Mdl), (ULONG)STREAM_FRAME);
        ok_eq_pointer(MmGetMdlVirtualAddress(Mdl->Next), Frames + STREAM_FRAME);
        ok((Mdl->MdlFlags & MDL_PAGES_LOCKED) != 0, "Not locked\n");
        ok((Mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL)) != 0, "Not mapped\n");
    }
    return Status;
}

/* A write locks whole frames, and the headers stay where the other driver has them */
START_TEST(KsProbeWrite)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(WriteHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE | KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK | KSPROBE_SYSTEMADDRESS,
                    sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    StreamEnd();
}

static
NTSTATUS
AgainHandler(
    _In_ PIRP Irp)
{
    PVOID Captured;
    NTSTATUS Status;
    PMDL Mdl;

    Status = KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured = Irp->AssociatedIrp.SystemBuffer;
    Mdl = Irp->MdlAddress;
    Status = KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
    ok_eq_pointer(Irp->AssociatedIrp.SystemBuffer, Captured);
    ok_eq_pointer(Irp->MdlAddress, Mdl);
    return Status;
}

/* Probing again keeps what is there */
START_TEST(KsProbeAgain)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(AgainHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE | KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK,
                    sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    StreamEnd();
}

static
NTSTATUS
ExtraHandler(
    _In_ PIRP Irp)
{
    PSTREAM_HEADER Captured;
    PVOID Extra = NULL;
    NTSTATUS Status;

    Status = KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KsAllocateExtraData(Irp, 16, &Extra);
    if (Extra != NULL)
    {
        Captured = Extra;
        ok_eq_ulong(Captured->Header.Size, (ULONG)sizeof(STREAM_HEADER));
        ok_eq_hex((ULONG)Captured->Extension, 0xE0UL);
        Captured = (PSTREAM_HEADER)((PUCHAR)Extra + sizeof(STREAM_HEADER) + 16);
        ok_eq_hex((ULONG)Captured->Extension, 0xE1UL);
        ExFreePool(Extra);
    }
    return Status;
}

START_TEST(KsProbeExtra)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(ExtraHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE, sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    StreamEnd();
}

static
NTSTATUS
WholeHandler(
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    Status = KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
    ok(Irp->MdlAddress != NULL, "No MDL\n");
    if (Irp->MdlAddress != NULL)
    {
        ok_eq_ulong(MmGetMdlByteCount(Irp->MdlAddress), (ULONG)STREAM_FRAME);
        ok_eq_int((Irp->MdlAddress->MdlFlags & MDL_PAGES_LOCKED) != 0, (ProbeFlags & KSPROBE_PROBEANDLOCK) != 0);
    }
    ok_eq_hex(Irp->Flags & (IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER | IRP_INPUT_OPERATION), 0UL);
    return Status;
}

START_TEST(KsProbeRead)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(WholeHandler, IOCTL_KS_READ_STREAM, sizeof(Headers), KSSTREAM_READ | KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK, sizeof(STREAM_HEADER), 0),
              STATUS_SUCCESS);
    StreamEnd();
}

START_TEST(KsProbeModify)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(WholeHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSPROBE_STREAMWRITEMODIFY | KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK,
                    sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    StreamEnd();
}

static
NTSTATUS
StatusHandler(
    _In_ PIRP Irp)
{
    return KsProbeStreamIrp(Irp, ProbeFlags, ProbeHeaderSize);
}

START_TEST(KsProbeSizes)
{
    if (!StreamBegin())
        return;
    /* The class driver believes what another driver says about its headers */
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE, 0, 100), STATUS_SUCCESS);
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE, sizeof(KSSTREAM_HEADER), 100), STATUS_SUCCESS);
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers) - 8, KSSTREAM_WRITE, sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_WRITE_STREAM, sizeof(Headers), KSSTREAM_WRITE, sizeof(STREAM_HEADER), STREAM_FRAME + 1), STATUS_SUCCESS);
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_READ_STREAM, sizeof(Headers), KSSTREAM_READ, sizeof(STREAM_HEADER), 8), STATUS_SUCCESS);
    StreamEnd();
}

START_TEST(KsProbeNothing)
{
    if (!StreamBegin())
        return;
    ok_eq_hex(Probe(StatusHandler, IOCTL_KS_WRITE_STREAM, 0, KSSTREAM_WRITE, sizeof(STREAM_HEADER), 100), STATUS_SUCCESS);
    StreamEnd();
}
