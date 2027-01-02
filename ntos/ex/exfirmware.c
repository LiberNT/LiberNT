/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the firmware holds: its variables, its tables, its entries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <initguid.h>
#include <libernt/drivers/acpi/acpi.h>
#include <libernt/drivers/acpi/acpisystem.h>
#include <prminterface.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

FIRMWARE_TYPE ExpFirmwareType = FirmwareTypeUnknown;

/* PRIVATE DATA ***************************************************************/

#define EXP_FIRMWARE_TAG 'mriF'

/* The longest name a firmware variable may be given */
#define EXP_FIRMWARE_NAME_MAXIMUM 1024

/* The longest description table and the most tables taken from the ACPI driver */
#define EXP_ACPI_TABLE_MAXIMUM (16 * 1024 * 1024)
#define EXP_ACPI_TABLE_COUNT_MAXIMUM 4096

/* The vendor the entries that say what may be started belong to */
static const GUID ExpGlobalVariableGuid =
    { 0x8BE4DF61, 0x93CA, 0x11D2,
      { 0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C } };

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * The firmware wants a name as a plain run of characters ending in a zero,
 * which a counted string is not, so one is made.
 */
static
NTSTATUS
ExpCopyVariableName(
    _Out_ PWSTR *Name,
    _In_ PUNICODE_STRING Source)
{
    PWSTR Buffer;

    *Name = NULL;

    if ((Source->Length == 0) || (Source->Buffer == NULL) ||
        (Source->Length > EXP_FIRMWARE_NAME_MAXIMUM))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Buffer = ExAllocatePoolZero(PagedPool,
                                Source->Length + sizeof(WCHAR),
                                EXP_FIRMWARE_TAG);
    if (Buffer == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(Buffer, Source->Buffer, Source->Length);
    Buffer[Source->Length / sizeof(WCHAR)] = UNICODE_NULL;

    *Name = Buffer;

    return STATUS_SUCCESS;
}

/*
 * Reads one of the entries that say what the firmware may start. The entries
 * are numbered variables of the firmware's own vendor, so an entry's number
 * becomes the name it is read under.
 */
static
NTSTATUS
ExpReadBootVariable(
    _In_ PCWSTR Format,
    _In_ ULONG Id,
    _Out_writes_bytes_opt_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    WCHAR Name[16];
    ULONG Index = 0;
    ULONG Digit;

    while ((Format[Index] != UNICODE_NULL) &&
           (Index < RTL_NUMBER_OF(Name) - 5))
    {
        Name[Index] = Format[Index];
        Index++;
    }

    /* The number is four hexadecimal digits, most significant first. */
    for (Digit = 4; Digit > 0; Digit--)
    {
        ULONG Nibble = (Id >> ((Digit - 1) * 4)) & 0xF;

        Name[Index++] = (WCHAR)((Nibble < 10) ? (L'0' + Nibble) :
                                                (L'A' + Nibble - 10));
    }

    Name[Index] = UNICODE_NULL;

    return HalGetEnvironmentVariableEx(Name,
                                       &ExpGlobalVariableGuid,
                                       Buffer,
                                       Length,
                                       NULL);
}

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializeSecureBoot(VOID)
{
    WCHAR Name[] = L"SecureBoot";
    UCHAR SecureBoot = 0;
    ULONG Length = sizeof(SecureBoot);
    NTSTATUS Status;

    if (ExpFirmwareType != FirmwareTypeUefi)
    {
        return;
    }

    Status = HalGetEnvironmentVariableEx(Name,
                                         &ExpGlobalVariableGuid,
                                         &SecureBoot,
                                         &Length,
                                         NULL);
    if (NT_SUCCESS(Status) && (Length == sizeof(SecureBoot)) && (SecureBoot == 1))
    {
        MmWriteableSharedUserData->DbgSecureBootEnabled = 1;
    }
}

/* PUBLIC FUNCTIONS ***********************************************************/

FIRMWARE_TYPE
NTAPI
ExGetFirmwareType(VOID)
{
    return ExpFirmwareType;
}

/*
 * Reads a variable the firmware keeps for itself across restarts. Only a
 * machine whose firmware offers such variables has any to read, which on this
 * kernel means a machine started through EFI.
 */
NTSTATUS
NTAPI
ExGetFirmwareEnvironmentVariable(
    _In_ PUNICODE_STRING VariableName,
    _In_ LPGUID VendorGuid,
    _Out_writes_bytes_opt_(*ValueLength) PVOID Value,
    _Inout_ PULONG ValueLength,
    _Out_opt_ PULONG Attributes)
{
    PWSTR Name;
    NTSTATUS Status;

    PAGED_CODE();

    /* Only a machine started through EFI keeps variables of this kind. */
    if (ExpFirmwareType != FirmwareTypeUefi)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    Status = ExpCopyVariableName(&Name, VariableName);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = HalGetEnvironmentVariableEx(Name,
                                         VendorGuid,
                                         Value,
                                         ValueLength,
                                         Attributes);

    ExFreePoolWithTag(Name, EXP_FIRMWARE_TAG);

    return Status;
}

NTSTATUS
NTAPI
ExSetFirmwareEnvironmentVariable(
    _In_ PUNICODE_STRING VariableName,
    _In_ LPGUID VendorGuid,
    _In_reads_bytes_opt_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _In_ ULONG Attributes)
{
    PWSTR Name;
    NTSTATUS Status;

    PAGED_CODE();

    if (ExpFirmwareType != FirmwareTypeUefi)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (ValueLength > EXP_FIRMWARE_VALUE_MAXIMUM)
    {
        return STATUS_INVALID_PARAMETER_4;
    }

    Status = ExpCopyVariableName(&Name, VariableName);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = HalSetEnvironmentVariableEx(Name,
                                         VendorGuid,
                                         Value,
                                         ValueLength,
                                         Attributes);

    ExFreePoolWithTag(Name, EXP_FIRMWARE_TAG);

    return Status;
}

/* The ACPI driver keeps the description tables and lends them out through its system interface */
static
NTSTATUS
ExpCallAcpiTableInterface(
    _In_ ULONG IoControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG Information)
{
    PZZWSTR Interfaces = NULL;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    *Information = 0;

    Status = IoGetDeviceInterfaces(&GUID_ACPI_SYSTEM_INTERFACE, NULL, 0, &Interfaces);
    if (!NT_SUCCESS(Status)) return Status;

    if (Interfaces[0] == UNICODE_NULL)
    {
        ExFreePool(Interfaces);
        return STATUS_NOT_FOUND;
    }

    RtlInitUnicodeString(&Name, Interfaces);
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA, &FileObject, &DeviceObject);
    ExFreePool(Interfaces);
    if (!NT_SUCCESS(Status)) return Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode,
                                        DeviceObject,
                                        Input,
                                        InputLength,
                                        Output,
                                        OutputLength,
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    *Information = (ULONG)IoStatus.Information;
    ObDereferenceObject(FileObject);
    return Status;
}

