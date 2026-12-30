/*
 * PROJECT:     LiberNT Audio Content Rights
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rights of audio streams, and who has to know about them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <ntddk.h>
#include <windef.h>
#include <punknown.h>
#include <ks.h>
#include <ksmedia.h>
#include <initguid.h>
#include <drmk.h>

#define DRMK_TAG 'kmrD'

/* This status has no public name */
#define DRMK_NO_CONTENT ((NTSTATUS)0x800000CD)

/* Content that nobody protects has the identifier zero and is in no list. Other content is a mix, and its parts can go before it does. */
typedef struct _DRMK_CONTENT
{
    LIST_ENTRY ListEntry;
    ULONG ContentId;
    ULONG Round;
    struct _DRMK_CONTENT *Next;
    ULONG PartsCount;
    _Field_size_(PartsCount) ULONG Parts[ANYSIZE_ARRAY];
} DRMK_CONTENT, *PDRMK_CONTENT;

static const GUID DrmkPropertySet = { STATIC_KSPROPSETID_DrmAudioStream };
static KSPIN_LOCK DrmkLock;
static LIST_ENTRY DrmkContents = { &DrmkContents, &DrmkContents };
static ULONG DrmkLastId;
static ULONG DrmkRound;

/* TODO: there is no source of protected content, so nothing has restrictions and the drivers on the way are not authenticated */

NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DllUnload(VOID)
{
    ASSERT(IsListEmpty(&DrmkContents));
    return STATUS_SUCCESS;
}

static
PDRMK_CONTENT
DrmkFindContent(
    _In_ ULONG ContentId)
{
    PDRMK_CONTENT Content;
    PLIST_ENTRY Current;

    for (Current = DrmkContents.Flink; Current != &DrmkContents; Current = Current->Flink)
    {
        Content = CONTAINING_RECORD(Current, DRMK_CONTENT, ListEntry);
        if (Content->ContentId == ContentId)
            return Content;
    }
    return NULL;
}

/* Every part is visited once, however often it is in the mix; FALSE when one of them is gone */
static
_Requires_lock_held_(DrmkLock)
BOOLEAN
DrmkIsComplete(
    _In_ ULONG ContentId)
{
    PDRMK_CONTENT Content, Part, Waiting;
    ULONG i;

    Content = DrmkFindContent(ContentId);
    if (Content == NULL)
        return FALSE;
    DrmkRound++;
    Content->Round = DrmkRound;
    Content->Next = NULL;
    for (Waiting = Content; Waiting != NULL;)
    {
        Content = Waiting;
        Waiting = Content->Next;
        for (i = 0; i < Content->PartsCount; i++)
        {
            if (Content->Parts[i] == 0)
                continue;
            Part = DrmkFindContent(Content->Parts[i]);
            if (Part == NULL)
                return FALSE;
            if (Part->Round == DrmkRound)
                continue;
            Part->Round = DrmkRound;
            Part->Next = Waiting;
            Waiting = Part;
        }
    }
    return TRUE;
}

NTSTATUS
NTAPI
DrmGetContentRights(
    _In_ ULONG ContentId,
    _Out_ PDRMRIGHTS DrmRights)
{
    BOOLEAN Complete;
    KIRQL OldIrql;

    PAGED_CODE();
    RtlZeroMemory(DrmRights, sizeof(*DrmRights));
    if (ContentId == 0)
        return STATUS_SUCCESS;
    KeAcquireSpinLock(&DrmkLock, &OldIrql);
    Complete = DrmkIsComplete(ContentId);
    KeReleaseSpinLock(&DrmkLock, OldIrql);
    return Complete ? STATUS_SUCCESS : DRMK_NO_CONTENT;
}

