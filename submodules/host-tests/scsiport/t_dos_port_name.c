/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DOS name of a SCSI port has room for every port number
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>

static int Overruns;

int CheckedSwprintf(wchar_t *Buffer, size_t Size, const wchar_t *Format, ...);

/* Each formatted name is checked against the size of the array it is written to */
#define _swprintf(Buffer, ...) CheckedSwprintf(Buffer, __builtin_object_size(Buffer, 1), __VA_ARGS__)
#include "drivers/storage/port/scsiport/fdo.c"
#undef _swprintf
#include <hostrt.h>

static WCHAR Linked[64], Deleted[64];

int CheckedSwprintf(wchar_t *Buffer, size_t Size, const wchar_t *Format, ...)
{
    WCHAR Text[64];
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Text, RTL_NUMBER_OF(Text) - 1, Format, Arguments);
    va_end(Arguments);
    Text[Length] = 0;
    if ((Length + 1) * sizeof(WCHAR) > Size)
    {
        Overruns++;
        Length = Size / sizeof(WCHAR) - 1;
        Text[Length] = 0;
    }
    memcpy(Buffer, Text, (Length + 1) * sizeof(WCHAR));
    return Length;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    wcscpy(Linked, SymbolicLinkName->Buffer);
    return STATUS_OBJECT_NAME_COLLISION;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    wcscpy(Deleted, SymbolicLinkName->Buffer);
    return STATUS_SUCCESS;
}

VOID NTAPI IoStartTimer(PDEVICE_OBJECT DeviceObject)
{
}

VOID NTAPI IoStopTimer(PDEVICE_OBJECT DeviceObject)
{
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
}

static VOID Check(ULONG PortNumber, PCWSTR Name)
{
    static DEVICE_OBJECT DeviceObject;
    static SCSI_PORT_DEVICE_EXTENSION Extension;

    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Common.DeviceObject = &DeviceObject;
    Extension.PortNumber = PortNumber;
    KeInitializeSpinLock(&Extension.SpinLock);
    KeInitializeTimer(&Extension.MiniportTimer);
    Overruns = 0;
    FdoStartAdapter(&Extension);
    HOST_CHECK_MSG(!Overruns && !wcscmp(Linked, Name), "the link of port %u was formatted past its buffer", PortNumber);
    Overruns = 0;
    FdoRemoveAdapter(&Extension);
    HOST_CHECK_MSG(!Overruns && !wcscmp(Deleted, Name), "the deleted link of port %u was formatted past its buffer",
                   PortNumber);
}

int main(void)
{
    Check(0, L"\\??\\Scsi0:");
    Check(99, L"\\??\\Scsi99:");
    Check(100, L"\\??\\Scsi100:");
    Check(0xFFFFFFFF, L"\\??\\Scsi4294967295:");
    return HOST_CHECK_DONE();
}
