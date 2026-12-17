/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contracts of the small helper routines of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"
#include <ntimage.h>

const GUID KSMEMORY_TYPE_KERNEL_NONPAGED = { STATIC_KSMEMORY_TYPE_KERNEL_NONPAGED };
const GUID KSMEMORY_TYPE_SYSTEM = { STATIC_KSMEMORY_TYPE_SYSTEM };
const GUID KSMEMORY_TYPE_USER = { STATIC_KSMEMORY_TYPE_USER };

NTSYSAPI NTSTATUS NTAPI KoCreateInstance(_In_ const GUID *ClassId, _In_opt_ PVOID UnkOuter, _In_ ULONG ClsContext, _In_ const GUID *InterfaceId, _Outptr_ PVOID *Interface);

/* Nothing is compared any more: whatever the framing is, the request is not supported */
START_TEST(KsFraming)
{
    KSALLOCATOR_FRAMING_EX Framing, Pin;
    NTSTATUS Status;
    ULONG Size;

    RtlZeroMemory(&Pin, sizeof(Pin));
    Pin.CountItems = 1;
    SetDefaultKsCompression(&Pin.OutputCompression);
    Pin.PinWeight = 1;
    Pin.FramingItem[0].MemoryType = KSMEMORY_TYPE_KERNEL_NONPAGED;
    Pin.FramingItem[0].BusType = KSMEMORY_TYPE_SYSTEM;
    Pin.FramingItem[0].Flags = KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY;
    Pin.FramingItem[0].Frames = 4;
    Pin.FramingItem[0].FileAlignment = 3;
    Pin.FramingItem[0].MemoryTypeWeight = 1;
    Pin.FramingItem[0].PhysicalRange.MinFrameSize = 64;
    Pin.FramingItem[0].PhysicalRange.MaxFrameSize = 4096;
    Pin.FramingItem[0].PhysicalRange.Stepping = 4;
    Pin.FramingItem[0].FramingRange.Range = Pin.FramingItem[0].PhysicalRange;
    Pin.FramingItem[0].FramingRange.InPlaceWeight = Pin.FramingItem[0].FramingRange.NotInPlaceWeight = 1;
    Framing = Pin;
    for (Size = sizeof(Framing) - 1; Size <= sizeof(Framing) + 1; Size++)
    {
        Status = KsValidateAllocatorFramingEx(&Framing, Size, &Pin);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
    }
    Framing.FramingItem[0].Frames = 9;
    Framing.FramingItem[0].MemoryType = KSMEMORY_TYPE_USER;
    Status = KsValidateAllocatorFramingEx(&Framing, sizeof(Framing), &Pin);
    ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_ulong(Framing.FramingItem[0].Frames, 9UL);
    Framing.CountItems = Pin.CountItems = 0;
    Status = KsValidateAllocatorFramingEx(&Framing, sizeof(Framing), &Pin);
    ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
}

/* An image in memory with one resource: type 16, name 1 */
typedef struct _RESOURCE_IMAGE
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_NT_HEADERS Nt;
    IMAGE_SECTION_HEADER Section;
    UCHAR Fill[PAGE_SIZE - sizeof(IMAGE_DOS_HEADER) - sizeof(IMAGE_NT_HEADERS) - sizeof(IMAGE_SECTION_HEADER)];
    IMAGE_RESOURCE_DIRECTORY TypeDirectory;
    IMAGE_RESOURCE_DIRECTORY_ENTRY Type;
    IMAGE_RESOURCE_DIRECTORY NameDirectory;
    IMAGE_RESOURCE_DIRECTORY_ENTRY Name;
    IMAGE_RESOURCE_DIRECTORY LanguageDirectory;
    IMAGE_RESOURCE_DIRECTORY_ENTRY Language;
    IMAGE_RESOURCE_DATA_ENTRY Data;
    UCHAR Bytes[12];
} RESOURCE_IMAGE, *PRESOURCE_IMAGE;