NTSTATUS
NTAPI
DrmCreateContentMixed(
    _In_reads_(cContentId) PULONG paContentId,
    _In_ ULONG cContentId,
    _Out_ PULONG pMixedContentId)
{
    PDRMK_CONTENT Content;
    KIRQL OldIrql;

    PAGED_CODE();
    if (cContentId == 0 || paContentId == NULL || cContentId > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    Content = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(DRMK_CONTENT, Parts) + cContentId * sizeof(Content->Parts[0]), DRMK_TAG);
    if (Content == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Content->PartsCount = cContentId;
    RtlCopyMemory(Content->Parts, paContentId, cContentId * sizeof(Content->Parts[0]));

    KeAcquireSpinLock(&DrmkLock, &OldIrql);
    Content->Round = DrmkRound;
    do
    {
        Content->ContentId = ++DrmkLastId;
    } while (Content->ContentId == 0 || DrmkFindContent(Content->ContentId) != NULL);
    InsertTailList(&DrmkContents, &Content->ListEntry);
    *pMixedContentId = Content->ContentId;
    KeReleaseSpinLock(&DrmkLock, OldIrql);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DrmDestroyContent(
    _In_ ULONG ContentId)
{
    PDRMK_CONTENT Content;
    KIRQL OldIrql;

    PAGED_CODE();
    if (ContentId == 0)
        return STATUS_SUCCESS;
    KeAcquireSpinLock(&DrmkLock, &OldIrql);
    Content = DrmkFindContent(ContentId);
    if (Content != NULL)
        RemoveEntryList(&Content->ListEntry);
    KeReleaseSpinLock(&DrmkLock, OldIrql);
    if (Content == NULL)
        return DRMK_NO_CONTENT;
    ExFreePoolWithTag(Content, DRMK_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DrmAddContentHandlers(
    _In_ ULONG ContentId,
    _In_reads_(NumHandlers) PVOID *paHandlers,
    _In_ ULONG NumHandlers)
{
    DRMRIGHTS Rights;

    UNREFERENCED_PARAMETER(paHandlers);

    PAGED_CODE();
    return NumHandlers != 0 ? DrmGetContentRights(ContentId, &Rights) : STATUS_SUCCESS;
}

/* Whoever cannot enforce rights only has to refuse content that has some */
static
NTSTATUS
DrmkCheckAnswer(
    _In_ NTSTATUS Status,
    _In_ const DRMRIGHTS *Rights)
{
    if (NT_SUCCESS(Status))
        return STATUS_SUCCESS;
    return Rights->CopyProtect || Rights->DigitalOutputDisable ? STATUS_NOT_IMPLEMENTED : STATUS_SUCCESS;
}

static
VOID
DrmkDescribeRequest(
    _In_opt_ PVOID Context,
    _Out_ PKSP_DRMAUDIOSTREAM_CONTENTID Request)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Property.Set = DrmkPropertySet;
    Request->Property.Id = KSPROPERTY_DRMAUDIOSTREAM_CONTENTID;
    Request->Property.Flags = KSPROPERTY_TYPE_SET;
    Request->Context = Context;
    Request->DrmAddContentHandlers = DrmAddContentHandlers;
    Request->DrmCreateContentMixed = DrmCreateContentMixed;
    Request->DrmDestroyContent = DrmDestroyContent;
    Request->DrmForwardContentToDeviceObject = DrmForwardContentToDeviceObject;
    Request->DrmForwardContentToFileObject = DrmForwardContentToFileObject;
    Request->DrmForwardContentToInterface = DrmForwardContentToInterface;
    Request->DrmGetContentRights = DrmGetContentRights;
}

NTSTATUS
NTAPI
DrmForwardContentToDeviceObject(
    _In_ ULONG ContentId,
    _In_opt_ PVOID Reserved,
    _In_ PCDRMFORWARD DrmForward)
{
    KSDRMAUDIOSTREAM_CONTENTID Content;
    KSP_DRMAUDIOSTREAM_CONTENTID Request;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Reserved);

    Content.ContentId = ContentId;
    Status = DrmGetContentRights(ContentId, &Content.DrmRights);
    if (!NT_SUCCESS(Status))
        return Status;
    DrmkDescribeRequest(DrmForward->Context, &Request);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_KS_PROPERTY, DrmForward->DeviceObject, &Request, sizeof(Request), &Content, sizeof(Content), FALSE,
                                        &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = DrmForward->FileObject;
    Status = IoCallDriver(DrmForward->DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return DrmkCheckAnswer(Status, &Content.DrmRights);
}

NTSTATUS
NTAPI
DrmForwardContentToFileObject(
    _In_ ULONG ContentId,
    _In_ PFILE_OBJECT FileObject)
{
    DRMFORWARD Forward = { 0 };

    PAGED_CODE();
    Forward.DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Forward.FileObject = FileObject;
    Forward.Context = FileObject;
    return DrmForwardContentToDeviceObject(ContentId, NULL, &Forward);
}

NTSTATUS
NTAPI
DrmForwardContentToInterface(
    _In_ ULONG ContentId,
    _In_ PUNKNOWN pUnknown,
    _In_ ULONG NumMethods)
{
    PDRMAUDIOSTREAM Stream;
    DRMRIGHTS Rights;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(NumMethods);

    Status = DrmGetContentRights(ContentId, &Rights);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = pUnknown->lpVtbl->QueryInterface(pUnknown, &IID_IDrmAudioStream, (PVOID *)&Stream);
    if (NT_SUCCESS(Status))
    {
        Status = Stream->lpVtbl->SetContentId(Stream, ContentId, &Rights);
        Stream->lpVtbl->Release(Stream);
    }
    return DrmkCheckAnswer(Status, &Rights);
}
