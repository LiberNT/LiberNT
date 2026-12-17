/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects of the component object model in the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"
#include <wine/asm.h>

#define KSP_COM_TAG 'oCsK'

#define KSP_CREATE_OBJECT_NAME L"{72CF721C-525A-11D1-9AA1-00A0C9223196}"
#define KSP_CLSCTX_KERNEL_SERVER 0x200

/*
 * Constructors and destructors take the object in a register where the compiler has a convention of its own for that.
 * Where it has none in C, DEFINE_THISCALL_WRAPPER makes the routine that is exported.
 */
#ifdef _M_IX86
#define KSP_THISCALL __thiscall
#else
#define KSP_THISCALL NTAPI
#endif

static const GUID KspIidUnknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

typedef
NTSTATUS
(NTAPI *PFNKSP_CREATE_OBJECT)(
    _In_ const GUID *ClassId,
    _In_opt_ PVOID UnkOuter,
    _In_ const GUID *InterfaceId,
    _Outptr_ PVOID *Interface);

NTSTATUS
NTAPI
KoDriverInitialize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPathName,
    _In_ PFNKSP_CREATE_OBJECT CreateObjectHandler);

/* Follows the name of the object in a request to create one; only the kernel can send it */
typedef struct _KSP_OBJECT_CREATE
{
    GUID ClassId;
    GUID InterfaceId;
    PVOID UnkOuter;
    PVOID *Interface;
} KSP_OBJECT_CREATE, *PKSP_OBJECT_CREATE;

typedef struct _KSP_COM_DRIVER
{
    PFNKSP_CREATE_OBJECT CreateObject;
} KSP_COM_DRIVER, *PKSP_COM_DRIVER;

/* The open device keeps the driver of a class loaded as long as objects of the class exist */
typedef struct _KSP_COM_CLASS
{
    LIST_ENTRY ListEntry;
    GUID ClassId;
    HANDLE Handle;
} KSP_COM_CLASS, *PKSP_COM_CLASS;

static KSPIN_LOCK KspClassesLock;
static LIST_ENTRY KspClasses = { &KspClasses, &KspClasses };

static DRIVER_DISPATCH KspCreateComObject;
static DRIVER_DISPATCH KspCloseComObject;

static const KSDISPATCH_TABLE KspComDispatch =
{
    KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest,
    KspCloseComObject, KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastWriteFailure
};

NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspCloseComObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    KSOBJECT_HEADER *Context = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);
    FileObject->FsContext = NULL;
    KsFreeObjectHeader(*Context);
    ExFreePoolWithTag(Context, KSP_COM_TAG);
    return KspCompleteIrp(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
KspHandleComCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSP_COM_DRIVER Driver = IoGetDriverObjectExtension(DeviceObject->DriverObject, KoDriverInitialize);
    PKSP_OBJECT_CREATE Request;
    KSOBJECT_HEADER *Context;
    NTSTATUS Status;
    ULONG Length;

    if (Irp->RequestorMode != KernelMode || Driver == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    Status = KspCreateParameters(Irp, sizeof(*Request), (PVOID *)&Request, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Context = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Context), KSP_COM_TAG);
    if (Context == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsAllocateObjectHeader(Context, 0, NULL, Irp, &KspComDispatch);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Context, KSP_COM_TAG);
        return Status;
    }
    Status = Driver->CreateObject(&Request->ClassId, Request->UnkOuter, &Request->InterfaceId, Request->Interface);
    if (!NT_SUCCESS(Status))
    {
        KsFreeObjectHeader(*Context);
        ExFreePoolWithTag(Context, KSP_COM_TAG);
        return Status;
    }
    IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext = Context;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
KspCreateComObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PAGED_CODE();
    return KspCompleteIrp(Irp, KspHandleComCreate(DeviceObject, Irp));
}

NTSTATUS
NTAPI
KoDeviceInitialize(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PAGED_CODE();
    return KsAddObjectCreateItemToDeviceHeader(*(KSDEVICE_HEADER *)DeviceObject->DeviceExtension, KspCreateComObject, NULL,
                                               KSP_CREATE_OBJECT_NAME, NULL);
}

NTSTATUS
NTAPI
KoDriverInitialize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPathName,
    _In_ PFNKSP_CREATE_OBJECT CreateObjectHandler)
{
    PKSP_COM_DRIVER Driver;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(RegistryPathName);

    Status = IoAllocateDriverObjectExtension(DriverObject, KoDriverInitialize, sizeof(*Driver), (PVOID *)&Driver);
    if (!NT_SUCCESS(Status))
        return Status;
    Driver->CreateObject = CreateObjectHandler;
    DriverObject->MajorFunction[IRP_MJ_PNP] = KsDefaultDispatchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = KsDefaultDispatchPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = KsDefaultForwardIrp;
    DriverObject->DriverUnload = KsNullDriverUnload;
    KsSetMajorFunctionHandler(DriverObject, IRP_MJ_CREATE);
    KsSetMajorFunctionHandler(DriverObject, IRP_MJ_CLOSE);
    KsSetMajorFunctionHandler(DriverObject, IRP_MJ_DEVICE_CONTROL);
    return STATUS_SUCCESS;
}

