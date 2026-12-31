/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Broadcast mailslot opens publish CCBs under the CCB list lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/mup/mup.c"
#include <hostrt.h>

static DEVICE_OBJECT MailslotDevice;
static FILE_OBJECT MailslotFileObject;
static ULONG CcbListAcquires;
static ULONG CcbListReleases;
static ULONG CcbListMaxActive;
static ULONG IoCreateFileCalls;
static ULONG ClosedHandles;

BOOLEAN
NTAPI
ExAcquireResourceExclusiveLite(
    _Inout_ PERESOURCE Resource,
    _In_ BOOLEAN Wait)
{
    (void)Wait;
    if (Resource->ActiveCount != 0)
        HostFail("resource %p acquired recursively in the single-threaded broadcast test", (PVOID)Resource);
    Resource->ActiveCount++;
    if (Resource == &MupCcbListLock)
    {
        CcbListAcquires++;
        if (Resource->ActiveCount > CcbListMaxActive)
            CcbListMaxActive = Resource->ActiveCount;
    }
    return TRUE;
}

VOID
NTAPI
ExReleaseResourceLite(
    _Inout_ PERESOURCE Resource)
{
    if (Resource->ActiveCount == 0)
        HostFail("resource %p released while free", (PVOID)Resource);
    if (Resource == &MupCcbListLock)
        CcbListReleases++;
    Resource->ActiveCount--;
}

NTSTATUS
NTAPI
IoCreateFile(
    _Out_ PHANDLE FileHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_opt_ PLARGE_INTEGER AllocationSize,
    _In_ ULONG FileAttributes,
    _In_ ULONG ShareAccess,
    _In_ ULONG Disposition,
    _In_ ULONG CreateOptions,
    _In_opt_ PVOID EaBuffer,
    _In_ ULONG EaLength,
    _In_ CREATE_FILE_TYPE CreateFileType,
    _In_opt_ PVOID InternalParameters,
    _In_ ULONG Options)
{
    (void)DesiredAccess;
    (void)ObjectAttributes;
    (void)AllocationSize;
    (void)FileAttributes;
    (void)ShareAccess;
    (void)Disposition;
    (void)CreateOptions;
    (void)EaBuffer;
    (void)EaLength;
    (void)CreateFileType;
    (void)InternalParameters;
    (void)Options;

    IoCreateFileCalls++;
    *FileHandle = (HANDLE)(ULONG_PTR)0x100;
    IoStatusBlock->Status = STATUS_SUCCESS;
    IoStatusBlock->Information = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ObReferenceObjectByHandle(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_TYPE ObjectType,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PVOID *Object,
    _Out_opt_ POBJECT_HANDLE_INFORMATION HandleInformation)
{
    (void)DesiredAccess;
    (void)ObjectType;
    (void)AccessMode;
    (void)HandleInformation;

    if (Handle != (HANDLE)(ULONG_PTR)0x100)
        return STATUS_INVALID_HANDLE;
    *Object = &MailslotFileObject;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ZwClose(
    _In_ HANDLE Handle)
{
    if (Handle == (HANDLE)(ULONG_PTR)0x100)
        ClosedHandles++;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT
NTAPI
IoGetRelatedDeviceObject(
    _In_ PFILE_OBJECT FileObject)
{
    HOST_CHECK(FileObject == &MailslotFileObject);
    return &MailslotDevice;
}

static
VOID
InitUnicodeStringLiteral(
    _Out_ PUNICODE_STRING String,
    _In_ PWCHAR Literal,
    _In_ ULONG Characters)
{
    String->Buffer = Literal;
    String->Length = (USHORT)(Characters * sizeof(WCHAR));
    String->MaximumLength = String->Length;
}

int main(void)
{
    static WCHAR ProviderNameBuffer[] = L"\\Device\\MailslotTest";
    static WCHAR OpenNameBuffer[] = L"\\Mailslot\\Test";
    static MUP_UNC Provider;
    static FILE_OBJECT OpenFileObject;
    static IO_SECURITY_CONTEXT SecurityContext;
    IO_STACK_LOCATION *Stack;
    UNICODE_STRING ProviderName;
    UNICODE_STRING OpenName;
    NTSTATUS Status;
    PMUP_FCB Fcb;
    PIRP Irp;

    memset(&MupGlobalLock, 0, sizeof(MupGlobalLock));
    memset(&MupCcbListLock, 0, sizeof(MupCcbListLock));
    InitializeListHead(&MupProviderList);

    InitUnicodeStringLiteral(&ProviderName, ProviderNameBuffer, ARRAYSIZE(ProviderNameBuffer) - 1);
    InitUnicodeStringLiteral(&OpenName, OpenNameBuffer, ARRAYSIZE(OpenNameBuffer) - 1);

    RtlZeroMemory(&Provider, sizeof(Provider));
    Provider.NodeReferences = 1;
    Provider.MailslotsSupported = TRUE;
    Provider.DeviceName = ProviderName;
    InsertTailList(&MupProviderList, &Provider.ProviderListEntry);

    RtlZeroMemory(&OpenFileObject, sizeof(OpenFileObject));
    OpenFileObject.FileName = OpenName;

    Irp = IoAllocateIrp(1, FALSE);
    HOST_CHECK(Irp != NULL);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &OpenFileObject;
    Stack->Parameters.Create.SecurityContext = &SecurityContext;

    Status = BroadcastOpen(Irp);

    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(IoCreateFileCalls == 1);
    HOST_CHECK(ClosedHandles == 1);
    HOST_CHECK(OpenFileObject.FsContext != NULL);
    Fcb = (PMUP_FCB)OpenFileObject.FsContext;
    HOST_CHECK(!IsListEmpty(&Fcb->CcbList));
    HOST_CHECK(CcbListAcquires == 1);
    HOST_CHECK(CcbListReleases == 1);
    HOST_CHECK(CcbListMaxActive == 1);
    HOST_CHECK(MupGlobalLock.ActiveCount == 0);
    HOST_CHECK(MupCcbListLock.ActiveCount == 0);

    return HOST_CHECK_DONE();
}