/* The identifier is the table's signature as it lies in memory, and the first of several with it is the one handed back */
static
NTSTATUS
ExpGetAcpiTable(
    _In_ ULONG TableId,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnLength)
{
    ACPI_GET_SYSTEM_TABLE_INPUT Input;
    DESCRIPTION_HEADER Header;
    PVOID Table;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *ReturnLength = 0;

    RtlCopyMemory(Input.Signature, &TableId, sizeof(Input.Signature));
    Input.Instance = 1;

    Status = ExpCallAcpiTableInterface(IOCTL_ACPI_GET_SYSTEM_TABLE,
                                       &Input,
                                       sizeof(Input),
                                       &Header,
                                       sizeof(Header),
                                       &Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW) return Status;

    if (Length < sizeof(Header) ||
        Header.Length < sizeof(Header) ||
        Header.Length > EXP_ACPI_TABLE_MAXIMUM)
    {
        return STATUS_ACPI_INVALID_DATA;
    }

    *ReturnLength = Header.Length;
    if (Buffer == NULL || BufferLength < Header.Length) return STATUS_BUFFER_TOO_SMALL;

    Table = ExAllocatePoolWithTag(PagedPool, Header.Length, EXP_FIRMWARE_TAG);
    if (Table == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = ExpCallAcpiTableInterface(IOCTL_ACPI_GET_SYSTEM_TABLE,
                                       &Input,
                                       sizeof(Input),
                                       Table,
                                       Header.Length,
                                       &Length);
    if (NT_SUCCESS(Status) && Length != Header.Length) Status = STATUS_ACPI_INVALID_DATA;
    if (NT_SUCCESS(Status)) RtlCopyMemory(Buffer, Table, Length);

    ExFreePoolWithTag(Table, EXP_FIRMWARE_TAG);
    return Status;
}

/* Enumerate the root's entries, including repeated signatures. */
NTSTATUS
NTAPI
ExpEnumerateAcpiTables(
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnLength)
{
    PACPI_ENUM_SYSTEM_TABLES_ENTRY Entries;
    ULONG Capacity = 32;
    ULONG Length = 0;
    ULONG Count;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    *ReturnLength = 0;

    for (;;)
    {
        Entries = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(*Entries), EXP_FIRMWARE_TAG);
        if (Entries == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        Status = ExpCallAcpiTableInterface(IOCTL_ACPI_ENUM_SYSTEM_TABLES,
                                           NULL,
                                           0,
                                           Entries,
                                           Capacity * sizeof(*Entries),
                                           &Length);
        if (Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL) break;

        ExFreePoolWithTag(Entries, EXP_FIRMWARE_TAG);
        if (Capacity >= EXP_ACPI_TABLE_COUNT_MAXIMUM) return STATUS_ACPI_INVALID_DATA;
        Capacity *= 2;
    }

    if (NT_SUCCESS(Status) && (Length > Capacity * sizeof(*Entries) || Length % sizeof(*Entries)))
        Status = STATUS_ACPI_INVALID_DATA;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Entries, EXP_FIRMWARE_TAG);
        return Status;
    }

    Count = 0;
    for (Index = 0; Index < Length / sizeof(*Entries); ++Index)
    {
        ULONG Signature;

        RtlCopyMemory(&Signature, Entries[Index].Signature, sizeof(Signature));
        if (Signature == RSDT_SIGNATURE || Signature == XSDT_SIGNATURE || Signature == DSDT_SIGNATURE)
            continue;
        ASSERT(Count <= Index);
        Entries[Count++] = Entries[Index];
    }
    ASSERT(Count <= Capacity);
    *ReturnLength = Count * sizeof(ULONG);

    if (Buffer == NULL || BufferLength < *ReturnLength)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        for (Index = 0; Index < Count; Index++)
            RtlCopyMemory((PULONG)Buffer + Index, Entries[Index].Signature, sizeof(ULONG));
    }

    ExFreePoolWithTag(Entries, EXP_FIRMWARE_TAG);
    return Status;
}

