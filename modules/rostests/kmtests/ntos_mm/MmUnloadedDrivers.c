/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unloaded images published through the debugger data block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <libernt/dump.h>
#include <ndk/ldrtypes.h>
#include <ndk/rtlfuncs.h>
#include <wdbgexts.h>

#define SERVICE_ROOT L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define HISTORY_SIZE 50UL
#define IMAGE_NAME L"MmUnload_drv.sys"

typedef ULONG (NTAPI *PCAPTURE_THREAD_STATE)(PCONTEXT, PKTHREAD, ULONG, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, PVOID);

typedef struct _UNLOADED_IMAGE
{
    UNICODE_STRING Name;
    PVOID Start;
    PVOID End;
    ULONGLONG Time;
} UNLOADED_IMAGE;

C_ASSERT(sizeof(UNLOADED_IMAGE) == sizeof(UNICODE_STRING) + 2 * sizeof(PVOID) + sizeof(ULONGLONG));
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, MmUnloadedDrivers) == 0x220);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, MmLastUnloadedDriver) == 0x228);

static
BOOLEAN
Readable(PVOID Address, SIZE_T Length)
{
    return (ULONG_PTR)Address >= (ULONG_PTR)MmSystemRangeStart && Length && Length <= PAGE_SIZE &&
           (ULONG_PTR)Address <= MAXULONG_PTR - (Length - 1) &&
           MmIsAddressValid(Address) && MmIsAddressValid((PUCHAR)Address + Length - 1);
}

static
PKDDEBUGGER_DATA64
GetData(PDUMP_HEADER64 Header)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"KeCapturePersistentThreadState");
    PCAPTURE_THREAD_STATE Capture = (PCAPTURE_THREAD_STATE)MmGetSystemRoutineAddress(&Name);
    PDUMP_TRIAGE64 Triage = (PDUMP_TRIAGE64)(Header + 1);
    PKDDEBUGGER_DATA64 Data;
    CONTEXT Context;
    ULONG Size;

    ok(Capture != NULL, "No thread state capture\n");
    if (!Capture)
        return NULL;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlCaptureContext(&Context);
    Size = Capture(&Context, KeGetCurrentThread(), 0, 0, 0, 0, 0, Header);
    ok_eq_ulong(Size, (ULONG)DUMP_TRIAGE_SIZE);
    if (Size != DUMP_TRIAGE_SIZE)
        return NULL;
    if (!Readable(Triage, sizeof(*Triage)) ||
        Triage->DebuggerDataSize < RTL_SIZEOF_THROUGH_FIELD(KDDEBUGGER_DATA64, MmLastUnloadedDriver) ||
        Triage->DebuggerDataSize > Size || Triage->DebuggerDataOffset > Size - Triage->DebuggerDataSize)
    {
        ok(FALSE, "Invalid debugger data extent\n");
        return NULL;
    }
    Data = (PKDDEBUGGER_DATA64)((PUCHAR)Header + Triage->DebuggerDataOffset);
    if (!Readable(Data, RTL_SIZEOF_THROUGH_FIELD(KDDEBUGGER_DATA64, MmLastUnloadedDriver)))
    {
        ok(FALSE, "Inaccessible debugger data\n");
        return NULL;
    }
    ok_eq_ulong(Data->Header.OwnerTag, KDBG_TAG);
    return Data->Header.OwnerTag == KDBG_TAG ? Data : NULL;
}

