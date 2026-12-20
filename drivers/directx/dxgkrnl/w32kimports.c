/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Entry points the win32k drivers import from dxgkrnl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dxgkrnl_private.h"

/* FIXME: the fields of the output duplication test control are unknown; four zeroed bytes cover its size */
ULONG g_OutputDuplicationTestControl;

NTSTATUS
__cdecl
DxgkpUnsupportedWin32kImport(VOID)
{
    /* TODO: the win32k imports exported through this routine have no published prototype or behaviour */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkCancelPresents(
    _In_ D3DKMT_CANCEL_PRESENTS *CancelPresents)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(CancelPresents);
    /* TODO: cancel presents once composition surfaces exist; no surface can be named until then */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkConnectDoorbell(
    _In_ D3DKMT_CONNECT_DOORBELL *ConnectDoorbell)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(ConnectDoorbell);
    /* TODO: hardware queue doorbells */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkCreateDoorbell(
    _In_ D3DKMT_CREATE_DOORBELL *CreateDoorbell)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(CreateDoorbell);
    /* TODO: hardware queue doorbells */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkDestroyDoorbell(
    _In_ D3DKMT_DESTROY_DOORBELL *DestroyDoorbell)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DestroyDoorbell);
    /* TODO: hardware queue doorbells */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkNotifyWorkSubmission(
    _In_ D3DKMT_NOTIFY_WORK_SUBMISSION *NotifyWorkSubmission)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(NotifyWorkSubmission);
    /* TODO: user-mode work submission through hardware queue doorbells */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkOutputDuplPresentToHwQueue(
    _In_ CONST D3DKMT_OUTPUTDUPLPRESENTTOHWQUEUE *OutputDuplPresent)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(OutputDuplPresent);
    /* TODO: output duplication presents to hardware queues */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
DxgkNtDxgkRegisterVailProcess(
    _In_ GUID *VailId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(VailId);
    /* TODO: virtualized application processes */
    return STATUS_GRAPHICS_VAIL_STATE_CHANGED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkCreateNativeFence(
    _Inout_ D3DKMT_CREATENATIVEFENCE *CreateNativeFence)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(CreateNativeFence);
    /* FIXME: refuses native fences without validating the device handle first */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkOpenNativeFenceFromNtHandle(
    _Inout_ D3DKMT_OPENNATIVEFENCEFROMNTHANDLE *OpenNativeFence)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(OpenNativeFence);
    /* FIXME: refuses native fences without validating the device handle first */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkSubmitPresentToHwQueue(
    _Inout_ D3DKMT_SUBMITPRESENTTOHWQUEUE *SubmitPresent)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(SubmitPresent);
    /* TODO: capture the caller's present and its nested buffers for DxgkSubmitPresentToHwQueue */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkEnumAdapters3(
    _Inout_ D3DKMT_ENUMADAPTERS3 *EnumAdapters)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(EnumAdapters);
    /* TODO: filtered adapter enumeration */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkGetNativeFenceLogDetail(
    _Inout_ D3DKMT_GETNATIVEFENCELOGDETAIL *LogDetail)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(LogDetail);
    /* TODO: native fence logs; no native fence exists yet */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
DxgkNtDxgkIsFeatureEnabled(
    _Inout_ D3DKMT_ISFEATUREENABLED *IsFeatureEnabled)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(IsFeatureEnabled);
    /* TODO: answer from the same feature table as the D3DKMTIsFeatureEnabled packet */
    return STATUS_NOT_SUPPORTED;
}
