/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Control requests and link data between the caller and the engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_fsctl.c"
#include <hostrt.h>

BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext) { return FALSE; }
NTSTATUS MrxsmbPipeIo(PRX_CONTEXT RxContext) { return STATUS_NOT_IMPLEMENTED; }

#define CODE(Method) CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 99, Method, FILE_ANY_ACCESS)

static struct
{
    RDBSS_DEVICE_OBJECT Rdbss;
    SMB2_DEVICE_EXTENSION Extension;
} Device;
static UCHAR Record[SMB2_RDR_MAX_RECORD], Answer[SMB2_RDR_MAX_DATA], Taken[SMB2_RDR_MAX_DATA];
static UNICODE_STRING Server = RTL_CONSTANT_STRING(L"server");
static ULONG AnswerLength, Asked, Offered, TakenLength, Code, Room;
static NTSTATUS AnswerStatus;

BOOLEAN MrxsmbUpcallForOpen(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode, PVOID Params, ULONG ParamsLength)
{
    static const LUID LogonId = { 1, 0 };

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Opcode = Opcode;
    Request->Params = Params;
    Request->ParamsLength = ParamsLength;
    Request->LogonId = &LogonId;
    Request->Server = &Server;
    return TRUE;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;
    PSMB2_FSCTL_PARAMS Params;
    ULONG Returned;

    HOST_CHECK(Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    HOST_CHECK(Header->Opcode == SMB2_OP_FSCTL);
    Asked++;
    Params = (PSMB2_FSCTL_PARAMS)(Record + Header->Params.Offset);
    Code = Params->ControlCode;
    Room = Params->OutputLength;
    Offered = Header->DataCapacity;
    TakenLength = Header->Data.Length;
    memcpy(Taken, Record + Header->Data.Offset, TakenLength);
    HOST_CHECK(Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, AnswerStatus, AnswerLength, Answer,
                                   AnswerLength) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static RX_CONTEXT Context;
static IRP Irp;

static NTSTATUS Control(ULONG Method, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG Returned)
{
    static SRV_OPEN SrvOpen;
    NTSTATUS Status;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.RxDeviceObject = &Device.Rdbss;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Context.CurrentIrp = &Irp;
    Context.LowIoContext.ParamsFor.FsCtl.FsControlCode = CODE(Method);
    Context.LowIoContext.ParamsFor.FsCtl.pInputBuffer = Input;
    Context.LowIoContext.ParamsFor.FsCtl.InputBufferLength = InputLength;
    Context.LowIoContext.ParamsFor.FsCtl.pOutputBuffer = Output;
    Context.LowIoContext.ParamsFor.FsCtl.OutputBufferLength = OutputLength;
    Asked = 0;
    Status = MrxsmbFsCtl(&Context);
    *Returned = (ULONG)Context.IoStatusBlock.Information;
    return Status;
}

static void TestControl(void)
{
    static const ULONG Methods[] = { METHOD_BUFFERED, METHOD_OUT_DIRECT, METHOD_NEITHER };
    static UCHAR Buffer[SMB2_RDR_MAX_DATA + 64];
    ULONG Returned, i;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Methods); i++)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        memcpy(Buffer, "question", 8);
        AnswerStatus = STATUS_SUCCESS;
        AnswerLength = 20;
        Status = Control(Methods[i], Buffer, 8, Buffer, 100, &Returned);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Returned == 20, "method %u: 0x%08X, %u bytes", (unsigned)Methods[i],
                       (unsigned)Status, (unsigned)Returned);
        HOST_CHECK(Asked == 1 && Code == CODE(Methods[i]) && Room == 100 && Offered == 100);
        HOST_CHECK(TakenLength == 8 && !memcmp(Taken, "question", 8));
        HOST_CHECK(!memcmp(Buffer, Answer, 20) && Buffer[20] == 0xCC);

        /* what fits of a longer answer comes with the warning */
        AnswerStatus = STATUS_BUFFER_OVERFLOW;
        AnswerLength = 100;
        memset(Buffer, 0xCC, sizeof(Buffer));
        Status = Control(Methods[i], NULL, 0, Buffer, 100, &Returned);
        HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Returned == 100 && !memcmp(Buffer, Answer, 100) && Buffer[100] == 0xCC);

        AnswerStatus = STATUS_NOT_A_REPARSE_POINT;
        memset(Buffer, 0xCC, sizeof(Buffer));
        Status = Control(Methods[i], NULL, 0, Buffer, 100, &Returned);
        HOST_CHECK(Status == STATUS_NOT_A_REPARSE_POINT && Returned == 0 && Buffer[0] == 0xCC);

        AnswerStatus = STATUS_SUCCESS;
        AnswerLength = 0;
        Status = Control(Methods[i], Buffer, 300, NULL, 0, &Returned);
        HOST_CHECK(Status == STATUS_SUCCESS && Returned == 0 && Room == 0 && TakenLength == 300);

        AnswerLength = SMB2_RDR_MAX_DATA;
        Status = Control(Methods[i], NULL, 0, Buffer, sizeof(Buffer), &Returned);
        HOST_CHECK(Status == STATUS_SUCCESS && Returned == SMB2_RDR_MAX_DATA && Room == SMB2_RDR_MAX_DATA);
        Status = Control(Methods[i], Buffer, SMB2_RDR_MAX_DATA + 1, NULL, 0, &Returned);
        HOST_CHECK(Status == STATUS_INVALID_PARAMETER && Asked == 0);
    }
}

static void TestFollow(void)
{
    union { REPARSE_DATA_BUFFER Reparse; UCHAR Bytes[64]; } Data = { { IO_REPARSE_TAG_SYMLINK, 24, 6 } };

    RtlZeroMemory(&Context, sizeof(Context));
    Context.CurrentIrp = &Irp;
    HOST_CHECK(MrxsmbFollowLink(&Context, &Data, 32) == STATUS_REPARSE);
    HOST_CHECK(Context.Create.ReturnedCreateInformation == IO_REPARSE_TAG_SYMLINK);
    HOST_CHECK(Irp.Tail.Overlay.AuxiliaryBuffer != NULL && !memcmp(Irp.Tail.Overlay.AuxiliaryBuffer, &Data, 32));
    ExFreePool(Irp.Tail.Overlay.AuxiliaryBuffer);
    Irp.Tail.Overlay.AuxiliaryBuffer = NULL;

    HOST_CHECK(MrxsmbFollowLink(&Context, &Data, 31) == STATUS_INVALID_NETWORK_RESPONSE);
    HOST_CHECK(MrxsmbFollowLink(&Context, &Data, 7) == STATUS_INVALID_NETWORK_RESPONSE);
    Data.Reparse.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    HOST_CHECK(MrxsmbFollowLink(&Context, &Data, 32) == STATUS_INVALID_NETWORK_RESPONSE);
    HOST_CHECK(Irp.Tail.Overlay.AuxiliaryBuffer == NULL);
}

int main(void)
{
    ULONG i;

    for (i = 0; i < sizeof(Answer); i++)
        Answer[i] = (UCHAR)(i * 7 + 1);
    Smb2ChannelInitialize(&Device.Extension.Channel);
    TestControl();
    TestFollow();
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
