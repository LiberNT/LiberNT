/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A write of any length to a file on a share reaches the engine whole and reports its length
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_write.c"
#include <hostrt.h>

BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext) { return FALSE; }
NTSTATUS MrxsmbPipeIo(PRX_CONTEXT RxContext) { return STATUS_NOT_IMPLEMENTED; }

#define MAX_WRITE (2 * SMB2_RDR_MAX_DATA + 3)

static struct
{
    RDBSS_DEVICE_OBJECT Rdbss;
    SMB2_DEVICE_EXTENSION Extension;
} Device;
static UCHAR Record[SMB2_RDR_MAX_RECORD], Source[MAX_WRITE], File[MAX_WRITE + 8];
static UNICODE_STRING Server = RTL_CONSTANT_STRING(L"server");
static ULONG EngineLimit, End, Asked, FailAt;

PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext)
{
    return Source;
}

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
    PSMB2_WRITE_PARAMS Write = (PSMB2_WRITE_PARAMS)(Header + 1);
    ULONG Returned, Count;

    HOST_CHECK(Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    HOST_CHECK(Header->Opcode == SMB2_OP_WRITE && Header->Data.Length == Write->Length);
    HOST_CHECK_MSG(Write->ByteOffset.QuadPart + Write->Length == End || Write->Length % PAGE_SIZE == 0,
                   "a part of a write has %u bytes", (unsigned)Write->Length);
    Count = Write->Length < EngineLimit ? Write->Length : EngineLimit;
    if (++Asked == FailAt)
    {
        HOST_CHECK(Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, STATUS_DISK_FULL, 0, NULL, 0) == STATUS_SUCCESS);
        return STATUS_SUCCESS;
    }
    RtlCopyMemory(File + Write->ByteOffset.QuadPart, Record + Header->Data.Offset, Count);
    HOST_CHECK(Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, STATUS_SUCCESS, Count, &Count,
                                   sizeof(Count)) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static VOID WriteAs(BOOLEAN Paging, ULONG Fail, ULONG Length, NTSTATUS ExpectedStatus, ULONG Expected)
{
    static FILE_OBJECT FileObject;
    static IO_STACK_LOCATION Stack;
    static SRV_OPEN SrvOpen;
    static RX_CONTEXT Context;
    NTSTATUS Status;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(File, sizeof(File));
    Stack.FileObject = &FileObject;
    Context.CurrentIrpSp = &Stack;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Context.LowIoContext.ParamsFor.ReadWrite.ByteCount = Length;
    Context.LowIoContext.ParamsFor.ReadWrite.ByteOffset = 5;
    Context.LowIoContext.ParamsFor.ReadWrite.Flags = Paging ? LOWIO_READWRITEFLAG_PAGING_IO : 0;
    Asked = 0;
    FailAt = Fail;
    End = 5 + Length;
    Status = MrxsmbWrite(&Context);
    HOST_CHECK_MSG(Status == ExpectedStatus && (Status != STATUS_SUCCESS || Context.IoStatusBlock.Information == Expected),
                   "a write of %u bytes returned 0x%08X and %u bytes", (unsigned)Length, (unsigned)Status,
                   (unsigned)Context.IoStatusBlock.Information);
    if (Status != STATUS_SUCCESS)
        return;
    HOST_CHECK_MSG(!memcmp(File + 5, Source, Expected) && File[4] == 0 && File[5 + Expected] == 0,
                   "a write of %u bytes left other bytes in the file", (unsigned)Length);
}

static VOID Write(ULONG Length, ULONG Expected)
{
    WriteAs(FALSE, 0, Length, STATUS_SUCCESS, Expected);
    WriteAs(TRUE, 0, Length, STATUS_SUCCESS, Expected);
}

int main(void)
{
    static const ULONG Lengths[] = { 1, 2, 3, 4, 5, SMB2_RDR_MAX_DATA - 1, SMB2_RDR_MAX_DATA, SMB2_RDR_MAX_DATA + 1, MAX_WRITE };
    ULONG i;

    for (i = 0; i < sizeof(Source); i++)
        Source[i] = (UCHAR)(i % 255 + 1);
    Smb2ChannelInitialize(&Device.Extension.Channel);
    EngineLimit = MAXULONG;
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
        Write(Lengths[i], Lengths[i]);
    EngineLimit = 2;
    Write(3, 3);
    EngineLimit = PAGE_SIZE;
    Write(SMB2_RDR_MAX_DATA + 1, SMB2_RDR_MAX_DATA + 1);
    /* a program is told how much was written; the memory manager would take the rest of the pages for clean */
    WriteAs(FALSE, 3, SMB2_RDR_MAX_DATA, STATUS_SUCCESS, 2 * PAGE_SIZE);
    WriteAs(TRUE, 3, SMB2_RDR_MAX_DATA, STATUS_DISK_FULL, 0);
    WriteAs(FALSE, 1, SMB2_RDR_MAX_DATA, STATUS_DISK_FULL, 0);
    /* a server that takes nothing and calls that a success */
    EngineLimit = 0;
    WriteAs(FALSE, 0, 3, STATUS_INVALID_NETWORK_RESPONSE, 0);
    WriteAs(TRUE, 0, 3, STATUS_INVALID_NETWORK_RESPONSE, 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