/*
 * Hands back one of the tables the firmware published, by the signature of
 * whoever provides it and the identifier of the table within that provider.
 */
NTSTATUS
NTAPI
ExGetSystemFirmwareTable(
    _In_ ULONG FirmwareTableProviderSignature,
    _In_ ULONG FirmwareTableID,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID FirmwareTableBuffer,
    _In_ ULONG BufferLength,
    _Out_opt_ PULONG ReturnLength)
{
    ULONG Length = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (FirmwareTableProviderSignature == SIG_ACPI)
    {
        Status = ExpGetAcpiTable(FirmwareTableID, FirmwareTableBuffer, BufferLength, &Length);
        if (ReturnLength != NULL) *ReturnLength = Length;
        return Status;
    }

    if (FirmwareTableProviderSignature != SIG_RSMB)
    {
        /* TODO: the firmware memory provider is not registered */
        return STATUS_NOT_IMPLEMENTED;
    }

    /* The raw provider has the one table, whatever identifier names it */
    UNREFERENCED_PARAMETER(FirmwareTableID);

    Status = ExpGetRawSMBiosTable(FirmwareTableBuffer, &Length, BufferLength);

    if (ReturnLength != NULL)
    {
        *ReturnLength = Length;
    }

    return Status;
}

/* BOOT AND DRIVER ENTRIES ****************************************************/

/*
 * The entries that say what the firmware may start, and in what order, live in
 * the firmware's own variables. A machine that was not started through EFI has
 * no such variables, so there is nothing for these to read or write and the
 * caller is told so rather than being told it succeeded.
 */

/* The variable that holds the order the entries are tried in */
#define EXP_BOOT_ORDER_NAME L"BootOrder"

/* The variable that holds how long the firmware waits before choosing */
#define EXP_BOOT_TIMEOUT_NAME L"Timeout"

/* The variable that names the entry the firmware started this time */
#define EXP_BOOT_CURRENT_NAME L"BootCurrent"

/* The variable that names the entry the firmware is to start next */
#define EXP_BOOT_NEXT_NAME L"BootNext"

/* The attributes an entry of the firmware's own carries */
#define EXP_FIRMWARE_VARIABLE_ATTRIBUTES 0x00000007

/* The most entries the order may name */
#define EXP_BOOT_ORDER_MAXIMUM 256

/*
 * Which of the options a caller is asking to change. The names are the ones the
 * documented interface uses; no header in this tree declares them.
 */
#define BOOT_OPTIONS_FIELD_TIMEOUT               0x01
#define BOOT_OPTIONS_FIELD_CURRENT_BOOT_ENTRY_ID 0x02
#define BOOT_OPTIONS_FIELD_NEXT_BOOT_ENTRY_ID    0x04
#define BOOT_OPTIONS_FIELD_HEADLESS_REDIRECTION  0x08

static
BOOLEAN
ExpFirmwareHasVariables(VOID)
{
    return ExpFirmwareType == FirmwareTypeUefi;
}

/*
 * Reads the order the entries are tried in, as the numbers of the entries in
 * the order they are to be tried.
 */
