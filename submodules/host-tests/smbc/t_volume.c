/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The volume information of a share is the server's, cut to the caller's buffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_query.c"
#include <hostrt.h>

static BOOLEAN Pipe;

BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext) { return Pipe; }

static struct
{
    RDBSS_DEVICE_OBJECT Rdbss;
    SMB2_DEVICE_EXTENSION Extension;
} Device;
static UCHAR Record[SMB2_RDR_MAX_RECORD], Answer[256];
static UNICODE_STRING Server = RTL_CONSTANT_STRING(L"server"), RootName = RTL_CONSTANT_STRING(L"\\server\\data");
static ULONG AnswerLength, Asked, AskedClass, AskedType;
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
    PULONG Params = (PULONG)(Header + 1);
    ULONG Returned;

    HOST_CHECK(Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    HOST_CHECK(Header->Opcode == SMB2_OP_QUERY_INFO);
    Asked++;
    AskedClass = Params[0];
    AskedType = Params[1];
    HOST_CHECK(Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, AnswerStatus, AnswerLength,
                                   AnswerStatus == STATUS_SUCCESS ? Answer : NULL,
                                   AnswerStatus == STATUS_SUCCESS ? AnswerLength : 0) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

/* the status of a query with a buffer of Length bytes, and how many of them it filled */
static NTSTATUS Query(FS_INFORMATION_CLASS Class, PUCHAR Buffer, ULONG Length, PULONG Filled)
{
    static SRV_OPEN SrvOpen;
    static RX_CONTEXT Context;
    static MRX_FCB Fcb;
    static MRX_NET_ROOT NetRoot;
    NTSTATUS Status;

    NetRoot.pNetRootName = &RootName;
    Fcb.pNetRoot = &NetRoot;
    RtlZeroMemory(&Context, sizeof(Context));
    memset(Buffer, 0xCC, 256);
    Context.pFcb = &Fcb;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Context.Info.FsInformationClass = Class;
    Context.Info.Buffer = Buffer;
    Context.Info.Length = Length;
    Asked = 0;
    Status = MrxsmbQueryVolumeInfo(&Context);
    *Filled = Length - Context.Info.Length;
    if (Class == FileFsDeviceInformation)
    {
        HOST_CHECK(Asked == 0);
        return Status;
    }
    HOST_CHECK_MSG(Asked == 1 && AskedClass == Class && AskedType == 2, "class %u: %u questions, class %u type %u",
                   (unsigned)Class, (unsigned)Asked, (unsigned)AskedClass, (unsigned)AskedType);
    HOST_CHECK(Length == 256 || Buffer[Length] == 0xCC);
    return Status;
}

int main(void)
{
    static const FS_INFORMATION_CLASS Classes[] = { FileFsVolumeInformation, FileFsSizeInformation, FileFsAttributeInformation,
                                                    FileFsFullSizeInformation, FileFsObjectIdInformation,
                                                    FileFsSectorSizeInformation };
    UCHAR Buffer[256];
    ULONG Filled, i;
    NTSTATUS Status;

    for (i = 0; i < sizeof(Answer); i++)
        Answer[i] = (UCHAR)(i + 1);
    Smb2ChannelInitialize(&Device.Extension.Channel);
    for (i = 0; i < RTL_NUMBER_OF(Classes); i++)
    {
        AnswerStatus = STATUS_SUCCESS;
        AnswerLength = 24 + i;
        Status = Query(Classes[i], Buffer, sizeof(Buffer), &Filled);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Filled == AnswerLength && !memcmp(Buffer, Answer, AnswerLength),
                       "class %u: 0x%08X, %u bytes", (unsigned)Classes[i], (unsigned)Status, (unsigned)Filled);
        Status = Query(Classes[i], Buffer, 20, &Filled);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW && Filled == 20 && !memcmp(Buffer, Answer, 20),
                       "class %u, short buffer: 0x%08X, %u bytes", (unsigned)Classes[i], (unsigned)Status, (unsigned)Filled);
        AnswerStatus = STATUS_NOT_SUPPORTED;
        Status = Query(Classes[i], Buffer, sizeof(Buffer), &Filled);
        HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED && Filled == 0, "class %u, refused: 0x%08X, %u bytes",
                       (unsigned)Classes[i], (unsigned)Status, (unsigned)Filled);
    }
    /* the server is not asked what kind of device a file or a pipe is on */
    for (i = 0; i < 2; i++)
    {
        PFILE_FS_DEVICE_INFORMATION Kind = (PFILE_FS_DEVICE_INFORMATION)Buffer;

        Pipe = i == 1;
        HOST_CHECK(Query(FileFsDeviceInformation, Buffer, sizeof(*Kind), &Filled) == STATUS_SUCCESS && Filled == sizeof(*Kind));
        HOST_CHECK(Kind->DeviceType == (Pipe ? FILE_DEVICE_NAMED_PIPE : FILE_DEVICE_DISK) &&
                   Kind->Characteristics == FILE_REMOTE_DEVICE);
        HOST_CHECK(Query(FileFsDeviceInformation, Buffer, sizeof(*Kind) - 1, &Filled) == STATUS_BUFFER_OVERFLOW);
        HOST_CHECK(Buffer[0] == 0xCC);
    }
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
