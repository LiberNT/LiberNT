/*
 * PROJECT:     LiberNT Filter Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Callback data parameters and helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "fltmgr.h"

#define NDEBUG
#include <debug.h>

#define FLTP_METHOD(Code) ((Code) & 3)

NTSTATUS
FltpDecodeParameters(
    _In_ PFLT_IO_PARAMETER_BLOCK Iopb,
    _In_ FLT_PARAMETERS *Parameters,
    _Out_ PMDL **MdlAddressPointer,
    _Out_ PVOID **Buffer,
    _Out_ PULONG *Length,
    _Out_opt_ LOCK_OPERATION *DesiredAccess)
{
    LOCK_OPERATION Access = IoReadAccess;
    PMDL *Mdl = NULL;
    PVOID *Buf = NULL;
    PULONG Len = NULL;

    switch (Iopb->MajorFunction)
    {
        case IRP_MJ_CREATE:
            Buf = &Parameters->Create.EaBuffer;
            Len = &Parameters->Create.EaLength;
            break;

        case IRP_MJ_READ:
            Mdl = &Parameters->Read.MdlAddress;
            Buf = &Parameters->Read.ReadBuffer;
            Len = &Parameters->Read.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_WRITE:
            Mdl = &Parameters->Write.MdlAddress;
            Buf = &Parameters->Write.WriteBuffer;
            Len = &Parameters->Write.Length;
            break;

        case IRP_MJ_QUERY_INFORMATION:
            Buf = &Parameters->QueryFileInformation.InfoBuffer;
            Len = &Parameters->QueryFileInformation.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_SET_INFORMATION:
            Buf = &Parameters->SetFileInformation.InfoBuffer;
            Len = &Parameters->SetFileInformation.Length;
            break;

        case IRP_MJ_QUERY_EA:
            Mdl = &Parameters->QueryEa.MdlAddress;
            Buf = &Parameters->QueryEa.EaBuffer;
            Len = &Parameters->QueryEa.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_SET_EA:
            Mdl = &Parameters->SetEa.MdlAddress;
            Buf = &Parameters->SetEa.EaBuffer;
            Len = &Parameters->SetEa.Length;
            break;

        case IRP_MJ_QUERY_VOLUME_INFORMATION:
            Buf = &Parameters->QueryVolumeInformation.VolumeBuffer;
            Len = &Parameters->QueryVolumeInformation.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_SET_VOLUME_INFORMATION:
            Buf = &Parameters->SetVolumeInformation.VolumeBuffer;
            Len = &Parameters->SetVolumeInformation.Length;
            break;

        case IRP_MJ_DIRECTORY_CONTROL:
            if (Iopb->MinorFunction != IRP_MN_QUERY_DIRECTORY &&
                Iopb->MinorFunction != IRP_MN_NOTIFY_CHANGE_DIRECTORY &&
                Iopb->MinorFunction != IRP_MN_NOTIFY_CHANGE_DIRECTORY_EX)
            {
                break;
            }
            Mdl = &Parameters->DirectoryControl.QueryDirectory.MdlAddress;
            Buf = &Parameters->DirectoryControl.QueryDirectory.DirectoryBuffer;
            Len = &Parameters->DirectoryControl.QueryDirectory.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_FILE_SYSTEM_CONTROL:
            if (Iopb->MinorFunction != IRP_MN_USER_FS_REQUEST && Iopb->MinorFunction != IRP_MN_KERNEL_CALL)
            {
                break;
            }
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            Len = &Parameters->DeviceIoControl.Common.OutputBufferLength;
            switch (FLTP_METHOD(Parameters->DeviceIoControl.Common.IoControlCode))
            {
                case METHOD_BUFFERED:
                    Buf = &Parameters->DeviceIoControl.Buffered.SystemBuffer;
                    Access = IoWriteAccess;
                    break;

                case METHOD_IN_DIRECT:
                    Mdl = &Parameters->DeviceIoControl.Direct.OutputMdlAddress;
                    Buf = &Parameters->DeviceIoControl.Direct.OutputBuffer;
                    break;

                case METHOD_OUT_DIRECT:
                    Mdl = &Parameters->DeviceIoControl.Direct.OutputMdlAddress;
                    Buf = &Parameters->DeviceIoControl.Direct.OutputBuffer;
                    Access = IoWriteAccess;
                    break;

                default:
                    Mdl = &Parameters->DeviceIoControl.Neither.OutputMdlAddress;
                    Buf = &Parameters->DeviceIoControl.Neither.OutputBuffer;
                    Access = IoWriteAccess;
                    break;
            }
            break;

        case IRP_MJ_QUERY_SECURITY:
            Mdl = &Parameters->QuerySecurity.MdlAddress;
            Buf = &Parameters->QuerySecurity.SecurityBuffer;
            Len = &Parameters->QuerySecurity.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_SET_SECURITY:
            Buf = (PVOID *)&Parameters->SetSecurity.SecurityDescriptor;
            break;

        case IRP_MJ_QUERY_QUOTA:
            Mdl = &Parameters->QueryQuota.MdlAddress;
            Buf = &Parameters->QueryQuota.QuotaBuffer;
            Len = &Parameters->QueryQuota.Length;
            Access = IoWriteAccess;
            break;

        case IRP_MJ_SET_QUOTA:
            Mdl = &Parameters->SetQuota.MdlAddress;
            Buf = &Parameters->SetQuota.QuotaBuffer;
            Len = &Parameters->SetQuota.Length;
            break;

        default:
            break;
    }

    *MdlAddressPointer = Mdl;
    *Buffer = Buf;
    *Length = Len;
    if (DesiredAccess != NULL)
    {
        *DesiredAccess = Access;
    }

    return (Buf != NULL) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
FLTAPI
FltDecodeParameters(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _Outptr_opt_ PMDL **MdlAddressPointer,
    _Outptr_opt_result_bytebuffer_(**Length) PVOID **Buffer,
    _Outptr_opt_ PULONG *Length,
    _Out_opt_ LOCK_OPERATION *DesiredAccess)
{
    PMDL *Mdl;
    PVOID *Buf;
    PULONG Len;
    NTSTATUS Status;

    Status = FltpDecodeParameters(CallbackData->Iopb,
                                  &CallbackData->Iopb->Parameters,
                                  &Mdl,
                                  &Buf,
                                  &Len,
                                  DesiredAccess);
    if (MdlAddressPointer != NULL)
    {
        *MdlAddressPointer = Mdl;
    }
    if (Buffer != NULL)
    {
        *Buffer = Buf;
    }
    if (Length != NULL)
    {
        *Length = Len;
    }
    return Status;
}

static
BOOLEAN
FltpUsesSystemBuffer(
    _In_ PIRP Irp,
    _In_ UCHAR MajorFunction)
{
    switch (MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_QUERY_INFORMATION:
        case IRP_MJ_SET_INFORMATION:
        case IRP_MJ_QUERY_VOLUME_INFORMATION:
        case IRP_MJ_SET_VOLUME_INFORMATION:
        case IRP_MJ_SET_EA:
        case IRP_MJ_SET_QUOTA:
            return TRUE;

        case IRP_MJ_READ:
        case IRP_MJ_WRITE:
        case IRP_MJ_DIRECTORY_CONTROL:
        case IRP_MJ_QUERY_EA:
        case IRP_MJ_QUERY_QUOTA:
            return (Irp->Flags & IRP_BUFFERED_IO) != 0;

        default:
            return FALSE;
    }
}

VOID
FltpIrpToParameters(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack,
    _Inout_ PFLT_CALLBACK_DATA Data)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = Data->Iopb;
    FLT_PARAMETERS *Parameters = &Iopb->Parameters;
    PMDL *Mdl;
    PVOID *Buffer;
    PULONG Length;

    RtlZeroMemory(Parameters, sizeof(*Parameters));
    Parameters->Others.Argument1 = Stack->Parameters.Others.Argument1;
    Parameters->Others.Argument2 = Stack->Parameters.Others.Argument2;
    Parameters->Others.Argument3 = Stack->Parameters.Others.Argument3;
    Parameters->Others.Argument4 = Stack->Parameters.Others.Argument4;

    switch (Iopb->MajorFunction)
    {
        case IRP_MJ_CREATE:
            Parameters->Create.EaBuffer = Irp->AssociatedIrp.SystemBuffer;
            Parameters->Create.AllocationSize = Irp->Overlay.AllocationSize;
            Data->Flags |= FLTFL_CALLBACK_DATA_SYSTEM_BUFFER;
            return;

        case IRP_MJ_FILE_SYSTEM_CONTROL:
            if (Iopb->MinorFunction != IRP_MN_USER_FS_REQUEST && Iopb->MinorFunction != IRP_MN_KERNEL_CALL)
            {
                return;
            }
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            switch (FLTP_METHOD(Stack->Parameters.DeviceIoControl.IoControlCode))
            {
                case METHOD_BUFFERED:
                    Parameters->DeviceIoControl.Buffered.SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
                    Data->Flags |= FLTFL_CALLBACK_DATA_SYSTEM_BUFFER;
                    break;

                case METHOD_IN_DIRECT:
                case METHOD_OUT_DIRECT:
                    Parameters->DeviceIoControl.Direct.InputSystemBuffer = Irp->AssociatedIrp.SystemBuffer;
                    Parameters->DeviceIoControl.Direct.OutputBuffer =
                        Irp->MdlAddress ? MmGetMdlVirtualAddress(Irp->MdlAddress) : NULL;
                    Parameters->DeviceIoControl.Direct.OutputMdlAddress = Irp->MdlAddress;
                    break;

                default:
                    Parameters->DeviceIoControl.Neither.InputBuffer =
                        Stack->Parameters.DeviceIoControl.Type3InputBuffer;
                    Parameters->DeviceIoControl.Neither.OutputBuffer = Irp->UserBuffer;
                    Parameters->DeviceIoControl.Neither.OutputMdlAddress = Irp->MdlAddress;
                    break;
            }
            return;

        case IRP_MJ_LOCK_CONTROL:
            Parameters->LockControl.ProcessId = IoGetRequestorProcess(Irp);
            Parameters->LockControl.FailImmediately = BooleanFlagOn(Stack->Flags, SL_FAIL_IMMEDIATELY);
            Parameters->LockControl.ExclusiveLock = BooleanFlagOn(Stack->Flags, SL_EXCLUSIVE_LOCK);
            return;

        default:
            break;
    }

    if (!NT_SUCCESS(FltpDecodeParameters(Iopb, Parameters, &Mdl, &Buffer, &Length, NULL)))
    {
        return;
    }

    if (Iopb->MajorFunction == IRP_MJ_SET_SECURITY)
    {
        return;
    }

    if (FltpUsesSystemBuffer(Irp, Iopb->MajorFunction))
    {
        *Buffer = Irp->AssociatedIrp.SystemBuffer;
        Data->Flags |= FLTFL_CALLBACK_DATA_SYSTEM_BUFFER;
    }
    else
    {
        *Buffer = Irp->UserBuffer;
    }

    if (Mdl != NULL)
    {
        *Mdl = Irp->MdlAddress;
    }
}

VOID
FltpParametersToIrp(
    _Inout_ PFLTP_IRP_CTRL IrpCtrl,
    _Inout_ PIRP Irp,
    _Inout_ PIO_STACK_LOCATION Stack)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = &IrpCtrl->Iopb;
    FLT_PARAMETERS *Parameters = &Iopb->Parameters;
    PMDL NewMdl = Irp->MdlAddress;
    PVOID NewUser = Irp->UserBuffer;
    PVOID NewSystem = Irp->AssociatedIrp.SystemBuffer;
    PMDL *Mdl;
    PVOID *Buffer;
    PULONG Length;

    Stack->Parameters.Others.Argument1 = Parameters->Others.Argument1;
    Stack->Parameters.Others.Argument2 = Parameters->Others.Argument2;
    Stack->Parameters.Others.Argument3 = Parameters->Others.Argument3;
    Stack->Parameters.Others.Argument4 = Parameters->Others.Argument4;
    Stack->FileObject = Iopb->TargetFileObject;
    Stack->Flags = Iopb->OperationFlags;

    switch (Iopb->MajorFunction)
    {
        case IRP_MJ_CREATE:
            NewSystem = Parameters->Create.EaBuffer;
            Irp->Overlay.AllocationSize = Parameters->Create.AllocationSize;
            break;

        case IRP_MJ_FILE_SYSTEM_CONTROL:
            if (Iopb->MinorFunction != IRP_MN_USER_FS_REQUEST && Iopb->MinorFunction != IRP_MN_KERNEL_CALL)
            {
                break;
            }
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            switch (FLTP_METHOD(Parameters->DeviceIoControl.Common.IoControlCode))
            {
                case METHOD_BUFFERED:
                    NewSystem = Parameters->DeviceIoControl.Buffered.SystemBuffer;
                    break;

                case METHOD_IN_DIRECT:
                case METHOD_OUT_DIRECT:
                    NewSystem = Parameters->DeviceIoControl.Direct.InputSystemBuffer;
                    NewMdl = Parameters->DeviceIoControl.Direct.OutputMdlAddress;
                    break;

                default:
                    Stack->Parameters.DeviceIoControl.Type3InputBuffer =
                        Parameters->DeviceIoControl.Neither.InputBuffer;
                    NewUser = Parameters->DeviceIoControl.Neither.OutputBuffer;
                    NewMdl = Parameters->DeviceIoControl.Neither.OutputMdlAddress;
                    break;
            }
            break;

        case IRP_MJ_SET_SECURITY:
            break;

        default:
            if (!NT_SUCCESS(FltpDecodeParameters(Iopb, Parameters, &Mdl, &Buffer, &Length, NULL)))
            {
                break;
            }
            if (FltpUsesSystemBuffer(Irp, Iopb->MajorFunction))
            {
                NewSystem = *Buffer;
            }
            else
            {
                NewUser = *Buffer;
            }
            if (Mdl != NULL)
            {
                NewMdl = *Mdl;
            }
            break;
    }

    if (NewMdl != Irp->MdlAddress || NewUser != Irp->UserBuffer || NewSystem != Irp->AssociatedIrp.SystemBuffer)
    {
        IrpCtrl->Flags |= FLTP_IRPCTRL_SWAPPED;
        Irp->MdlAddress = NewMdl;
        Irp->UserBuffer = NewUser;
        Irp->AssociatedIrp.SystemBuffer = NewSystem;
    }
}

VOID
FLTAPI
FltSetCallbackDataDirty(
    _Inout_ PFLT_CALLBACK_DATA Data)
{
    Data->Flags |= FLTFL_CALLBACK_DATA_DIRTY;
}

VOID
FLTAPI
FltClearCallbackDataDirty(
    _Inout_ PFLT_CALLBACK_DATA Data)
{
    Data->Flags &= ~FLTFL_CALLBACK_DATA_DIRTY;
}

BOOLEAN
FLTAPI
FltIsCallbackDataDirty(
    _In_ PFLT_CALLBACK_DATA Data)
{
    return (Data->Flags & FLTFL_CALLBACK_DATA_DIRTY) != 0;
}

BOOLEAN
FLTAPI
FltIsOperationSynchronous(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = CallbackData->Iopb;

    if (!(CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION))
    {
        return TRUE;
    }

    if (Iopb->IrpFlags & IRP_PAGING_IO)
    {
        return (Iopb->IrpFlags & IRP_SYNCHRONOUS_PAGING_IO) != 0;
    }

    if (Iopb->IrpFlags & (IRP_SYNCHRONOUS_API | IRP_SYNCHRONOUS_PAGING_IO))
    {
        return TRUE;
    }

    if (Iopb->TargetFileObject != NULL && (Iopb->TargetFileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        return TRUE;
    }

    if ((Iopb->MajorFunction == IRP_MJ_DEVICE_CONTROL ||
         Iopb->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL ||
         (Iopb->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL &&
          (Iopb->MinorFunction == IRP_MN_USER_FS_REQUEST || Iopb->MinorFunction == IRP_MN_KERNEL_CALL))) &&
        FLTP_METHOD(Iopb->Parameters.DeviceIoControl.Common.IoControlCode) == METHOD_BUFFERED)
    {
        return TRUE;
    }

    return FALSE;
}

PEPROCESS
FLTAPI
FltGetRequestorProcess(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);

    if ((CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) && IrpCtrl->Irp != NULL)
    {
        return IoGetRequestorProcess(IrpCtrl->Irp);
    }

    if (CallbackData->Thread != NULL)
    {
        return IoThreadToProcess(CallbackData->Thread);
    }

    return PsGetCurrentProcess();
}

ULONG
FLTAPI
FltGetRequestorProcessId(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    return HandleToUlong(PsGetProcessId(FltGetRequestorProcess(CallbackData)));
}

HANDLE
FLTAPI
FltGetRequestorProcessIdEx(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    return PsGetProcessId(FltGetRequestorProcess(CallbackData));
}

NTSTATUS
FLTAPI
FltGetRequestorSessionId(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _Out_ PULONG SessionId)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);

    if ((CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) && IrpCtrl->Irp != NULL)
    {
        return IoGetRequestorSessionId(IrpCtrl->Irp, SessionId);
    }

    *SessionId = PsGetProcessSessionId(FltGetRequestorProcess(CallbackData));
    return STATUS_SUCCESS;
}

BOOLEAN
FLTAPI
FltIs32bitProcess(
    _In_opt_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLTP_IRP_CTRL IrpCtrl;

    if (FltGlobals.Is32bitProcess == NULL)
    {
        return TRUE;
    }

    if (CallbackData != NULL)
    {
        IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);
        if ((CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) && IrpCtrl->Irp != NULL)
        {
            return FltGlobals.Is32bitProcess(IrpCtrl->Irp);
        }
    }

    return FltGlobals.Is32bitProcess(NULL);
}

PCHAR
FLTAPI
FltGetIrpName(
    _In_ UCHAR IrpMajorCode)
{
    static CONST PCHAR Names[] =
    {
        "IRP_MJ_CREATE", "IRP_MJ_CREATE_NAMED_PIPE", "IRP_MJ_CLOSE", "IRP_MJ_READ", "IRP_MJ_WRITE",
        "IRP_MJ_QUERY_INFORMATION", "IRP_MJ_SET_INFORMATION", "IRP_MJ_QUERY_EA", "IRP_MJ_SET_EA",
        "IRP_MJ_FLUSH_BUFFERS", "IRP_MJ_QUERY_VOLUME_INFORMATION", "IRP_MJ_SET_VOLUME_INFORMATION",
        "IRP_MJ_DIRECTORY_CONTROL", "IRP_MJ_FILE_SYSTEM_CONTROL", "IRP_MJ_DEVICE_CONTROL",
        "IRP_MJ_INTERNAL_DEVICE_CONTROL", "IRP_MJ_SHUTDOWN", "IRP_MJ_LOCK_CONTROL", "IRP_MJ_CLEANUP",
        "IRP_MJ_CREATE_MAILSLOT", "IRP_MJ_QUERY_SECURITY", "IRP_MJ_SET_SECURITY", "IRP_MJ_POWER",
        "IRP_MJ_SYSTEM_CONTROL", "IRP_MJ_DEVICE_CHANGE", "IRP_MJ_QUERY_QUOTA", "IRP_MJ_SET_QUOTA",
        "IRP_MJ_PNP"
    };

    if (IrpMajorCode < RTL_NUMBER_OF(Names))
    {
        return Names[IrpMajorCode];
    }

    switch (IrpMajorCode)
    {
        case IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION: return "IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION";
        case IRP_MJ_RELEASE_FOR_SECTION_SYNCHRONIZATION: return "IRP_MJ_RELEASE_FOR_SECTION_SYNCHRONIZATION";
        case IRP_MJ_ACQUIRE_FOR_MOD_WRITE: return "IRP_MJ_ACQUIRE_FOR_MOD_WRITE";
        case IRP_MJ_RELEASE_FOR_MOD_WRITE: return "IRP_MJ_RELEASE_FOR_MOD_WRITE";
        case IRP_MJ_ACQUIRE_FOR_CC_FLUSH: return "IRP_MJ_ACQUIRE_FOR_CC_FLUSH";
        case IRP_MJ_RELEASE_FOR_CC_FLUSH: return "IRP_MJ_RELEASE_FOR_CC_FLUSH";
        case IRP_MJ_FAST_IO_CHECK_IF_POSSIBLE: return "IRP_MJ_FAST_IO_CHECK_IF_POSSIBLE";
        case IRP_MJ_NETWORK_QUERY_OPEN: return "IRP_MJ_NETWORK_QUERY_OPEN";
        case IRP_MJ_MDL_READ: return "IRP_MJ_MDL_READ";
        case IRP_MJ_MDL_READ_COMPLETE: return "IRP_MJ_MDL_READ_COMPLETE";
        case IRP_MJ_PREPARE_MDL_WRITE: return "IRP_MJ_PREPARE_MDL_WRITE";
        case IRP_MJ_MDL_WRITE_COMPLETE: return "IRP_MJ_MDL_WRITE_COMPLETE";
        case IRP_MJ_VOLUME_MOUNT: return "IRP_MJ_VOLUME_MOUNT";
        case IRP_MJ_VOLUME_DISMOUNT: return "IRP_MJ_VOLUME_DISMOUNT";
        default: return "*** Unknown Operation ***";
    }
}

NTSTATUS
FLTAPI
FltLockUserBuffer(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = CallbackData->Iopb;
    PEPROCESS Process;
    KAPC_STATE ApcState;
    LOCK_OPERATION Access;
    PMDL *MdlPointer, Mdl;
    PVOID *Buffer;
    PULONG Length;
    NTSTATUS Status;
    BOOLEAN Attached = FALSE;

    Status = FltpDecodeParameters(Iopb, &Iopb->Parameters, &MdlPointer, &Buffer, &Length, &Access);
    if (!NT_SUCCESS(Status) || MdlPointer == NULL || Length == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if ((Iopb->MajorFunction == IRP_MJ_READ || Iopb->MajorFunction == IRP_MJ_WRITE) &&
        (Iopb->MinorFunction & IRP_MN_MDL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (*MdlPointer != NULL)
    {
        return STATUS_SUCCESS;
    }
    if (*Buffer == NULL || *Length == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Mdl = IoAllocateMdl(*Buffer, *Length, FALSE, FALSE, NULL);
    if (Mdl == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if ((CallbackData->Flags & FLTFL_CALLBACK_DATA_SYSTEM_BUFFER) || (ULONG_PTR)*Buffer > (ULONG_PTR)MM_HIGHEST_USER_ADDRESS)
    {
        MmBuildMdlForNonPagedPool(Mdl);
    }
    else
    {
        Process = FltGetRequestorProcess(CallbackData);
        if (Process != PsGetCurrentProcess())
        {
            KeStackAttachProcess((PKPROCESS)Process, &ApcState);
            Attached = TRUE;
        }

        _SEH2_TRY
        {
            MmProbeAndLockPages(Mdl, CallbackData->RequestorMode, Access);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (Attached)
        {
            KeUnstackDetachProcess(&ApcState);
        }

        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Mdl);
            return Status;
        }
    }

    *MdlPointer = Mdl;
    if (!(CallbackData->Flags & FLTFL_CALLBACK_DATA_POST_OPERATION))
    {
        CallbackData->Flags |= FLTFL_CALLBACK_DATA_DIRTY;
    }
    return STATUS_SUCCESS;
}

PMDL
FASTCALL
FltGetSwappedBufferMdlAddress(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);

    if (!(CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) ||
        IrpCtrl->CurrentNode == NULL ||
        !IrpCtrl->CurrentNode->Swapped)
    {
        return NULL;
    }

    return IrpCtrl->LowerMdl;
}

VOID
FASTCALL
FltRetainSwappedBufferMdlAddress(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    FLTP_DATA_TO_IRP_CTRL(CallbackData)->RetainMdl = TRUE;
}

PVOID
FLTAPI
FltGetNewSystemBufferAddress(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    if (!(CallbackData->Flags & FLTFL_CALLBACK_DATA_NEW_SYSTEM_BUFFER))
    {
        return NULL;
    }

    return FLTP_DATA_TO_IRP_CTRL(CallbackData)->NewSystemBuffer;
}

NTSTATUS
FLTAPI
FltRequestOperationStatusCallback(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ PFLT_GET_OPERATION_STATUS_CALLBACK CallbackRoutine,
    _In_opt_ PVOID RequesterContext)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(Data);
    PFLTP_STATUS_CALLBACK Callback;
    PFLT_INSTANCE Instance = Data->Iopb->TargetInstance;

    if (!(Data->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) ||
        (Data->Flags & FLTFL_CALLBACK_DATA_POST_OPERATION) ||
        Data->Iopb->MajorFunction == IRP_MJ_CLOSE ||
        Instance == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Callback = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Callback), FLT_TAG_IRP_CTRL);
    if (Callback == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (!ExAcquireRundownProtection(&Instance->Base.RundownRef))
    {
        ExFreePoolWithTag(Callback, FLT_TAG_IRP_CTRL);
        return STATUS_FLT_DELETING_OBJECT;
    }

    Callback->Instance = Instance;
    Callback->Callback = CallbackRoutine;
    Callback->RequesterContext = RequesterContext;
    Callback->Iopb = *Data->Iopb;
    Callback->Next = IrpCtrl->StatusCallbacks;
    IrpCtrl->StatusCallbacks = Callback;
    return STATUS_SUCCESS;
}

typedef struct _FLTP_SAFE_POST_CONTEXT
{
    WORK_QUEUE_ITEM WorkItem;
    PFLT_CALLBACK_DATA Data;
    FLTP_RELATED_OBJECTS FltObjects;
    PVOID CompletionContext;
    FLT_POST_OPERATION_FLAGS Flags;
    PFLT_POST_OPERATION_CALLBACK SafePostCallback;
} FLTP_SAFE_POST_CONTEXT, *PFLTP_SAFE_POST_CONTEXT;

static
VOID
NTAPI
FltpSafePostWorker(
    _In_ PVOID Parameter)
{
    PFLTP_SAFE_POST_CONTEXT Context = Parameter;
    FLT_POSTOP_CALLBACK_STATUS Status;

    Status = Context->SafePostCallback(Context->Data,
                                       (PCFLT_RELATED_OBJECTS)&Context->FltObjects,
                                       Context->CompletionContext,
                                       Context->Flags);
    if (Status != FLT_POSTOP_MORE_PROCESSING_REQUIRED)
    {
        FltCompletePendedPostOperation(Context->Data);
    }

    ExFreePoolWithTag(Context, FLT_TAG_WORK);
}

BOOLEAN
FLTAPI
FltDoCompletionProcessingWhenSafe(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PVOID CompletionContext,
    _In_ FLT_POST_OPERATION_FLAGS Flags,
    _In_ PFLT_POST_OPERATION_CALLBACK SafePostCallback,
    _Out_ PFLT_POSTOP_CALLBACK_STATUS RetPostOperationStatus)
{
    PFLTP_SAFE_POST_CONTEXT Context;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        *RetPostOperationStatus = SafePostCallback(Data, FltObjects, CompletionContext, Flags);
        return TRUE;
    }

    *RetPostOperationStatus = FLT_POSTOP_FINISHED_PROCESSING;

    if (!(Data->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) ||
        (Data->Iopb->IrpFlags & (IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO)) ||
        (Flags & FLTFL_POST_OPERATION_DRAINING))
    {
        return FALSE;
    }

    Context = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Context), FLT_TAG_WORK);
    if (Context == NULL)
    {
        return FALSE;
    }

    Context->Data = Data;
    RtlCopyMemory(&Context->FltObjects, FltObjects, sizeof(Context->FltObjects));
    Context->CompletionContext = CompletionContext;
    Context->Flags = Flags;
    Context->SafePostCallback = SafePostCallback;
    ExInitializeWorkItem(&Context->WorkItem, FltpSafePostWorker, Context);
    ExQueueWorkItem(&Context->WorkItem, DelayedWorkQueue);

    *RetPostOperationStatus = FLT_POSTOP_MORE_PROCESSING_REQUIRED;
    return TRUE;
}

BOOLEAN
FLTAPI
FltIsIoCanceled(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);

    return (CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION) &&
           IrpCtrl->Irp != NULL &&
           IrpCtrl->Irp->Cancel;
}

static
PIRP
FltpIrpOfCallbackData(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    if (!(CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION))
        return NULL;
    return FLTP_DATA_TO_IRP_CTRL(CallbackData)->Irp;
}

static
IO_PRIORITY_HINT
FltpRetrievePriorityHint(
    _In_opt_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PETHREAD Thread)
{
    IO_PRIORITY_INFO Info;

    IoInitializePriorityInfo(&Info);
    if (!NT_SUCCESS(IoRetrievePriorityInfo(Irp, FileObject, Thread, &Info)))
        return IoPriorityNormal;
    return Info.IoPriority;
}

NTSTATUS
FLTAPI
FltGetActivityIdCallbackData(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _Out_ LPGUID Guid)
{
    PIRP Irp = FltpIrpOfCallbackData(CallbackData);

    if (Irp == NULL)
        return STATUS_NOT_SUPPORTED;
    return IoGetActivityIdIrp(Irp, Guid);
}

NTSTATUS
FLTAPI
FltSetActivityIdCallbackData(
    _Inout_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ LPCGUID Guid)
{
    PIRP Irp = FltpIrpOfCallbackData(CallbackData);

    if (Irp == NULL)
        return STATUS_NOT_SUPPORTED;
    return IoSetActivityIdIrp(Irp, Guid);
}

NTSTATUS
FLTAPI
FltPropagateActivityIdToThread(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _Inout_ LPGUID PropagateId,
    _Outptr_ LPCGUID *OriginalId)
{
    PIRP Irp = FltpIrpOfCallbackData(CallbackData);

    if (Irp == NULL)
        return STATUS_NOT_SUPPORTED;
    return IoPropagateActivityIdToThread(Irp, PropagateId, OriginalId);
}

IO_PRIORITY_HINT
FLTAPI
FltGetIoPriorityHint(
    _In_ PFLT_CALLBACK_DATA Data)
{
    return FltpRetrievePriorityHint(FltpIrpOfCallbackData(Data), Data->Iopb->TargetFileObject, Data->Thread);
}

IO_PRIORITY_HINT
FLTAPI
FltGetIoPriorityHintFromCallbackData(
    _In_ PFLT_CALLBACK_DATA Data)
{
    return FltpRetrievePriorityHint(FltpIrpOfCallbackData(Data), NULL, NULL);
}

IO_PRIORITY_HINT
FLTAPI
FltGetIoPriorityHintFromFileObject(
    _In_ PFILE_OBJECT FileObject)
{
    return FltpRetrievePriorityHint(NULL, FileObject, NULL);
}

IO_PRIORITY_HINT
FLTAPI
FltGetIoPriorityHintFromThread(
    _In_ PETHREAD Thread)
{
    return FltpRetrievePriorityHint(NULL, NULL, Thread);
}

NTSTATUS
FLTAPI
FltSetIoPriorityHintIntoCallbackData(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    if (!(Data->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION))
        return STATUS_SUCCESS;
    return IoSetIoPriorityHint(FLTP_DATA_TO_IRP_CTRL(Data)->Irp, PriorityHint);
}

NTSTATUS
FLTAPI
FltSetIoPriorityHintIntoFileObject(
    _In_ PFILE_OBJECT FileObject,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    return IoSetIoPriorityHintIntoFileObject(FileObject, PriorityHint);
}

NTSTATUS
FLTAPI
FltSetIoPriorityHintIntoThread(
    _In_ PETHREAD Thread,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    return IoSetIoPriorityHintIntoThread(Thread, PriorityHint);
}

NTSTATUS
FLTAPI
FltApplyPriorityInfoThread(
    _In_ PIO_PRIORITY_INFO InputPriorityInfo,
    _Out_opt_ PIO_PRIORITY_INFO OutputPriorityInfo,
    _In_ PETHREAD Thread)
{
    return IoApplyPriorityInfoThread(InputPriorityInfo, OutputPriorityInfo, Thread);
}

NTSTATUS
FLTAPI
FltRetrieveIoPriorityInfo(
    _In_opt_ PFLT_CALLBACK_DATA Data,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PETHREAD Thread,
    _Inout_ PIO_PRIORITY_INFO PriorityInfo)
{
    return IoRetrievePriorityInfo(Data != NULL ? FltpIrpOfCallbackData(Data) : NULL, FileObject, Thread, PriorityInfo);
}

NTSTATUS
FltGetFsZeroingOffset(
    _In_ PFLT_CALLBACK_DATA Data,
    _Out_ PULONG ZeroingOffset)
{
    PIRP Irp = FltpIrpOfCallbackData(Data);

    if (Irp == NULL)
        return STATUS_INVALID_PARAMETER;
    return IoGetFsZeroingOffset(Irp, ZeroingOffset);
}

NTSTATUS
FltSetFsZeroingOffset(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ ULONG ZeroingOffset)
{
    PIRP Irp = FltpIrpOfCallbackData(Data);

    if (Irp == NULL)
        return STATUS_INVALID_PARAMETER;
    return IoSetFsZeroingOffset(Irp, ZeroingOffset);
}

NTSTATUS
FltSetFsZeroingOffsetRequired(
    _In_ PFLT_CALLBACK_DATA Data)
{
    PIRP Irp = FltpIrpOfCallbackData(Data);

    if (Irp == NULL)
        return STATUS_INVALID_PARAMETER;
    return IoSetFsZeroingOffsetRequired(Irp);
}

NTSTATUS
FLTAPI
FltGetCopyInformationFromCallbackData(
    _In_ PFLT_CALLBACK_DATA Data,
    _Out_ PCOPY_INFORMATION CopyInformation)
{
    PIRP Irp = FltpIrpOfCallbackData(Data);

    if (Irp == NULL)
        return STATUS_INVALID_PARAMETER;
    return IoGetCopyInformationExtension(Irp, CopyInformation);
}

PVOID
FLTAPI
FltGetIoAttributionHandleFromCallbackData(
    _In_ PFLT_CALLBACK_DATA Data)
{
    PIRP Irp = FltpIrpOfCallbackData(Data);
    PVOID Handle = NULL;

    if (Irp != NULL)
        IoGetIoAttributionHandle(Irp, &Handle);
    return Handle;
}

NTSTATUS
FLTAPI
FltPropagateIrpExtension(
    _In_ PFLT_CALLBACK_DATA SourceData,
    _Inout_ PFLT_CALLBACK_DATA TargetData,
    _In_ ULONG Flags)
{
    PIRP Source = FltpIrpOfCallbackData(SourceData);
    PIRP Target = FltpIrpOfCallbackData(TargetData);

    UNREFERENCED_PARAMETER(Flags);

    if (Source == NULL || Target == NULL)
        return STATUS_INVALID_PARAMETER;
    return IoPropagateIrpExtension(Source, Target, MAXULONG);
}

static
BOOLEAN
FltpIsRedirectionPair(
    _In_ PFLT_INSTANCE SourceInstance,
    _In_ PFLT_INSTANCE TargetInstance)
{
    return SourceInstance->Filter == TargetInstance->Filter && SourceInstance->Volume != TargetInstance->Volume;
}

NTSTATUS
FLTAPI
FltIsIoRedirectionAllowed(
    _In_ PFLT_INSTANCE SourceInstance,
    _In_ PFLT_INSTANCE TargetInstance,
    _Out_ PBOOLEAN RedirectionAllowed)
{
    if (!FltpIsRedirectionPair(SourceInstance, TargetInstance))
        return STATUS_NOT_SUPPORTED;

    *RedirectionAllowed = SourceInstance->Volume->DeviceObject->StackSize >=
                          TargetInstance->Volume->DeviceObject->StackSize;
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltIsIoRedirectionAllowedForOperation(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ PFLT_INSTANCE TargetInstance,
    _Out_ PBOOLEAN RedirectionAllowedThisIo,
    _Out_opt_ PBOOLEAN RedirectionAllowedAllIo)
{
    PFLT_INSTANCE SourceInstance = Data->Iopb->TargetInstance;
    PDEVICE_OBJECT Lower;

    if (!FltpIsRedirectionPair(SourceInstance, TargetInstance))
        return STATUS_NOT_SUPPORTED;

    if (Data->Flags & FLTFL_CALLBACK_DATA_POST_OPERATION)
    {
        *RedirectionAllowedThisIo = FALSE;
    }
    else if (Data->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION)
    {
        Lower = TargetInstance->Volume->AttachedToDeviceObject;
        ASSERT(Lower != NULL);
        *RedirectionAllowedThisIo = FLTP_DATA_TO_IRP_CTRL(Data)->Irp->CurrentLocation > Lower->StackSize;
    }
    else
    {
        *RedirectionAllowedThisIo = TRUE;
    }

    if (RedirectionAllowedAllIo == NULL)
        return STATUS_SUCCESS;
    return FltIsIoRedirectionAllowed(SourceInstance, TargetInstance, RedirectionAllowedAllIo);
}

NTSTATUS
FLTAPI
FltAdjustDeviceStackSizeForIoRedirection(
    _In_ PFLT_INSTANCE SourceInstance,
    _In_ PFLT_INSTANCE TargetInstance,
    _Out_opt_ PBOOLEAN SourceDeviceStackSizeModified)
{
    CHAR Increment = 0;
    NTSTATUS Status;

    if (!FltpIsRedirectionPair(SourceInstance, TargetInstance))
        return STATUS_NOT_SUPPORTED;

    Status = IoAdjustStackSizeForRedirection(SourceInstance->Volume->DeviceObject,
                                             TargetInstance->Volume->DeviceObject,
                                             &Increment);
    if (NT_SUCCESS(Status) && SourceDeviceStackSizeModified != NULL)
        *SourceDeviceStackSizeModified = Increment != 0;
    return Status;
}

NTSTATUS
FLTAPI
FltpTraceRedirectedFileIo(
    _In_ PFILE_OBJECT OriginatingFileObject,
    _Inout_ PFLT_CALLBACK_DATA ChildCallbackData)
{
    UNREFERENCED_PARAMETER(OriginatingFileObject);
    UNREFERENCED_PARAMETER(ChildCallbackData);

    /* TODO: no trace provider records redirected file I/O, which Windows 11 answers with success */
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltVetoBypassIo(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ NTSTATUS OperationStatus,
    _In_ PCUNICODE_STRING FailureReason)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = CallbackData->Iopb;
    FS_BPIO_OUTPUT Output;
    FS_BPIO_OPERATIONS Operation;
    PFLT_FILTER Filter;
    USHORT Count;

    PAGED_CODE();

    if (Iopb->MajorFunction != IRP_MJ_FILE_SYSTEM_CONTROL ||
        Iopb->Parameters.FileSystemControl.Buffered.FsControlCode != FSCTL_MANAGE_BYPASS_IO)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (Iopb->Parameters.FileSystemControl.Buffered.InputBufferLength < sizeof(FS_BPIO_INPUT))
        return STATUS_INVALID_BUFFER_SIZE;

    Operation = ((PFS_BPIO_INPUT)Iopb->Parameters.FileSystemControl.Buffered.SystemBuffer)->Operation;
    if ((Operation != FS_BPIO_OP_ENABLE && Operation != FS_BPIO_OP_QUERY && Operation != FS_BPIO_OP_STREAM_RESUME) ||
        (CallbackData->Flags & (FLTFL_CALLBACK_DATA_DRAINING_IO | FLTFL_CALLBACK_DATA_POST_OPERATION)))
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (NT_SUCCESS(OperationStatus))
        return STATUS_INVALID_PARAMETER_3;
    if (FailureReason->Buffer == NULL || FailureReason->Length == 0)
        return STATUS_INVALID_PARAMETER_4;

    RtlZeroMemory(&Output, sizeof(Output));
    Output.Operation = Operation;
    Output.Enable.OpStatus = OperationStatus;
    Filter = FltObjects->Filter;
    Count = (USHORT)min(Filter->Name.Length / sizeof(WCHAR), RTL_NUMBER_OF(Output.Enable.FailingDriverName));
    Output.Enable.FailingDriverNameLen = Count;
    RtlCopyMemory(Output.Enable.FailingDriverName, Filter->Name.Buffer, Count * sizeof(WCHAR));
    Count = (USHORT)min(FailureReason->Length / sizeof(WCHAR), RTL_NUMBER_OF(Output.Enable.FailureReason));
    Output.Enable.FailureReasonLen = Count;
    RtlCopyMemory(Output.Enable.FailureReason, FailureReason->Buffer, Count * sizeof(WCHAR));

    RtlZeroMemory(Iopb->Parameters.FileSystemControl.Buffered.SystemBuffer,
                  Iopb->Parameters.FileSystemControl.Buffered.OutputBufferLength);
    RtlCopyMemory(Iopb->Parameters.FileSystemControl.Buffered.SystemBuffer, &Output,
                  min(Iopb->Parameters.FileSystemControl.Buffered.OutputBufferLength, sizeof(Output)));
    /* TODO: the veto is not reported to the BypassIO event provider, and BypassIO requests are neither size checked nor vetoed on behalf of filters without SUPPORTED_FS_FEATURES_BYPASS_IO before they reach the filters */
    return STATUS_SUCCESS;
}