static
NTSTATUS
ExpReadBootOrder(
    _Out_writes_to_(Capacity, *Count) PULONG Ids,
    _In_ ULONG Capacity,
    _Out_ PULONG Count)
{
    USHORT Order[EXP_BOOT_ORDER_MAXIMUM];
    ULONG Length = sizeof(Order);
    ULONG Number;
    ULONG Index;
    NTSTATUS Status;

    *Count = 0;

    Status = HalGetEnvironmentVariableEx(EXP_BOOT_ORDER_NAME,
                                         &ExpGlobalVariableGuid,
                                         Order,
                                         &Length,
                                         NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Number = Length / (ULONG)sizeof(USHORT);
    *Count = Number;

    if (Number > Capacity)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    for (Index = 0; Index < Number; Index++)
    {
        Ids[Index] = Order[Index];
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
ExpWriteBootOrder(
    _In_reads_(Count) PULONG Ids,
    _In_ ULONG Count)
{
    USHORT Order[EXP_BOOT_ORDER_MAXIMUM];
    ULONG Index;

    if (Count > RTL_NUMBER_OF(Order))
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    for (Index = 0; Index < Count; Index++)
    {
        if (Ids[Index] > MAXUSHORT)
        {
            return STATUS_INVALID_PARAMETER_1;
        }

        Order[Index] = (USHORT)Ids[Index];
    }

    return HalSetEnvironmentVariableEx(EXP_BOOT_ORDER_NAME,
                                       &ExpGlobalVariableGuid,
                                       Order,
                                       Count * (ULONG)sizeof(USHORT),
                                       EXP_FIRMWARE_VARIABLE_ATTRIBUTES);
}

/*
 * Writes one entry under the number it is to be known by. The caller's record
 * is passed through as it stands, because what an entry holds is the firmware's
 * business and not this kernel's.
 */
static
NTSTATUS
ExpWriteBootVariable(
    _In_ PCWSTR Format,
    _In_ ULONG Id,
    _In_reads_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    WCHAR Name[16];
    ULONG Index = 0;
    ULONG Digit;

    if (Id > MAXUSHORT)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    while ((Format[Index] != UNICODE_NULL) &&
           (Index < RTL_NUMBER_OF(Name) - 5))
    {
        Name[Index] = Format[Index];
        Index++;
    }

    for (Digit = 4; Digit > 0; Digit--)
    {
        ULONG Nibble = (Id >> ((Digit - 1) * 4)) & 0xF;

        Name[Index++] = (WCHAR)((Nibble < 10) ? (L'0' + Nibble) :
                                                (L'A' + Nibble - 10));
    }

    Name[Index] = UNICODE_NULL;

    return HalSetEnvironmentVariableEx(Name,
                                       &ExpGlobalVariableGuid,
                                       Buffer,
                                       Length,
                                       EXP_FIRMWARE_VARIABLE_ATTRIBUTES);
}

/*
 * Lists the entries the order names, one record after another, each starting on
 * a four-byte boundary as the records themselves are built.
 */
static
NTSTATUS
ExpEnumerateEntries(
    _In_ PCWSTR Format,
    _Out_opt_ PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    ULONG Ids[EXP_BOOT_ORDER_MAXIMUM];
    PUCHAR Current = Buffer;
    ULONG Count = 0;
    ULONG Used = 0;
    ULONG Index;
    NTSTATUS Status;

    Status = ExpReadBootOrder(Ids, RTL_NUMBER_OF(Ids), &Count);
    if (!NT_SUCCESS(Status))
    {
        *BufferLength = 0;
        return Status;
    }

    for (Index = 0; Index < Count; Index++)
    {
        ULONG Length = 0;

        /* Asking with no room gives the length the entry needs. */
        ExpReadBootVariable(Format, Ids[Index], NULL, &Length);

        if (Length == 0)
        {
            continue;
        }

        Length = ALIGN_UP_BY(Length, sizeof(ULONG));

        if ((Buffer == NULL) || (Used + Length > *BufferLength))
        {
            Used += Length;
            continue;
        }

        Status = ExpReadBootVariable(Format, Ids[Index], Current, &Length);
        if (!NT_SUCCESS(Status))
        {
            continue;
        }

        Length = ALIGN_UP_BY(Length, sizeof(ULONG));
        Current += Length;
        Used += Length;
    }

    if ((Buffer == NULL) || (Used > *BufferLength))
    {
        *BufferLength = Used;
        return STATUS_BUFFER_TOO_SMALL;
    }

    *BufferLength = Used;

    return STATUS_SUCCESS;
}

C_ASSERT(FIELD_OFFSET(BOOT_ENTRY, Length) == FIELD_OFFSET(FILE_PATH, Length));
C_ASSERT(FIELD_OFFSET(EFI_DRIVER_ENTRY, Length) == FIELD_OFFSET(FILE_PATH, Length));
C_ASSERT(FIELD_OFFSET(BOOT_ENTRY, Id) == FIELD_OFFSET(EFI_DRIVER_ENTRY, Id));
C_ASSERT(FIELD_OFFSET(BOOT_OPTIONS, HeadlessRedirection) + sizeof(WCHAR) <= sizeof(BOOT_OPTIONS));

static EX_PUSH_LOCK ExpFirmwareEntryLock;

static
NTSTATUS
ExpCaptureFirmwareRecord(
    _In_ PVOID Record,
    _In_ ULONG HeaderLength,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Outptr_result_bytebuffer_(*Length) PVOID *Captured,
    _Out_ PULONG Length)
{
    PVOID Copy;
    ULONG Size;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(HeaderLength >= FIELD_OFFSET(FILE_PATH, Length) + sizeof(ULONG));

    *Captured = NULL;
    *Length = 0;

    if (Record == NULL)
    {
        return STATUS_INVALID_PARAMETER_1;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(Record, HeaderLength, sizeof(ULONG));
        }

        Size = ((PFILE_PATH)Record)->Length;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if ((Size < HeaderLength) || (Size > EXP_FIRMWARE_VALUE_MAXIMUM))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Copy = ExAllocatePoolWithTag(PagedPool, Size, EXP_FIRMWARE_TAG);
    if (Copy == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(Record, Size, sizeof(ULONG));
        }

        RtlCopyMemory(Copy, Record, Size);
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Copy, EXP_FIRMWARE_TAG);
        return Status;
    }

    ((PFILE_PATH)Copy)->Length = Size;

    *Captured = Copy;
    *Length = Size;

    return STATUS_SUCCESS;
}

static
NTSTATUS
ExpFindFreeEntryId(
    _In_ PCWSTR Format,
    _Out_ PULONG Id)
{
    ULONG Candidate;
    ULONG Length;
    NTSTATUS Status;

    for (Candidate = 0; Candidate <= MAXUSHORT; Candidate++)
    {
        Length = 0;
        Status = ExpReadBootVariable(Format, Candidate, NULL, &Length);
        if (Status == STATUS_VARIABLE_NOT_FOUND)
        {
            *Id = Candidate;
            return STATUS_SUCCESS;
        }
    }

    return STATUS_INSUFFICIENT_RESOURCES;
}

static
NTSTATUS
ExpAddEntry(
    _In_ PCWSTR Format,
    _In_ PVOID Record,
    _In_ ULONG HeaderLength,
    _Out_opt_ PULONG Id)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID Captured;
    ULONG Length;
    ULONG NewId = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if ((Id != NULL) && (PreviousMode != KernelMode))
    {
        _SEH2_TRY
        {
            ProbeForWriteUlong(Id);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ExpCaptureFirmwareRecord(Record, HeaderLength, PreviousMode, &Captured, &Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&ExpFirmwareEntryLock);

    Status = ExpFindFreeEntryId(Format, &NewId);
    if (NT_SUCCESS(Status))
    {
        Status = ExpWriteBootVariable(Format, NewId, Captured, Length);
    }

    ExReleasePushLockExclusive(&ExpFirmwareEntryLock);
    KeLeaveCriticalRegion();

    ExFreePoolWithTag(Captured, EXP_FIRMWARE_TAG);

    if (NT_SUCCESS(Status) && (Id != NULL))
    {
        _SEH2_TRY
        {
            *Id = NewId;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    return Status;
}

static
NTSTATUS
ExpModifyEntry(
    _In_ PCWSTR Format,
    _In_ PVOID Record,
    _In_ ULONG HeaderLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID Captured;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    Status = ExpCaptureFirmwareRecord(Record, HeaderLength, PreviousMode, &Captured, &Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    ASSERT(HeaderLength >= FIELD_OFFSET(BOOT_ENTRY, Id) + sizeof(ULONG));

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&ExpFirmwareEntryLock);
    Status = ExpWriteBootVariable(Format, ((PBOOT_ENTRY)Captured)->Id, Captured, Length);
    ExReleasePushLockExclusive(&ExpFirmwareEntryLock);
    KeLeaveCriticalRegion();

    ExFreePoolWithTag(Captured, EXP_FIRMWARE_TAG);

    return Status;
}

static
NTSTATUS
ExpEnumerateEntriesForCaller(
    _In_ PCWSTR Format,
    _Out_opt_ PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID Entries = NULL;
    ULONG Capacity;
    ULONG Needed = 0;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    if (BufferLength == NULL)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteUlong(BufferLength);
        }

        Capacity = *BufferLength;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = ExpEnumerateEntries(Format, NULL, &Needed);
    if (Status != STATUS_BUFFER_TOO_SMALL)
    {
        ASSERT(!NT_SUCCESS(Status));
        Length = 0;
        goto Report;
    }

    if ((Buffer == NULL) || (Capacity < Needed))
    {
        Length = Needed;
        goto Report;
    }

    Entries = ExAllocatePoolWithTag(PagedPool, max(Needed, sizeof(ULONG)), EXP_FIRMWARE_TAG);
    if (Entries == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Length = Needed;
    Status = ExpEnumerateEntries(Format, Entries, &Length);

Report:
    _SEH2_TRY
    {
        if (NT_SUCCESS(Status) && (Length != 0))
        {
            ASSERT(Length <= Capacity);

            if (PreviousMode != KernelMode)
            {
                ProbeForWrite(Buffer, Length, sizeof(ULONG));
            }

            RtlCopyMemory(Buffer, Entries, Length);
        }

        *BufferLength = Length;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Entries != NULL)
    {
        ExFreePoolWithTag(Entries, EXP_FIRMWARE_TAG);
    }

    return Status;
}

NTSTATUS
NTAPI
NtAddBootEntry(
    _In_ PBOOT_ENTRY BootEntry,
    _Out_opt_ PULONG Id)
{
    PAGED_CODE();

    return ExpAddEntry(L"Boot", BootEntry, FIELD_OFFSET(BOOT_ENTRY, OsOptions), Id);
}

NTSTATUS
NTAPI
NtDeleteBootEntry(
    _In_ ULONG Id)
{
    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    /* A variable written with nothing in it is a variable deleted. */
    return ExpWriteBootVariable(L"Boot", Id, NULL, 0);
}

NTSTATUS
NTAPI
NtModifyBootEntry(
    _In_ PBOOT_ENTRY BootEntry)
{
    PAGED_CODE();

    return ExpModifyEntry(L"Boot", BootEntry, FIELD_OFFSET(BOOT_ENTRY, OsOptions));
}

NTSTATUS
NTAPI
NtEnumerateBootEntries(
    _Out_writes_bytes_opt_(*BufferLength) PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    return ExpEnumerateEntriesForCaller(L"Boot", Buffer, BufferLength);
}

NTSTATUS
NTAPI
NtQueryBootEntryOrder(
    _Out_writes_opt_(*Count) PULONG Ids,
    _Inout_ PULONG Count)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ULONG Order[EXP_BOOT_ORDER_MAXIMUM];
    ULONG Capacity;
    ULONG Found = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (Count == NULL)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteUlong(Count);
        }

        Capacity = (Ids != NULL) ? *Count : 0;
        Capacity = min(Capacity, (ULONG)RTL_NUMBER_OF(Order));
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = ExpReadBootOrder(Order, Capacity, &Found);

    _SEH2_TRY
    {
        if (NT_SUCCESS(Status) && (Found != 0))
        {
            ASSERT(Found <= Capacity);

            if (PreviousMode != KernelMode)
            {
                ProbeForWrite(Ids, Found * sizeof(ULONG), sizeof(ULONG));
            }

            RtlCopyMemory(Ids, Order, Found * sizeof(ULONG));
        }

        *Count = Found;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtSetBootEntryOrder(
    _In_reads_(Count) PULONG Ids,
    _In_ ULONG Count)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ULONG Order[EXP_BOOT_ORDER_MAXIMUM];

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (Ids == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Count > RTL_NUMBER_OF(Order))
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(Ids, Count * sizeof(ULONG), sizeof(ULONG));
        }

        RtlCopyMemory(Order, Ids, Count * sizeof(ULONG));
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return ExpWriteBootOrder(Order, Count);
}

/*
 * What the firmware does before it starts anything: how long it waits, what it
 * started this time, and what it is to start next.
 */
NTSTATUS
NTAPI
NtQueryBootOptions(
    _Out_writes_bytes_opt_(*BootOptionsLength) PBOOT_OPTIONS BootOptions,
    _Inout_ PULONG BootOptionsLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ULONG Needed = (ULONG)FIELD_OFFSET(BOOT_OPTIONS, HeadlessRedirection) +
                   (ULONG)sizeof(WCHAR);
    BOOT_OPTIONS Options;
    USHORT Value;
    ULONG Length;
    ULONG Capacity;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();


    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (BootOptionsLength == NULL)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteUlong(BootOptionsLength);
        }

        Capacity = *BootOptionsLength;

        if ((BootOptions == NULL) || (Capacity < Needed))
        {
            *BootOptionsLength = Needed;
            Status = STATUS_BUFFER_TOO_SMALL;
        }
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&Options, sizeof(Options));

    Options.Version = 1;
    Options.Length = Needed;

    Length = sizeof(Value);
    if (NT_SUCCESS(HalGetEnvironmentVariableEx(EXP_BOOT_TIMEOUT_NAME,
                                               &ExpGlobalVariableGuid,
                                               &Value,
                                               &Length,
                                               NULL)))
    {
        Options.Timeout = Value;
    }

    Length = sizeof(Value);
    if (NT_SUCCESS(HalGetEnvironmentVariableEx(EXP_BOOT_CURRENT_NAME,
                                               &ExpGlobalVariableGuid,
                                               &Value,
                                               &Length,
                                               NULL)))
    {
        Options.CurrentBootEntryId = Value;
    }

    Length = sizeof(Value);
    if (NT_SUCCESS(HalGetEnvironmentVariableEx(EXP_BOOT_NEXT_NAME,
                                               &ExpGlobalVariableGuid,
                                               &Value,
                                               &Length,
                                               NULL)))
    {
        Options.NextBootEntryId = Value;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWrite(BootOptions, Needed, sizeof(ULONG));
        }

        RtlCopyMemory(BootOptions, &Options, Needed);
        *BootOptionsLength = Needed;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtSetBootOptions(
    _In_ PBOOT_OPTIONS BootOptions,
    _In_ ULONG FieldsToChange)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ULONG Timeout;
    ULONG NextBootEntryId;
    USHORT Value;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (BootOptions == NULL)
    {
        return STATUS_INVALID_PARAMETER_1;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(BootOptions,
                         FIELD_OFFSET(BOOT_OPTIONS, HeadlessRedirection),
                         sizeof(ULONG));
        }

        Timeout = BootOptions->Timeout;
        NextBootEntryId = BootOptions->NextBootEntryId;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (FieldsToChange & BOOT_OPTIONS_FIELD_TIMEOUT)
    {
        Value = (USHORT)Timeout;

        Status = HalSetEnvironmentVariableEx(
                     EXP_BOOT_TIMEOUT_NAME,
                     &ExpGlobalVariableGuid,
                     &Value,
                     sizeof(Value),
                     EXP_FIRMWARE_VARIABLE_ATTRIBUTES);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }

    if (FieldsToChange & BOOT_OPTIONS_FIELD_NEXT_BOOT_ENTRY_ID)
    {
        Value = (USHORT)NextBootEntryId;

        Status = HalSetEnvironmentVariableEx(
                     EXP_BOOT_NEXT_NAME,
                     &ExpGlobalVariableGuid,
                     &Value,
                     sizeof(Value),
                     EXP_FIRMWARE_VARIABLE_ATTRIBUTES);
    }

    return Status;
}