static
NTSTATUS
Configure(HANDLE Key)
{
    UNICODE_STRING Type = RTL_CONSTANT_STRING(L"Type");
    UNICODE_STRING Start = RTL_CONSTANT_STRING(L"Start");
    UNICODE_STRING Image = RTL_CONSTANT_STRING(L"ImagePath");
    ULONG Driver = SERVICE_KERNEL_DRIVER, Demand = SERVICE_DEMAND_START;
    UNICODE_STRING Path;
    WCHAR Buffer[512];
    USHORT Length;
    NTSTATUS Status;

    Status = IoQueryFullDriverPath(KmtDriverObject, &Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Length = Path.Length / sizeof(WCHAR);
    while (Length && Path.Buffer[Length - 1] != L'\\')
        Length--;
    if (!Length || Length * sizeof(WCHAR) + sizeof(IMAGE_NAME) > sizeof(Buffer))
    {
        ExFreePool(Path.Buffer);
        return STATUS_NAME_TOO_LONG;
    }
    RtlCopyMemory(Buffer, Path.Buffer, Length * sizeof(WCHAR));
    ExFreePool(Path.Buffer);
    RtlCopyMemory(Buffer + Length, IMAGE_NAME, sizeof(IMAGE_NAME));
    Status = ZwSetValueKey(Key, &Type, 0, REG_DWORD, &Driver, sizeof(Driver));
    if (NT_SUCCESS(Status))
        Status = ZwSetValueKey(Key, &Start, 0, REG_DWORD, &Demand, sizeof(Demand));
    if (NT_SUCCESS(Status))
        Status = ZwSetValueKey(Key, &Image, 0, REG_EXPAND_SZ, Buffer, Length * sizeof(WCHAR) + sizeof(IMAGE_NAME));
    return Status;
}

static
BOOLEAN
ReadHistory(PKDDEBUGGER_DATA64 Data, UNLOADED_IMAGE **Table, PULONG Index)
{
    PVOID *Address;
    PULONG Cursor;

    RtlCopyMemory(&Address, &Data->MmUnloadedDrivers, sizeof(Address));
    RtlCopyMemory(&Cursor, &Data->MmLastUnloadedDriver, sizeof(Cursor));
    if (!Readable(Address, sizeof(*Address)) || !Readable(Cursor, sizeof(*Cursor)))
    {
        ok(FALSE, "Inaccessible globals %p and %p\n", Address, Cursor);
        return FALSE;
    }

    *Index = ReadULongAcquire(Cursor);
    *Table = ReadPointerAcquire(Address);
    return TRUE;
}

static
BOOLEAN
ReadImage(UNLOADED_IMAGE *Slot, UNLOADED_IMAGE *Image)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(IMAGE_NAME);

    if (!Readable(Slot, sizeof(*Slot)))
    {
        ok(FALSE, "Inaccessible record %p\n", Slot);
        return FALSE;
    }
    *Image = *Slot;
    ok_eq_uint(Image->Name.Length, Name.Length);
    ok_eq_uint(Image->Name.MaximumLength, Name.Length);
    if (Image->Name.Length != Name.Length || !Readable(Image->Name.Buffer, Name.Length))
    {
        ok(FALSE, "Inaccessible name %p\n", Image->Name.Buffer);
        return FALSE;
    }
    ok(RtlEqualUnicodeString(&Image->Name, &Name, FALSE), "Wrong name %wZ\n", &Image->Name);
    return TRUE;
}

