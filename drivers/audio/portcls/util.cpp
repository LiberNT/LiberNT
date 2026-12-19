/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time and content rights
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "portcls.hpp"

extern "C"
NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}

extern "C"
NTSTATUS
NTAPI
DllUnload(VOID)
{
    return STATUS_SUCCESS;
}

PORTCLASSAPI
ULONGLONG
NTAPI
PcGetTimeInterval(
    _In_ ULONGLONG Since)
{
    LARGE_INTEGER Now;

    KeQuerySystemTime(&Now);
    return Now.QuadPart - Since;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcAddContentHandlers(
    _In_ ULONG ContentId,
    _In_reads_(NumHandlers) PVOID *paHandlers,
    _In_ ULONG NumHandlers)
{
    return DrmAddContentHandlers(ContentId, paHandlers, NumHandlers);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcCreateContentMixed(
    _In_reads_(cContentId) PULONG paContentId,
    _In_ ULONG cContentId,
    _Out_ PULONG pMixedContentId)
{
    return DrmCreateContentMixed(paContentId, cContentId, pMixedContentId);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcDestroyContent(
    _In_ ULONG ContentId)
{
    return DrmDestroyContent(ContentId);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcForwardContentToDeviceObject(
    _In_ ULONG ContentId,
    _In_opt_ PVOID Reserved,
    _In_ PCDRMFORWARD DrmForward)
{
    return DrmForwardContentToDeviceObject(ContentId, Reserved, DrmForward);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcForwardContentToFileObject(
    _In_ ULONG ContentId,
    _In_ PFILE_OBJECT FileObject)
{
    return DrmForwardContentToFileObject(ContentId, FileObject);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcForwardContentToInterface(
    _In_ ULONG ContentId,
    _In_ PUNKNOWN pUnknown,
    _In_ ULONG NumMethods)
{
    return DrmForwardContentToInterface(ContentId, pUnknown, NumMethods);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcGetContentRights(
    _In_ ULONG ContentId,
    _Out_ PDRMRIGHTS DrmRights)
{
    return DrmGetContentRights(ContentId, DrmRights);
}
