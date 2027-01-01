/*
 * PROJECT:     LiberNT Multiple UNC Provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Providers and what the parts of the driver call of each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _MUP_H_
#define _MUP_H_

#include <ntifs.h>
#include <ndk/muptypes.h>
#include <section_attribs.h>

#define TAG_MUP ' puM'

typedef enum _MUP_PROVIDER_STATE
{
    MupProviderKnown,
    MupProviderRegistering,
    MupProviderRegistered,
    MupProviderLeaving
} MUP_PROVIDER_STATE;

typedef struct _MUP_PROVIDER
{
    LIST_ENTRY Links;
    LONG References;
    MUP_PROVIDER_STATE State;
    ULONG Order;
    ULONG Flags;
    BOOLEAN LinkCreated;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    UNICODE_STRING DeviceName;
    WCHAR Buffer[ANYSIZE_ARRAY];
} MUP_PROVIDER, *PMUP_PROVIDER;

FORCEINLINE
NTSTATUS
MupCompleteRequest(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}

/* provider.c */

CODE_SEG("INIT")
VOID
MupInitializeProviders(VOID);

NTSTATUS
MupRegisterProvider(
    _In_ PDEVICE_OBJECT MupDevice,
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(Length) PMUP_PROVIDER_REGISTRATION Message,
    _In_ ULONG Length);

VOID
MupDeregisterProvider(
    _In_ PMUP_PROVIDER Provider);

VOID
MupReleaseProvider(
    _In_ PMUP_PROVIDER Provider);

PMUP_PROVIDER
MupAcquireNextProvider(
    _In_opt_ PMUP_PROVIDER Previous);

PMUP_PROVIDER
MupAcquireMailslotProvider(VOID);

PMUP_PROVIDER
MupAcquireLinkedProvider(
    _In_ PCUNICODE_STRING ShortName);

/* forward.c */

CODE_SEG("INIT")
VOID
MupInitializeForwarding(VOID);

PMUP_PROVIDER
MupAcquireForwardedProvider(
    _In_ PFILE_OBJECT FileObject);

NTSTATUS
MupForwardCreate(
    _In_ PMUP_PROVIDER Provider,
    _In_ PIRP Irp);

NTSTATUS
MupCreateThroughLink(
    _In_ PIRP Irp);

NTSTATUS
MupForwardRequest(
    _In_ PIRP Irp);

/* redirect.c */

CODE_SEG("INIT")
VOID
MupInitializeRedirection(VOID);

VOID
MupInvalidatePrefixTable(VOID);

NTSTATUS
MupRedirectCreate(
    _In_ PIRP Irp);

#endif /* _MUP_H_ */