static
VOID
BuildResourceImage(
    _Out_ PRESOURCE_IMAGE Image)
{
    const ULONG Base = FIELD_OFFSET(RESOURCE_IMAGE, TypeDirectory);

    RtlZeroMemory(Image, 2 * PAGE_SIZE);
    Image->Dos.e_magic = IMAGE_DOS_SIGNATURE;
    Image->Dos.e_lfanew = FIELD_OFFSET(RESOURCE_IMAGE, Nt);
    Image->Nt.Signature = IMAGE_NT_SIGNATURE;
    Image->Nt.FileHeader.Machine = ((PIMAGE_NT_HEADERS)((PUCHAR)KmtDriverObject->DriverStart + ((PIMAGE_DOS_HEADER)KmtDriverObject->DriverStart)->e_lfanew))->FileHeader.Machine;
    Image->Nt.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    Image->Nt.FileHeader.NumberOfSections = 1;
    Image->Nt.FileHeader.SizeOfOptionalHeader = sizeof(Image->Nt.OptionalHeader);
    Image->Nt.OptionalHeader.SectionAlignment = PAGE_SIZE;
    Image->Nt.OptionalHeader.FileAlignment = PAGE_SIZE;
    Image->Nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Image->Nt.OptionalHeader.SizeOfImage = 2 * PAGE_SIZE;
    Image->Nt.OptionalHeader.SizeOfHeaders = Base;
    Image->Nt.OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress = Base;
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].Size = sizeof(*Image) - Base;
    Image->Section.VirtualAddress = Image->Section.PointerToRawData = PAGE_SIZE;
    Image->Section.Misc.VirtualSize = Image->Section.SizeOfRawData = PAGE_SIZE;
    Image->Section.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    Image->TypeDirectory.NumberOfIdEntries = Image->NameDirectory.NumberOfIdEntries = Image->LanguageDirectory.NumberOfIdEntries = 1;
    Image->Type.Name = 16;
    Image->Type.OffsetToData = IMAGE_RESOURCE_DATA_IS_DIRECTORY | (FIELD_OFFSET(RESOURCE_IMAGE, NameDirectory) - Base);
    Image->Name.Name = 1;
    Image->Name.OffsetToData = IMAGE_RESOURCE_DATA_IS_DIRECTORY | (FIELD_OFFSET(RESOURCE_IMAGE, LanguageDirectory) - Base);
    Image->Language.Name = 0x409;
    Image->Language.OffsetToData = FIELD_OFFSET(RESOURCE_IMAGE, Data) - Base;
    Image->Data.OffsetToData = FIELD_OFFSET(RESOURCE_IMAGE, Bytes);
    Image->Data.Size = sizeof(Image->Bytes);
    RtlCopyMemory(Image->Bytes, "Twelve bytes", sizeof(Image->Bytes));
}

START_TEST(KsResource)
{
    PVOID Resource = (PVOID)1;
    PRESOURCE_IMAGE Image;
    ULONG Size = 0x55;
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(RESOURCE_IMAGE, TypeDirectory) == PAGE_SIZE);
    Image = ExAllocatePoolWithTag(NonPagedPoolNx, 2 * PAGE_SIZE, 'iRsK');
    if (skip(Image != NULL, "There is no memory\n"))
        return;
    BuildResourceImage(Image);
    Status = KsLoadResource(Image, PagedPool, 1, 16, &Resource, &Size);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Size, (ULONG)sizeof(Image->Bytes));
        ok(RtlEqualMemory(Resource, "Twelve bytes", sizeof(Image->Bytes)), "The copy differs\n");
        ok(Resource != Image->Bytes, "It is no copy\n");
        ExFreePool(Resource);
    }
    Status = KsLoadResource(Image, NonPagedPoolNx, 1, 16, &Resource, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ExFreePool(Resource);

    /* A failure leaves everything as it was */
    Resource = (PVOID)1;
    Size = 0x55;
    Status = KsLoadResource(Image, PagedPool, 2, 16, &Resource, &Size);
    ok_eq_hex(Status, STATUS_RESOURCE_NAME_NOT_FOUND);
    Status = KsLoadResource(Image, PagedPool, 1, 17, &Resource, &Size);
    ok_eq_hex(Status, STATUS_RESOURCE_TYPE_NOT_FOUND);
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress = 0;
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].Size = 0;
    Status = KsLoadResource(Image, PagedPool, 1, 16, &Resource, &Size);
    ok_eq_hex(Status, STATUS_RESOURCE_DATA_NOT_FOUND);
    ok_eq_pointer(Resource, (PVOID)1);
    ok_eq_ulong(Size, 0x55UL);
    ExFreePoolWithTag(Image, 'iRsK');
}