static
BOOLEAN
CheckUnload(PKDDEBUGGER_DATA64 Data, PUNICODE_STRING Service, BOOLEAN Fail)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\KmtUnload");
    UNLOADED_IMAGE *Table, *Updated, Image;
    PKLDR_DATA_TABLE_ENTRY Module;
    PDRIVER_OBJECT Driver;
    PVOID Base = NULL;
    ULONG Size = 0, Index, Next;
    ULONGLONG First, Last;
    LARGE_INTEGER SystemTime;
    NTSTATUS Status;

    if (!ReadHistory(Data, &Table, &Index))
        return FALSE;
    ok(Index <= HISTORY_SIZE, "Index %lu out of range\n", Index);
    if (Index > HISTORY_SIZE)
        return FALSE;
    if (Index == HISTORY_SIZE)
        Index = 0;

    KeQuerySystemTime(&SystemTime);
    First = KeQueryInterruptTime();
    Status = ZwLoadDriver(Service);
    ok_eq_hex(Status, Fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode,
                                         NULL, (PVOID *)&Driver);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Module = Driver->DriverSection;
            if (Readable(Module, sizeof(*Module)))
            {
                Base = Module->DllBase;
                Size = Module->SizeOfImage;
                ok_eq_pointer(Base, Driver->DriverStart);
                ok_eq_ulong(Size, Driver->DriverSize);
            }
            else
                ok(FALSE, "Inaccessible module entry %p\n", Module);
            ObDereferenceObject(Driver);
        }

        First = KeQueryInterruptTime();
        Status = ZwUnloadDriver(Service);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            return FALSE;
    }
    else if (!Fail || Status != STATUS_UNSUCCESSFUL)
        return FALSE;

    Last = KeQueryInterruptTime();
    if (!ReadHistory(Data, &Updated, &Next))
        return FALSE;
    ok_eq_ulong(Next, Index + 1);
    ok(Updated != NULL, "No unloaded driver list\n");
    if (Table != NULL)
        ok_eq_pointer(Updated, Table);
    if (Updated == NULL || Next != Index + 1 || !ReadImage(&Updated[Index], &Image))
        return FALSE;

    ok(Image.Time >= First && Image.Time <= Last, "Slot %lu time %I64u outside %I64u..%I64u\n", Index, Image.Time, First, Last);
    ok(Image.Time < (ULONGLONG)SystemTime.QuadPart, "System timestamp %I64u\n", Image.Time);
    ok(Image.Start >= MmSystemRangeStart && Image.End > Image.Start, "Range %p..%p\n", Image.Start, Image.End);
    if (Base != NULL)
    {
        ok_eq_pointer(Image.Start, Base);
        /* The range may hold a few pages that the system maps behind the image */
        ok((PUCHAR)Image.End >= (PUCHAR)Base + Size && (PUCHAR)Image.End <= (PUCHAR)Base + Size + 3 * PAGE_SIZE,
           "End %p of an image at %p with %lu bytes\n", Image.End, Base, Size);
    }
    return TRUE;
}

static
VOID
Exercise(PKDDEBUGGER_DATA64 Data, BOOLEAN Fail)
{
    UNICODE_STRING Service;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    NTSTATUS Status;
    ULONG Disposition, i;

    RtlInitUnicodeString(&Service, Fail ? SERVICE_ROOT L"KmtUnloadFail" : SERVICE_ROOT L"KmtUnload");
    InitializeObjectAttributes(&Attributes, &Service, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateKey(&Key, KEY_ALL_ACCESS, &Attributes, 0, NULL, REG_OPTION_VOLATILE, &Disposition);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok_eq_ulong(Disposition, (ULONG)REG_CREATED_NEW_KEY);
    if (Disposition == REG_CREATED_NEW_KEY)
    {
        Status = Configure(Key);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            for (i = 0; i < (Fail ? 1 : HISTORY_SIZE + 2); i++)
            {
                if (!CheckUnload(Data, &Service, Fail) && i != 0)
                    break;
            }
        }
        Status = ZwDeleteKey(Key);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    ZwClose(Key);
}

START_TEST(MmUnloadedDrivers)
{
    PDUMP_HEADER64 Header;
    PKDDEBUGGER_DATA64 Data;
    UNLOADED_IMAGE *Table, Image;
    ULONG Index, i;

    Header = ExAllocatePoolWithTag(NonPagedPool, DUMP_TRIAGE_SIZE, 'dUnM');
    ok(Header != NULL, "No dump buffer\n");
    if (Header == NULL)
        return;

    Data = GetData(Header);
    if (Data != NULL)
    {
        Exercise(Data, FALSE);
        Exercise(Data, TRUE);
        if (ReadHistory(Data, &Table, &Index) && Table != NULL)
        {
            for (i = 0; i < HISTORY_SIZE; ++i)
            {
                if (!ReadImage(&Table[i], &Image))
                    break;
            }
        }
    }
    ExFreePoolWithTag(Header, 'dUnM');
}