/*
 * Turns one way of naming a file into another. The forms the firmware uses are
 * its own, so only the form this kernel already understands is translated, and
 * that one is handed back unchanged.
 */
NTSTATUS
NTAPI
NtTranslateFilePath(
    _In_ PFILE_PATH InputFilePath,
    _In_ ULONG OutputType,
    _Out_writes_bytes_opt_(*OutputFilePathLength) PFILE_PATH OutputFilePath,
    _Inout_opt_ PULONG OutputFilePathLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PFILE_PATH Captured;
    ULONG Length;
    ULONG Capacity = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    Status = ExpCaptureFirmwareRecord(InputFilePath,
                                      FIELD_OFFSET(FILE_PATH, FilePath),
                                      PreviousMode,
                                      (PVOID *)&Captured,
                                      &Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (Captured->Type != OutputType)
    {
        ExFreePoolWithTag(Captured, EXP_FIRMWARE_TAG);

        /* TODO: no translation between the firmware's forms is carried out. */
        return STATUS_NOT_IMPLEMENTED;
    }

    _SEH2_TRY
    {
        if (OutputFilePathLength != NULL)
        {
            if (PreviousMode != KernelMode)
            {
                ProbeForWriteUlong(OutputFilePathLength);
            }

            Capacity = *OutputFilePathLength;
        }

        if ((OutputFilePath == NULL) || (Capacity < Length))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            if (PreviousMode != KernelMode)
            {
                ProbeForWrite(OutputFilePath, Length, sizeof(ULONG));
            }

            RtlCopyMemory(OutputFilePath, Captured, Length);
        }

        if (OutputFilePathLength != NULL)
        {
            *OutputFilePathLength = Length;
        }
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ExFreePoolWithTag(Captured, EXP_FIRMWARE_TAG);

    return Status;
}

NTSTATUS
NTAPI
NtAddDriverEntry(
    _In_ PEFI_DRIVER_ENTRY DriverEntry,
    _Out_opt_ PULONG Id)
{
    PAGED_CODE();

    return ExpAddEntry(L"Driver", DriverEntry, sizeof(EFI_DRIVER_ENTRY), Id);
}

NTSTATUS
NTAPI
NtDeleteDriverEntry(
    _In_ ULONG Id)
{
    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    return ExpWriteBootVariable(L"Driver", Id, NULL, 0);
}

NTSTATUS
NTAPI
NtModifyDriverEntry(
    _In_ PEFI_DRIVER_ENTRY DriverEntry)
{
    PAGED_CODE();

    return ExpModifyEntry(L"Driver", DriverEntry, sizeof(EFI_DRIVER_ENTRY));
}

NTSTATUS
NTAPI
NtEnumerateDriverEntries(
    _Out_writes_bytes_opt_(*BufferLength) PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!ExpFirmwareHasVariables())
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    return ExpEnumerateEntriesForCaller(L"Driver", Buffer, BufferLength);
}