/* The device interface of a class has the identifier of the class */
static
NTSTATUS
KspOpenComClass(
    _In_ const KSP_OBJECT_CREATE *Request,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Link, Name;
    NTSTATUS Status;
    SIZE_T Size;
    PWSTR Links;

    Status = IoGetDeviceInterfaces(&Request->ClassId, NULL, 0, &Links);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Link, Links);
    Size = Link.Length + sizeof(L"\\" KSP_CREATE_OBJECT_NAME L"\\") + sizeof(*Request);
    Name.Buffer = Link.Length != 0 && Size <= MAXUSHORT ? ExAllocatePoolWithTag(PagedPool, Size, KSP_COM_TAG) : NULL;
    Status = Link.Length == 0 ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_INSUFFICIENT_RESOURCES;
    if (Name.Buffer != NULL)
    {
        Name.Length = 0;
        Name.MaximumLength = (USHORT)Size;
        RtlAppendUnicodeStringToString(&Name, &Link);
        RtlAppendUnicodeToString(&Name, L"\\" KSP_CREATE_OBJECT_NAME L"\\");
        RtlCopyMemory((PUCHAR)Name.Buffer + Name.Length, Request, sizeof(*Request));
        Name.Length += sizeof(*Request);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = IoCreateFile(Handle, GENERIC_READ, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN, 0, NULL, 0,
                              CreateFileTypeNone, NULL, IO_NO_PARAMETER_CHECKING);
        ExFreePoolWithTag(Name.Buffer, KSP_COM_TAG);
    }
    ExFreePool(Links);
    return Status;
}

NTSTATUS
NTAPI
KoCreateInstance(
    _In_ const GUID *ClassId,
    _In_opt_ PVOID UnkOuter,
    _In_ ULONG ClsContext,
    _In_ const GUID *InterfaceId,
    _Outptr_ PVOID *Interface)
{
    KSP_OBJECT_CREATE Request;
    PKSP_COM_CLASS Class;
    NTSTATUS Status;

    PAGED_CODE();
    *Interface = NULL;
    if (ClsContext != KSP_CLSCTX_KERNEL_SERVER)
        return STATUS_INVALID_PARAMETER;
    Class = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Class), KSP_COM_TAG);
    if (Class == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Class->ClassId = Request.ClassId = *ClassId;
    Request.InterfaceId = *InterfaceId;
    Request.UnkOuter = UnkOuter;
    Request.Interface = Interface;
    Status = KspOpenComClass(&Request, &Class->Handle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Class, KSP_COM_TAG);
        return Status;
    }
    ExInterlockedInsertTailList(&KspClasses, &Class->ListEntry, &KspClassesLock);
    return STATUS_SUCCESS;
}

VOID
NTAPI
KoRelease(
    _In_ const GUID *ClassId)
{
    PKSP_COM_CLASS Class, Found = NULL;
    PLIST_ENTRY Current;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&KspClassesLock, &OldIrql);
    for (Current = KspClasses.Flink; Current != &KspClasses && Found == NULL; Current = Current->Flink)
    {
        Class = CONTAINING_RECORD(Current, KSP_COM_CLASS, ListEntry);
        if (IsEqualGUID(&Class->ClassId, ClassId))
            Found = Class;
    }
    if (Found != NULL)
        RemoveEntryList(&Found->ListEntry);
    KeReleaseSpinLock(&KspClassesLock, OldIrql);
    if (Found == NULL)
        return;
    ZwClose(Found->Handle);
    ExFreePoolWithTag(Found, KSP_COM_TAG);
}

/*
 * The base class of objects that can be aggregated, in the layout of the compiler that drivers are built with: the tables of
 * its two base classes first, then its members. Drivers call the members by their decorated names.
 */
typedef struct _KSP_BASE_UNKNOWN KSP_BASE_UNKNOWN, *PKSP_BASE_UNKNOWN;

typedef struct _KSP_NONDELEGATED_TABLE
{
    NTSTATUS (NTAPI *QueryInterface)(_In_ PKSP_BASE_UNKNOWN This, _In_ const GUID *InterfaceId, _Outptr_ PVOID *Interface);
    ULONG (NTAPI *AddRef)(_In_ PKSP_BASE_UNKNOWN This);
    ULONG (NTAPI *Release)(_In_ PKSP_BASE_UNKNOWN This);
    PVOID (KSP_THISCALL *Delete)(_In_ PKSP_BASE_UNKNOWN This, _In_ ULONG Flags);
} KSP_NONDELEGATED_TABLE;

struct _KSP_BASE_UNKNOWN
{
    const KSP_NONDELEGATED_TABLE *NonDelegated;
    const KSAV_UNKNOWN_TABLE *Indirected;
    LONG References;
    BOOLEAN UsingClassId;
    GUID ClassId;
    PVOID Outer;
};

