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
static PVOID HandlerRequest, HandlerData, FirstRequest, FirstData;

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

/* A request goes to a handler of the driver's choice only after it has been to the one of its set */
static
NTSTATUS
NTAPI
FirstProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    FirstRequest = Request;
    FirstData = Data;
    return KsDispatchSpecificProperty(Irp, SpecificHandler);
}

static
NTSTATUS
NTAPI
FirstMethod(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    FirstRequest = Request;
    FirstData = Data;
    return KsDispatchSpecificMethod(Irp, SpecificHandler);
}

static const GUID HelperSet = { 0x6a0d4c31, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };
static const KSPROPERTY_ITEM FirstProperties[] = { { 1, { FirstProperty }, sizeof(KSPROPERTY), sizeof(ULONG), { FirstProperty }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET FirstPropertySets[] = { { &HelperSet, 1, FirstProperties, 0, NULL } };
static const KSMETHOD_ITEM FirstMethods[] = { { 1, { FirstMethod }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_MODIFY } };
static const KSMETHOD_SET FirstMethodSets[] = { { &HelperSet, 1, FirstMethods, 0, NULL } };

static NTSTATUS CallSpecificProperty(_In_ PIRP Irp) { return KsPropertyHandler(Irp, 1, FirstPropertySets); }
static NTSTATUS CallSpecificMethod(_In_ PIRP Irp) { return KsMethodHandler(Irp, 1, FirstMethodSets); }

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
    ok_eq_pointer(HandlerRequest, FirstRequest);
    ok_eq_pointer(HandlerData, FirstData);
    Method.Set = HelperSet;
    Method.Id = 1;
    Method.Flags = KSMETHOD_TYPE_SEND;
    Status = KstIoControl(CallSpecificMethod, IOCTL_KS_METHOD, &Method, sizeof(Method), &Data, sizeof(Data), &Information);
    ok_eq_hex(Status, STATUS_ALERTED);
    ok_eq_ulongptr(Information, 4);
    ok_eq_ulong(HandlerCalls, 2UL);
    ok_eq_pointer(HandlerRequest, FirstRequest);
    ok_eq_pointer(HandlerData, FirstData);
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
    PFILE_OBJECT File;
    NTSTATUS Status;

    if (!KstStartDevice())
        return;
    Status = ObReferenceObjectByHandle(KstRoot, 0, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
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

/* ---- What the flags of a request mean ---- */

static ULONG FlagCalls[2];

static
NTSTATUS
NTAPI
FlagGet(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);
    FlagCalls[0]++;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
FlagSet(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);
    FlagCalls[1]++;
    return STATUS_SUCCESS;
}

static const KSMETHOD_ITEM FlagMethods[] = { { 1, { FlagGet }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_WRITE } };
static const KSMETHOD_SET FlagMethodSets[] = { { &HelperSet, RTL_NUMBER_OF(FlagMethods), FlagMethods, 0, NULL } };
static const KSPROPERTY_ITEM FlagProperties[] = { { 1, { FlagGet }, sizeof(KSPROPERTY), sizeof(ULONG), { FlagSet }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET FlagPropertySets[] = { { &HelperSet, RTL_NUMBER_OF(FlagProperties), FlagProperties, 0, NULL } };

static NTSTATUS CallFlagMethods(_In_ PIRP Irp) { return KsMethodHandler(Irp, 1, FlagMethodSets); }
static NTSTATUS CallFlagProperties(_In_ PIRP Irp) { return KsPropertyHandler(Irp, 1, FlagPropertySets); }

typedef struct _FLAG_ANSWER
{
    NTSTATUS Status;
    ULONG_PTR Information;
    ULONG First;
} FLAG_ANSWER;

static
VOID
CheckAnswer(
    _In_ ULONG Line,
    _In_ BOOLEAN OfMethod,
    _In_ ULONG Flags,
    _In_ ULONG Id,
    _In_ ULONG RequestLength,
    _In_ ULONG DataLength,
    _In_ const FLAG_ANSWER *Expected,
    _In_ ULONG Gets,
    _In_ ULONG Sets)
{
    KSP_NODE Request = { { { { HelperSet, Id, Flags } } }, 0, 0 };
    ULONG Data[16];
    FLAG_ANSWER Answer;

    RtlZeroMemory(FlagCalls, sizeof(FlagCalls));
    RtlFillMemory(Data, sizeof(Data), 0xAA);
    Answer.Status = KstIoControl(OfMethod ? CallFlagMethods : CallFlagProperties, OfMethod ? IOCTL_KS_METHOD : IOCTL_KS_PROPERTY, &Request, RequestLength,
                                 DataLength != 0 ? Data : NULL, DataLength, &Answer.Information);
    Answer.First = Data[0];
    ok(Answer.Status == Expected->Status && Answer.Information == Expected->Information && Answer.First == Expected->First,
       "Line %lu: flags 0x%lx id %lu length %lu: 0x%lx, %Iu bytes, 0x%lx, expected 0x%lx, %Iu bytes, 0x%lx\n", Line, Flags, Id, DataLength,
       Answer.Status, Answer.Information, Answer.First, Expected->Status, Expected->Information, Expected->First);
    ok(FlagCalls[0] == Gets && FlagCalls[1] == Sets, "Line %lu: flags 0x%lx: %lu and %lu calls, expected %lu and %lu\n", Line, Flags, FlagCalls[0], FlagCalls[1], Gets, Sets);
}

#define UNTOUCHED 0xAAAAAAAA
#define FLAG_CHECK(OfMethod, Flags, Id, Length, Status, Information, First, Gets, Sets) \
    do { const FLAG_ANSWER Expected_ = { Status, Information, First }; CheckAnswer(__LINE__, OfMethod, Flags, Id, sizeof(KSPROPERTY), Length, &Expected_, Gets, Sets); } while (0)

/* Twelve flags of a method ask for something, the others do not matter */
START_TEST(KsMethodFlags)
{
    static const ULONG Questions[] = { 0x101, 0x102, 0x110, 0x180, 0x300, 0x500, 0x100100, 0x80000100 };
    const FLAG_ANSWER TooShort = { STATUS_INVALID_BUFFER_SIZE, 0, UNTOUCHED }, Sent = { STATUS_SUCCESS, 0, UNTOUCHED };
    ULONG i, Length;

    FLAG_CHECK(TRUE, 0, 1, 4, STATUS_SUCCESS, 0, UNTOUCHED, 1, 0);
    for (i = 0; i < 32; i++)
    {
        const ULONG Flags = 1UL << i;

        if (Flags == KSMETHOD_TYPE_TOPOLOGY)
            continue;
        if (Flags == KSMETHOD_TYPE_SETSUPPORT)
        {
            FLAG_CHECK(TRUE, Flags, 1, 4, STATUS_SUCCESS, 0, UNTOUCHED, 0, 0);
            FLAG_CHECK(TRUE, Flags, 9, 4, STATUS_SUCCESS, 0, UNTOUCHED, 0, 0);
            continue;
        }
        if (i >= 8 && i < 20)
            FLAG_CHECK(TRUE, Flags, 1, 4, STATUS_SUCCESS, 4, KSMETHOD_TYPE_WRITE, 0, 0);
        else
            FLAG_CHECK(TRUE, Flags, 1, 4, STATUS_SUCCESS, 0, UNTOUCHED, 1, 0);
        FLAG_CHECK(TRUE, Flags, 9, 4, STATUS_NOT_FOUND, 0, UNTOUCHED, 0, 0);
    }
    for (i = 0; i < RTL_NUMBER_OF(Questions); i++)
    {
        for (Length = 0; Length < sizeof(ULONG); Length++)
            FLAG_CHECK(TRUE, Questions[i], 1, Length, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);
        FLAG_CHECK(TRUE, Questions[i], 1, Length, STATUS_SUCCESS, 4, KSMETHOD_TYPE_WRITE, 0, 0);
        FLAG_CHECK(TRUE, Questions[i], 9, Length, STATUS_NOT_FOUND, 0, UNTOUCHED, 0, 0);
    }

    /* A request to a node has the number of the node in it */
    CheckAnswer(__LINE__, TRUE, KSMETHOD_TYPE_SEND | KSMETHOD_TYPE_TOPOLOGY, 1, sizeof(KSM_NODE) - 1, 4, &TooShort, 0, 0);
    CheckAnswer(__LINE__, TRUE, KSMETHOD_TYPE_SETSUPPORT | KSMETHOD_TYPE_TOPOLOGY, 1, sizeof(KSMETHOD), 4, &TooShort, 0, 0);
    CheckAnswer(__LINE__, TRUE, KSMETHOD_TYPE_SEND | KSMETHOD_TYPE_TOPOLOGY, 1, sizeof(KSM_NODE), 4, &Sent, 1, 0);
}

/* A property has to be asked for in exactly one way */
START_TEST(KsPropertyFlags)
{
    static const ULONG Valid[] = { 1, 2, 4, 0x100, 0x200, 0x400, 0x2000, 0x4000, 0x8000, 0x10000 };
    static const ULONG Mixed[] = { 0, 3, 5, 6, 0x101, 0x201, 0x300, 0x401, 0x600, 0x10001, 0x40000001, 0x40000002, 0xC0000001 };
    static const ULONG Modifiers[] = { 0, KSPROPERTY_TYPE_HIGHPRIORITY, KSPROPERTY_TYPE_COPYPAYLOAD, KSPROPERTY_TYPE_HIGHPRIORITY | KSPROPERTY_TYPE_COPYPAYLOAD };
    const FLAG_ANSWER TooShort = { STATUS_INVALID_BUFFER_SIZE, 0, UNTOUCHED }, Got = { STATUS_SUCCESS, 4, 0 };
    ULONG i, j, Length;

    for (i = 0; i < 32; i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Valid) && Valid[j] != 1UL << i; j++);
        if (j == RTL_NUMBER_OF(Valid))
        {
            FLAG_CHECK(FALSE, 1UL << i, 1, 4, STATUS_INVALID_PARAMETER, 0, UNTOUCHED, 0, 0);
            FLAG_CHECK(FALSE, 1UL << i, 9, 4, STATUS_INVALID_PARAMETER, 0, UNTOUCHED, 0, 0);
        }
        else if (Valid[j] != KSPROPERTY_TYPE_SETSUPPORT)
        {
            FLAG_CHECK(FALSE, 1UL << i, 9, 4, STATUS_NOT_FOUND, 0, UNTOUCHED, 0, 0);
        }
    }
    for (i = 0; i < RTL_NUMBER_OF(Mixed); i++)
        FLAG_CHECK(FALSE, Mixed[i], 1, 4, STATUS_INVALID_PARAMETER, 0, UNTOUCHED, 0, 0);

    for (i = 0; i < RTL_NUMBER_OF(Modifiers); i++)
    {
        /* The caller's data comes along when it is asked for */
        const ULONG Data = (Modifiers[i] & KSPROPERTY_TYPE_COPYPAYLOAD) != 0 ? UNTOUCHED : 0;

        FLAG_CHECK(FALSE, KSPROPERTY_TYPE_GET | Modifiers[i], 1, 4, STATUS_SUCCESS, 4, Data, 1, 0);
        FLAG_CHECK(FALSE, KSPROPERTY_TYPE_GETPAYLOADSIZE | Modifiers[i], 1, 4, STATUS_SUCCESS, 4, Data, 1, 0);
        FLAG_CHECK(FALSE, KSPROPERTY_TYPE_SET | Modifiers[i], 1, 4, STATUS_SUCCESS, 0, UNTOUCHED, 0, 1);
        FLAG_CHECK(FALSE, KSPROPERTY_TYPE_SETSUPPORT | Modifiers[i], 1, 4, STATUS_SUCCESS, 0, UNTOUCHED, 0, 0);
        FLAG_CHECK(FALSE, KSPROPERTY_TYPE_BASICSUPPORT | Modifiers[i], 1, 4, STATUS_SUCCESS, 4, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET, 0, 0);
    }

    /* Only this question gets the size as an answer */
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_GET, 1, 0, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_GETPAYLOADSIZE, 1, 0, STATUS_BUFFER_OVERFLOW, 4, UNTOUCHED, 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_GETPAYLOADSIZE, 1, 3, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);

    /* The access or the description, and nothing in between */
    for (Length = 0; Length <= sizeof(KSPROPERTY_DESCRIPTION) + 4; Length++)
    {
        for (i = KSPROPERTY_TYPE_BASICSUPPORT; i != 0; i = i == KSPROPERTY_TYPE_BASICSUPPORT ? KSPROPERTY_TYPE_DEFAULTVALUES : 0)
        {
            if (Length == sizeof(ULONG) || Length >= sizeof(KSPROPERTY_DESCRIPTION))
                FLAG_CHECK(FALSE, i, 1, Length, STATUS_SUCCESS, min(Length, sizeof(KSPROPERTY_DESCRIPTION)), KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET, 0, 0);
            else
                FLAG_CHECK(FALSE, i, 1, Length, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);
        }
    }
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_RELATIONS, 1, 0, STATUS_BUFFER_OVERFLOW, sizeof(KSMULTIPLE_ITEM), UNTOUCHED, 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_RELATIONS, 1, 3, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_RELATIONS, 1, 4, STATUS_SUCCESS, 4, sizeof(KSMULTIPLE_ITEM), 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_RELATIONS, 1, 8, STATUS_SUCCESS, 8, sizeof(KSMULTIPLE_ITEM), 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_SERIALIZESIZE, 1, 3, STATUS_BUFFER_TOO_SMALL, 0, UNTOUCHED, 0, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_SERIALIZESIZE, 1, 4, STATUS_SUCCESS, 4, 0, 0, 0);

    CheckAnswer(__LINE__, FALSE, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_TOPOLOGY, 1, sizeof(KSP_NODE) - 1, 4, &TooShort, 0, 0);
    CheckAnswer(__LINE__, FALSE, KSPROPERTY_TYPE_SETSUPPORT | KSPROPERTY_TYPE_TOPOLOGY, 1, sizeof(KSPROPERTY), 4, &TooShort, 0, 0);
    CheckAnswer(__LINE__, FALSE, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_TOPOLOGY, 1, sizeof(KSP_NODE), 4, &Got, 1, 0);
    FLAG_CHECK(FALSE, KSPROPERTY_TYPE_TOPOLOGY | 8, 1, 4, STATUS_INVALID_PARAMETER, 0, UNTOUCHED, 0, 0);
}
