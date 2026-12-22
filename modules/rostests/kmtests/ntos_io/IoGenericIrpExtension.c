/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Generic IRP extension behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef USHORT (NTAPI *PSIZEOF_GENERIC)(VOID);
typedef NTSTATUS (NTAPI *PGET_GENERIC)(PIRP, PUCHAR, USHORT);
typedef NTSTATUS (NTAPI *PSET_GENERIC)(PIRP, PUCHAR, USHORT, BOOLEAN);

static PVOID Routine(PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

START_TEST(IoGenericIrpExtension)
{
    static const GUID ActivityId = { 0x1d2c3b4a, 0x5f6e, 0x7a8b, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    PSIZEOF_GENERIC SizeOf = Routine(L"IoSizeofGenericIrpExtension");
    PGET_GENERIC Get = Routine(L"IoGetGenericIrpExtension");
    PSET_GENERIC Set = Routine(L"IoSetGenericIrpExtension");
    UCHAR Data[] = { 0x11, 0x22, 0x33, 0x44, 0x55 }, Data2[] = { 0xa1, 0xa2, 0xa3, 0xa4 }, Out[5];
    GUID Guid;
    PIRP Irp;

    if (!SizeOf || !Get || !Set)
    {
        skip(FALSE, "generic IRP extension exports missing\n");
        return;
    }
    ok_eq_uint(SizeOf(), 4);

    Irp = IoAllocateIrp(1, FALSE);
    ok(Irp != NULL, "no IRP\n");
    if (!Irp)
        return;
    RtlFillMemory(Out, sizeof(Out), 0xcc);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_NOT_FOUND);
    ok_eq_uint(Out[0], 0xcc);
    ok_eq_hex(Get(Irp, Out, 5), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Set(Irp, Data, 5, FALSE), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Get(Irp, Out, 0), STATUS_NOT_FOUND);
    ok_eq_hex(Set(Irp, Data, 4, FALSE), STATUS_SUCCESS);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_SUCCESS);
    ok(RtlEqualMemory(Out, Data, 4), "value %02x %02x %02x %02x\n", Out[0], Out[1], Out[2], Out[3]);
    ok_eq_uint(Out[4], 0xcc);
    ok_eq_hex(Get(Irp, Out, 5), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Set(Irp, Data2, 4, FALSE), STATUS_ALREADY_COMMITTED);
    RtlFillMemory(Out, sizeof(Out), 0xcc);
    ok_eq_hex(Get(Irp, Out, 2), STATUS_SUCCESS);
    ok(Out[0] == 0x11 && Out[1] == 0x22 && Out[2] == 0xcc, "partial %02x %02x %02x\n", Out[0], Out[1], Out[2]);
    ok_eq_hex(Set(Irp, Data2, 2, TRUE), STATUS_SUCCESS);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_SUCCESS);
    ok(Out[0] == 0xa1 && Out[1] == 0xa2 && Out[2] == 0x33 && Out[3] == 0x44, "after short overwrite %02x %02x %02x %02x\n",
       Out[0], Out[1], Out[2], Out[3]);
    ok_eq_hex(Set(Irp, Data2, 0, TRUE), STATUS_SUCCESS);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_SUCCESS);
    ok(Out[0] == 0xa1 && Out[3] == 0x44, "after empty overwrite %02x %02x\n", Out[0], Out[3]);
    ok_eq_hex(IoSetActivityIdIrp(Irp, &ActivityId), STATUS_SUCCESS);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_SUCCESS);
    ok(Out[0] == 0xa1 && Out[3] == 0x44, "after activity id %02x %02x\n", Out[0], Out[3]);
    ok_eq_hex(IoGetActivityIdIrp(Irp, &Guid), STATUS_SUCCESS);
    ok(IsEqualGUID(&Guid, &ActivityId), "activity id lost\n");
    IoFreeIrp(Irp);

    Irp = IoAllocateIrp(1, FALSE);
    ok(Irp != NULL, "no IRP\n");
    if (!Irp)
        return;
    ok_eq_hex(IoSetActivityIdIrp(Irp, &ActivityId), STATUS_SUCCESS);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_NOT_FOUND);
    ok_eq_hex(Set(Irp, Data, 3, FALSE), STATUS_SUCCESS);
    RtlFillMemory(Out, sizeof(Out), 0xcc);
    ok_eq_hex(Get(Irp, Out, 4), STATUS_SUCCESS);
    ok(Out[0] == 0x11 && Out[1] == 0x22 && Out[2] == 0x33, "with extension %02x %02x %02x %02x\n", Out[0], Out[1],
       Out[2], Out[3]);
    trace("fourth byte after a three byte set: %02x\n", Out[3]);
    ok_eq_hex(IoGetActivityIdIrp(Irp, &Guid), STATUS_SUCCESS);
    ok(IsEqualGUID(&Guid, &ActivityId), "activity id lost\n");
    IoFreeIrp(Irp);
}