START_TEST(KsSecurityLock)
{
    const BOOLEAN Before = KeAreApcsDisabled();
    KSDEVICE_HEADER Header;
    NTSTATUS Status;

    Status = KsAllocateDeviceHeader(&Header, 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    KsAcquireDeviceSecurityLock(Header, FALSE);
    ok_eq_bool(KeAreApcsDisabled(), TRUE);
    ok_eq_bool(KeAreAllApcsDisabled(), FALSE);
    ok_irql(PASSIVE_LEVEL);
    KsAcquireDeviceSecurityLock(Header, FALSE);
    KsReleaseDeviceSecurityLock(Header);
    KsReleaseDeviceSecurityLock(Header);
    KsAcquireDeviceSecurityLock(Header, TRUE);
    ok_eq_bool(KeAreApcsDisabled(), TRUE);
    KsAcquireDeviceSecurityLock(Header, FALSE);
    KsReleaseDeviceSecurityLock(Header);
    KsReleaseDeviceSecurityLock(Header);
    ok_eq_bool(KeAreApcsDisabled(), Before);
    KsFreeDeviceHeader(Header);
}

static ULONG HandlerCalls;
static PVOID HandlerRequest, HandlerData;

static
NTSTATUS
NTAPI
SpecificHandler(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    HandlerCalls++;
    HandlerRequest = Request;
    HandlerData = Data;
    Irp->IoStatus.Information = 4;
    return STATUS_ALERTED;
}

static NTSTATUS CallSpecificProperty(_In_ PIRP Irp)
{
    return KsDispatchSpecificProperty(Irp, SpecificHandler);
}

static NTSTATUS CallSpecificMethod(_In_ PIRP Irp)
{
    return KsDispatchSpecificMethod(Irp, SpecificHandler);
}

static ULONG AllocatorCalls, AllocatorFrees, AllocatorSize;

static
NTSTATUS
NTAPI
BufferAllocator(
    _In_ PIRP Irp,
    _In_ ULONG BufferSize,
    _In_ BOOLEAN InputOperation)
{
    if (InputOperation)
    {
        AllocatorCalls++;
        AllocatorSize = BufferSize;
        Irp->AssociatedIrp.SystemBuffer = ExAllocatePoolWithTag(NonPagedPoolNx, BufferSize, 'tHsK');
        return STATUS_SUCCESS;
    }
    AllocatorFrees++;
    return STATUS_SUCCESS;
}

static const GUID HelperSet = { 0x6a0d4c31, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };
static const KSMETHOD_ITEM HelperMethods[] = { { 1, { SpecificHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_MODIFY } };
static const KSMETHOD_SET HelperMethodSets[] = { { &HelperSet, 1, HelperMethods, 0, NULL } };

static NTSTATUS CallMethodWithAllocator(_In_ PIRP Irp)
{
    NTSTATUS Status = KsMethodHandlerWithAllocator(Irp, 1, HelperMethodSets, BufferAllocator, 0);

    /* The data comes first, then the request, at a multiple of eight bytes. Whoever completes the request frees it. */
    ok_eq_ulong(AllocatorCalls, 1UL);
    ok_eq_ulong(AllocatorFrees, 0UL);
    ok_eq_ulong(AllocatorSize, 8UL + (ULONG)sizeof(KSMETHOD));
    ok_eq_pointer(HandlerData, Irp->AssociatedIrp.SystemBuffer);
    ok_eq_pointer(HandlerRequest, (PVOID)((PUCHAR)Irp->AssociatedIrp.SystemBuffer + 8));
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
        ExFreePoolWithTag(Irp->AssociatedIrp.SystemBuffer, 'tHsK');
    Irp->AssociatedIrp.SystemBuffer = NULL;
    return Status;
}

START_TEST(KsSpecific)
{
    KSPROPERTY Property = { { { { 0 } } } };
    KSMETHOD Method = { { { { 0 } } } };
    ULONG Data = 7;
    ULONG_PTR Information;
    NTSTATUS Status;

    HandlerCalls = AllocatorCalls = AllocatorFrees = 0;
    Property.Set = HelperSet;
    Property.Id = 1;
    Property.Flags = KSPROPERTY_TYPE_GET;
    Status = KstIoControl(CallSpecificProperty, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &Data, sizeof(Data), &Information);
    ok_eq_hex(Status, STATUS_ALERTED);
    ok_eq_ulongptr(Information, 4);
    ok_eq_ulong(HandlerCalls, 1UL);
    Method.Set = HelperSet;
    Method.Id = 1;
    Method.Flags = KSMETHOD_TYPE_MODIFY;
    Status = KstIoControl(CallSpecificMethod, IOCTL_KS_METHOD, &Method, sizeof(Method), &Data, sizeof(Data), &Information);
    ok_eq_hex(Status, STATUS_ALERTED);
    ok_eq_ulongptr(Information, 4);
    ok_eq_ulong(HandlerCalls, 2UL);
    Status = KstIoControl(CallMethodWithAllocator, IOCTL_KS_METHOD, &Method, sizeof(Method), &Data, sizeof(Data), &Information);
    ok_eq_hex(Status, STATUS_ALERTED);
    ok_eq_ulongptr(Information, 4);
    ok_eq_ulong(HandlerCalls, 3UL);
}

#define KERNEL_SERVER 0x200

START_TEST(KsClassObjects)
{
    static const GUID Unknown = { 0x6a0d4c32, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };
    static const GUID IidUnknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    PVOID Interface = (PVOID)1;
    NTSTATUS Status;

    /* Only servers in the kernel can be asked for */
    Status = KoCreateInstance(&Unknown, NULL, KERNEL_SERVER, &IidUnknown, &Interface);
    ok_eq_hex(Status, STATUS_OBJECT_PATH_SYNTAX_BAD);
    Status = KoCreateInstance(&Unknown, NULL, 1, &IidUnknown, &Interface);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    Status = KoCreateInstance(&Unknown, NULL, KERNEL_SERVER | 1, &IidUnknown, &Interface);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_pointer(Interface, (PVOID)1);

    /* Does nothing */
    KsNullDriverUnload(KmtDriverObject);
}

START_TEST(KsFileInformation)
{
    FILE_POSITION_INFORMATION Position = { { { 0x55, 0 } } };
    FILE_BASIC_INFORMATION Basic;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KstTest");
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    NTSTATUS Status;

    if (!KstStartDevice())
        return;
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA, &File, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        /* The driver does not support the requests that these send */
        Status = KsQueryInformationFile(File, &Position, sizeof(Position), FilePositionInformation);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
        ok_eq_longlong(Position.CurrentByteOffset.QuadPart, 0x55LL);
        Status = KsSetInformationFile(File, &Position, sizeof(Position), FilePositionInformation);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
        ok_eq_longlong(File->CurrentByteOffset.QuadPart, 0LL);
        Status = KsQueryInformationFile(File, &Basic, sizeof(Basic), FileBasicInformation);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
        ObDereferenceObject(File);
    }
    KstStopDevice();
}
