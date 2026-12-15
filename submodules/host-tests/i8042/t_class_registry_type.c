/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The keyboard and mouse class drivers refuse registry settings of another type
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The stand-in RtlQueryRegistryValues follows the rules that the Microsoft Learn page
 * "RtlQueryRegistryValues function (wdm.h)" gives for RTL_QUERY_REGISTRY_DIRECT and
 * RTL_QUERY_REGISTRY_TYPECHECK.
 */

#ifdef CLASS_MOUSE
#include "drivers/input/mouclass/mouclass.c"
#define QUEUE_SIZE L"MouseDataQueueSize"
#define DEVICE_BASE_NAME L"PointerDeviceBaseName"
#define BASE_NAME L"PointerClass"
#else
#include "drivers/input/kbdclass/kbdclass.c"
#define QUEUE_SIZE L"KeyboardDataQueueSize"
#define DEVICE_BASE_NAME L"KeyboardDeviceBaseName"
#define BASE_NAME L"KeyboardClass"
#endif
#include <hostrt.h>

static PCWSTR StoredName;
static ULONG StoredType, StoredLength;
static UCHAR StoredData[16];

static NTSTATUS Store(PRTL_QUERY_REGISTRY_TABLE Entry, ULONG Type, const void *Data, ULONG Length)
{
    if (Type == REG_SZ)
    {
        PUNICODE_STRING String = Entry->EntryContext;
        if (!Length)
            Length = (ULONG)((wcslen(Data) + 1) * sizeof(WCHAR));
        if (!String->Buffer)
        {
            String->Buffer = malloc(Length);
            String->MaximumLength = (USHORT)Length;
        }
        else if (Length > String->MaximumLength)
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        memcpy(String->Buffer, Data, Length);
        String->Length = (USHORT)(Length - sizeof(WCHAR));
        return STATUS_SUCCESS;
    }
    memcpy(Entry->EntryContext, Data, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    NTSTATUS Status;

    for (; Table->QueryRoutine || Table->Name; Table++)
    {
        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT))
            continue;
        if (wcscmp(Table->Name, StoredName))
            Status = Store(Table, Table->DefaultType & 0xff, Table->DefaultData, Table->DefaultLength);
        else if ((Table->Flags & RTL_QUERY_REGISTRY_TYPECHECK) &&
                 (Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) != StoredType)
            return STATUS_OBJECT_TYPE_MISMATCH;
        else
            Status = Store(Table, StoredType, StoredData, StoredLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

static BOOLEAN Named(PUNICODE_STRING String, PCWSTR Expected)
{
    return String->Buffer && String->Length == wcslen(Expected) * sizeof(WCHAR) &&
           !memcmp(String->Buffer, Expected, String->Length);
}

static void Read(PCWSTR Name, ULONG Type, const void *Data, ULONG Length, const char *Overran, const char *Lost)
{
    static WCHAR Path[] = L"S";
    UNICODE_STRING RegistryPath = { 2, 4, Path };
    /* The driver extension is zeroed before it is read, so the bytes around it are zero */
    struct { UCHAR Before[32]; CLASS_DRIVER_EXTENSION Extension; UCHAR After[32]; } Slot;
    UCHAR Guard[32];
    NTSTATUS Status;

    memset(&Slot, 0, sizeof(Slot));
    memset(Guard, 0, sizeof(Guard));
    StoredName = Name;
    StoredType = Type;
    StoredLength = Length;
    memcpy(StoredData, Data, Length);
    Status = ReadRegistryEntries(&RegistryPath, &Slot.Extension);
    HOST_CHECK_MSG(!memcmp(Slot.Before, Guard, sizeof(Guard)) && !memcmp(Slot.After, Guard, sizeof(Guard)) &&
                   Slot.Extension.MainClassDeviceObject == NULL, "%s", Overran);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Slot.Extension.ConnectMultiplePorts == 0 &&
                   Slot.Extension.DataQueueSize == 0x64 && Named(&Slot.Extension.DeviceBaseName, BASE_NAME), "%s", Lost);
}

int main(void)
{
    static const WCHAR One[] = L"1";
    static const ULONG Number = 0x00410041;

    Read(QUEUE_SIZE, REG_SZ, One, sizeof(One),
         "a string data queue size was written outside the driver extension",
         "a string data queue size left the class driver without its defaults");
    Read(DEVICE_BASE_NAME, REG_DWORD, &Number, sizeof(Number),
         "a number device base name was written outside the driver extension",
         "a number device base name left the class driver without its defaults");
    return HOST_CHECK_DONE();
}