static
PKSP_BASE_UNKNOWN
KspBaseFromIndirected(
    _In_ PVOID This)
{
    return CONTAINING_RECORD(This, KSP_BASE_UNKNOWN, Indirected);
}

ULONG
NTAPI
KspBaseNonDelegatedAddRef(
    _In_ PKSP_BASE_UNKNOWN This)
{
    LONG References = InterlockedIncrement(&This->References);

    ASSERT(References > 0);
    return References;
}

ULONG
NTAPI
KspBaseNonDelegatedRelease(
    _In_ PKSP_BASE_UNKNOWN This)
{
    LONG References = InterlockedDecrement(&This->References);
    BOOLEAN UsingClassId = This->UsingClassId;
    GUID ClassId = This->ClassId;

    ASSERT(References >= 0);
    if (References != 0)
        return References;

    /* An object that is being deleted can take and drop references on itself */
    This->References++;
    This->NonDelegated->Delete(This, 1);
    if (UsingClassId)
        KoRelease(&ClassId);
    return 0;
}

NTSTATUS
NTAPI
KspBaseNonDelegatedQueryInterface(
    _In_ PKSP_BASE_UNKNOWN This,
    _In_ const GUID *InterfaceId,
    _Outptr_result_maybenull_ PVOID *Interface)
{
    *Interface = NULL;
    if (!IsEqualGUID(InterfaceId, &KspIidUnknown))
        return STATUS_NOINTERFACE;
    *Interface = &This->Indirected;
    KspBaseNonDelegatedAddRef(This);
    return STATUS_SUCCESS;
}

ULONG
NTAPI
KspBaseIndirectedAddRef(
    _In_ PVOID This)
{
    PKSP_BASE_UNKNOWN Base = KspBaseFromIndirected(This);

    return Base->NonDelegated->AddRef(Base);
}

ULONG
NTAPI
KspBaseIndirectedRelease(
    _In_ PVOID This)
{
    PKSP_BASE_UNKNOWN Base = KspBaseFromIndirected(This);

    return Base->NonDelegated->Release(Base);
}

NTSTATUS
NTAPI
KspBaseIndirectedQueryInterface(
    _In_ PVOID This,
    _In_ const GUID *InterfaceId,
    _Outptr_result_maybenull_ PVOID *Interface)
{
    PKSP_BASE_UNKNOWN Base = KspBaseFromIndirected(This);

    return Base->NonDelegated->QueryInterface(Base, InterfaceId, Interface);
}

static
PVOID
KSP_THISCALL
KspBaseDelete(
    _In_ PKSP_BASE_UNKNOWN This,
    _In_ ULONG Flags)
{
    if ((Flags & 1) != 0)
        ExFreePool(This);
    return This;
}

DEFINE_THISCALL_WRAPPER(KspBaseDelete, 8)

static const KSP_NONDELEGATED_TABLE KspBaseNonDelegatedTable =
{
    KspBaseNonDelegatedQueryInterface, KspBaseNonDelegatedAddRef, KspBaseNonDelegatedRelease, THISCALL(KspBaseDelete)
};

static const KSAV_UNKNOWN_TABLE KspBaseIndirectedTable =
{
    KspBaseIndirectedQueryInterface, KspBaseIndirectedAddRef, KspBaseIndirectedRelease
};

PKSP_BASE_UNKNOWN
KSP_THISCALL
KspBaseConstruct(
    _Out_ PKSP_BASE_UNKNOWN This,
    _In_opt_ PVOID UnknownOuter)
{
    This->NonDelegated = &KspBaseNonDelegatedTable;
    This->Indirected = &KspBaseIndirectedTable;
    This->References = 0;
    This->UsingClassId = FALSE;
    RtlZeroMemory(&This->ClassId, sizeof(This->ClassId));
    This->Outer = UnknownOuter != NULL ? UnknownOuter : This;
    return This;
}

DEFINE_THISCALL_WRAPPER(KspBaseConstruct, 8)

PKSP_BASE_UNKNOWN
KSP_THISCALL
KspBaseConstructClass(
    _Out_ PKSP_BASE_UNKNOWN This,
    _In_ const GUID *ClassId,
    _In_opt_ PVOID UnknownOuter)
{
    KspBaseConstruct(This, UnknownOuter);
    This->UsingClassId = TRUE;
    This->ClassId = *ClassId;
    return This;
}

DEFINE_THISCALL_WRAPPER(KspBaseConstructClass, 12)

VOID
KSP_THISCALL
KspBaseConstructDefault(
    _Out_ PKSP_BASE_UNKNOWN This)
{
    KspBaseConstruct(This, NULL);
}

DEFINE_THISCALL_WRAPPER(KspBaseConstructDefault, 4)

VOID
KSP_THISCALL
KspBaseDestruct(
    _Inout_ PKSP_BASE_UNKNOWN This)
{
    This->NonDelegated = &KspBaseNonDelegatedTable;
    This->Indirected = &KspBaseIndirectedTable;
}

DEFINE_THISCALL_WRAPPER(KspBaseDestruct, 4)