NTSTATUS
NTAPI
NtQueryDriverEntryOrder(
    _Out_writes_opt_(*Count) PULONG Ids,
    _Inout_ PULONG Count)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();

    PAGED_CODE();

    /*
     * The drivers the firmware loads are named by their own order variable,
     * which this kernel does not read, so nothing is reported rather than the
     * boot order being reported in its place.
     */
    UNREFERENCED_PARAMETER(Ids);

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege, PreviousMode))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (Count != NULL)
    {
        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
            {
                ProbeForWriteUlong(Count);
            }

            *Count = 0;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    return ExpFirmwareHasVariables() ? STATUS_SUCCESS :
                                       STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
NtSetDriverEntryOrder(
    _In_reads_(Count) PULONG Ids,
    _In_ ULONG Count)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Ids);
    UNREFERENCED_PARAMETER(Count);

    if (!SeSinglePrivilegeCheck(SeSystemEnvironmentPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    /* TODO: the order the firmware loads drivers in is not written. */
    return STATUS_NOT_IMPLEMENTED;
}

/* EOF */

NTSTATUS
NTAPI
ExEnumerateSystemFirmwareTables(
    _In_ ULONG FirmwareTableProviderSignature,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID FirmwareTableBuffer,
    _In_ ULONG BufferLength,
    _Out_opt_ PULONG ReturnLength)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(FirmwareTableProviderSignature);
    UNREFERENCED_PARAMETER(ReturnLength);
    if (FirmwareTableBuffer == NULL && BufferLength != 0)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: Windows 11 answers STATUS_NOT_IMPLEMENTED for every provider; the condition under which it enumerates is not known */
    return STATUS_NOT_IMPLEMENTED;
}

