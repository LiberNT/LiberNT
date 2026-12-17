/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the software bus of the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"
#include <swenum.h>

static const GUID BusClass = { 0x4747b320, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };
static const GUID TestDeviceId = { 0x6f1d2c3c, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID TestInterfaceId = { 0x6f1d2c3d, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };

/* How many enabled links an interface class has; the first one is opened on request */
static
ULONG
CountLinks(
    _In_ const GUID *Class,
    _Outptr_opt_result_maybenull_ PFILE_OBJECT *File)
{
    PDEVICE_OBJECT Device;
    UNICODE_STRING Name;
    PWSTR Links = NULL, Link;
    ULONG Count = 0;
    NTSTATUS Status;

    if (File != NULL)
        *File = NULL;
    Status = IoGetDeviceInterfaces(Class, NULL, 0, &Links);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return MAXULONG;
    for (Link = Links; *Link != UNICODE_NULL; Link += wcslen(Link) + 1)
        Count++;
    if (File != NULL && Count != 0)
    {
        RtlInitUnicodeString(&Name, Links);
        ok_eq_hex(IoGetDeviceObjectPointer(&Name, FILE_READ_DATA, File, &Device), STATUS_SUCCESS);
    }
    ExFreePool(Links);
    return Count;
}

static
NTSTATUS
AskBus(
    _In_ PFILE_OBJECT Bus,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG Returned)
{
    *Returned = 0;
    return KsSynchronousIoControlDevice(Bus, KernelMode, ControlCode, Input, InputLength, Output, OutputLength, Returned);
}

START_TEST(KsBus)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + sizeof(L"one")];
    PSWENUM_INSTALL_INTERFACE Install = (PSWENUM_INSTALL_INTERFACE)Buffer;
    PFILE_OBJECT Bus;
    WCHAR Name[16];
    ULONG Returned;

    if (skip(CountLinks(&BusClass, &Bus) == 1 && Bus != NULL, "There is no software bus\n"))
        return;
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, NULL, 0, &Returned), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Returned, (ULONG)sizeof(L"SW"));
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, Name, sizeof(WCHAR), &Returned), STATUS_BUFFER_TOO_SMALL);
    RtlZeroMemory(Name, sizeof(Name));
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, Name, sizeof(Name), &Returned), STATUS_SUCCESS);
    ok_eq_wstr(Name, L"SW");
    ok_eq_ulong(Returned, (ULONG)sizeof(L"SW"));
    ok_eq_hex(AskBus(Bus, IOCTL_KS_PROPERTY, NULL, 0, NULL, 0, &Returned), STATUS_INVALID_DEVICE_REQUEST);

    /* An installed interface is there for everybody at once, and gone after it was removed */
    Install->DeviceId = TestDeviceId;
    Install->InterfaceId = TestInterfaceId;
    RtlCopyMemory(Install->ReferenceString, L"one", sizeof(L"one"));
    ok_eq_ulong(CountLinks(&TestInterfaceId, NULL), 0UL);
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(GUID), NULL, 0, &Returned), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(CountLinks(&TestInterfaceId, NULL), 0UL);
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), STATUS_SUCCESS);
    ok_eq_ulong(CountLinks(&TestInterfaceId, NULL), 1UL);
    trace("An interface that is installed twice: 0x%lx\n", AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned));
    ok_eq_hex(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), STATUS_SUCCESS);
    ok_eq_ulong(CountLinks(&TestInterfaceId, NULL), 0UL);
    trace("An interface that is removed twice: 0x%lx\n", AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned));
    ObDereferenceObject(Bus);
}
