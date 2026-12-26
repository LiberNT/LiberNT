/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A read whose later part fails is no end of the file for the memory manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops.c"
#include "drivers/filesystems/mrxsmb/ops_query.c"
#include "drivers/filesystems/mrxsmb/ops_security.c"
#include <hostrt.h>

#define MAX_READ (3 * SMB2_RDR_MAX_DATA)

static struct { RDBSS_DEVICE_OBJECT Rdbss; SMB2_DEVICE_EXTENSION Extension; } Device;
static UCHAR Record[SMB2_RDR_MAX_RECORD], Content[MAX_READ], Target[MAX_READ];
static ULONG Asked, FailAt, FileEnd;

BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext) { return FALSE; }
PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext) { return Target; }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;
    PSMB2_READ_PARAMS Read = (PSMB2_READ_PARAMS)(Header + 1);
    ULONG Returned, Offset, Count;

    HOST_CHECK(Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    HOST_CHECK(Header->Opcode == SMB2_OP_READ);
    Offset = (ULONG)Read->ByteOffset.QuadPart;
    Count = Offset < FileEnd ? min(Read->Length, FileEnd - Offset) : 0;
    if (++Asked == FailAt)
        Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, STATUS_CONNECTION_DISCONNECTED, 0, NULL, 0);
    else
        Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, STATUS_SUCCESS, Count, Content + Offset, Count);
    return STATUS_SUCCESS;
}

static VOID Read(BOOLEAN Paging, ULONG Length, ULONG Fail, ULONG End, NTSTATUS Expected, ULONG Bytes)
{
    static FILE_OBJECT FileObject;
    static IO_STACK_LOCATION Stack;
    static RX_CONTEXT Context;
    static SMB2_SRV_OPEN Mine = { .Handle = 7 };
    static struct { SRV_OPEN SrvOpen; V_NET_ROOT Root; SRV_CALL Server; NET_ROOT Share; } Objects;
    static SMB2_V_NET_ROOT Session = { .Session = 6 };
    static SMB2_SRVCALL Server = { .Server = RTL_CONSTANT_STRING(L"server") };
    NTSTATUS Status;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlFillMemory(Target, sizeof(Target), 0xEE);
    Objects.SrvOpen.Context = &Mine;
    Objects.SrvOpen.pVNetRoot = (PMRX_V_NET_ROOT)&Objects.Root;
    Objects.Root.pNetRoot = (PMRX_NET_ROOT)&Objects.Share;
    Objects.Share.pSrvCall = (PMRX_SRV_CALL)&Objects.Server;
    Objects.Root.Context = &Session;
    Objects.Server.Context = &Server;
    Stack.FileObject = &FileObject;
    Context.CurrentIrpSp = &Stack;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&Objects.SrvOpen;
    Context.LowIoContext.ParamsFor.ReadWrite.ByteCount = Length;
    Context.LowIoContext.ParamsFor.ReadWrite.Flags = Paging ? LOWIO_READWRITEFLAG_PAGING_IO : 0;
    Asked = 0;
    FailAt = Fail;
    FileEnd = End;
    Status = MrxsmbRead(&Context);
    HOST_CHECK_MSG(Status == Expected && (Status != STATUS_SUCCESS || Context.IoStatusBlock.Information == Bytes),
                   "%s read of %u bytes, part %u fails, the file has %u: 0x%08X and %u bytes", Paging ? "a paging" : "a",
                   (unsigned)Length, (unsigned)Fail, (unsigned)End, (unsigned)Status,
                   (unsigned)Context.IoStatusBlock.Information);
    HOST_CHECK(Status != STATUS_SUCCESS || !memcmp(Target, Content, Bytes));
}

int main(void)
{
    ULONG i;

    for (i = 0; i < sizeof(Content); i++)
        Content[i] = (UCHAR)(i % 251 + 1);
    Smb2ChannelInitialize(&Device.Extension.Channel);
    for (i = 0; i < 2; i++)
    {
        Read((BOOLEAN)i, MAX_READ, 0, MAX_READ, STATUS_SUCCESS, MAX_READ);
        Read((BOOLEAN)i, MAX_READ, 0, SMB2_RDR_MAX_DATA + 10, STATUS_SUCCESS, SMB2_RDR_MAX_DATA + 10);
        Read((BOOLEAN)i, MAX_READ, 0, SMB2_RDR_MAX_DATA, STATUS_SUCCESS, SMB2_RDR_MAX_DATA);
        Read((BOOLEAN)i, MAX_READ, 0, 0, STATUS_END_OF_FILE, 0);
        Read((BOOLEAN)i, MAX_READ, 1, MAX_READ, STATUS_CONNECTION_DISCONNECTED, 0);
    }
    /* a program is told how much arrived; the memory manager would take the rest of the pages for zeros */
    Read(FALSE, MAX_READ, 2, MAX_READ, STATUS_SUCCESS, SMB2_RDR_MAX_DATA);
    Read(TRUE, MAX_READ, 2, MAX_READ, STATUS_CONNECTION_DISCONNECTED, 0);
    Read(TRUE, MAX_READ, 3, MAX_READ, STATUS_CONNECTION_DISCONNECTED, 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