static
NTSTATUS
ExpPrmUnlockModule(
    _In_ LPGUID HandlerGuid)
{
    UNREFERENCED_PARAMETER(HandlerGuid);
    return STATUS_PRM_INTERFACE_INACCESSIBLE;
}

static
NTSTATUS
ExpPrmLockModule(
    _In_ LPGUID HandlerGuid)
{
    UNREFERENCED_PARAMETER(HandlerGuid);
    return STATUS_PRM_INTERFACE_INACCESSIBLE;
}

static
NTSTATUS
ExpPrmInvokeHandler(
    _In_ LPGUID HandlerGuid,
    _In_ PVOID ParameterBuffer,
    _In_ ULONG Reserved,
    _Out_ PULONG64 EfiStatus)
{
    UNREFERENCED_PARAMETER(HandlerGuid);
    UNREFERENCED_PARAMETER(ParameterBuffer);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(EfiStatus);
    return STATUS_PRM_INTERFACE_INACCESSIBLE;
}

static
NTSTATUS
ExpPrmQueryHandler(
    _In_ LPGUID HandlerGuid,
    _Out_ PBOOLEAN Found)
{
    UNREFERENCED_PARAMETER(HandlerGuid);
    UNREFERENCED_PARAMETER(Found);
    return STATUS_PRM_INTERFACE_INACCESSIBLE;
}

NTSTATUS
ExGetPrmInterface(
    _In_ ULONG Version,
    _Out_ PPRM_INTERFACE InterfaceOut)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);

    if (InterfaceOut == NULL)
        return STATUS_INVALID_PARAMETER_2;

    /* TODO: no Platform Runtime Mechanism modules are loaded from the ACPI PRMT table, so every handler answers as on firmware without one */
    InterfaceOut->Version = Version;
    InterfaceOut->UnlockModule = ExpPrmUnlockModule;
    InterfaceOut->LockModule = ExpPrmLockModule;
    InterfaceOut->InvokeHandler = ExpPrmInvokeHandler;
    InterfaceOut->QueryHandler = ExpPrmQueryHandler;
    return STATUS_SUCCESS;
}
