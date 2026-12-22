/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The permissions of a network file go between the caller and the engine whole, or not at all
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "drivers/filesystems/mrxsmb/channel.c"
#include "drivers/filesystems/mrxsmb/ops_security.c"
#include <hostrt.h>

#define PARTS (OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION)

static struct
{
    RDBSS_DEVICE_OBJECT Rdbss;
    SMB2_DEVICE_EXTENSION Extension;
} Device;
static UCHAR Record[SMB2_RDR_MAX_RECORD], Answer[65536 + 4], Taken[256];
static UNICODE_STRING Server = RTL_CONSTANT_STRING(L"server");
static ULONG AnswerLength, Asked, Offered[4], TakenLength, Parts, Type, Opcode;
static NTSTATUS AnswerStatus;
static BOOLEAN Valid;

/* the descriptors of the test: a self-relative one is what it is, an absolute one is turned round */
BOOLEAN NTAPI RtlValidSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor) { return ((PISECURITY_DESCRIPTOR)Descriptor)->Revision == 1; }

ULONG NTAPI RtlLengthSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor) { return 60; }

NTSTATUS NTAPI RtlAbsoluteToSelfRelativeSD(PSECURITY_DESCRIPTOR Absolute, PSECURITY_DESCRIPTOR Relative, PULONG Length)
{
    HOST_CHECK(*Length == 60);
    memset(Relative, 0x77, *Length);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI RtlValidRelativeSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, ULONG Length, SECURITY_INFORMATION Needed)
{
    HOST_CHECK(Needed == 0);
    return Valid;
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

/* the engine: a buffer that is too short is refused, as a server refuses it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PSMB2_UPCALL_HEADER Header = (PSMB2_UPCALL_HEADER)Record;
    NTSTATUS Status = AnswerStatus;
    ULONG Returned;

    HOST_CHECK(Smb2ChannelRead(&Device.Extension.Channel, Record, sizeof(Record), &Returned) == STATUS_SUCCESS);
    Opcode = Header->Opcode;
    Offered[Asked++ % 4] = Header->DataCapacity;
    if (Opcode == SMB2_OP_QUERY_INFO)
    {
        PSMB2_QUERY_INFO_PARAMS Query = (PSMB2_QUERY_INFO_PARAMS)(Record + Header->Params.Offset);

        HOST_CHECK(Query->FileInformationClass == 0);
        Type = Query->InfoType;
        Parts = Query->SecurityInformation;
        if (Status == STATUS_SUCCESS && AnswerLength > Header->DataCapacity)
            Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        PSMB2_SET_INFO_PARAMS Set = (PSMB2_SET_INFO_PARAMS)(Record + Header->Params.Offset);

        HOST_CHECK(Set->FileInformationClass == 0 && Set->Flags == 0);
        Type = Set->InfoType;
        Parts = Set->SecurityInformation;
        TakenLength = Header->Data.Length;
        memcpy(Taken, Record + Header->Data.Offset, min(TakenLength, sizeof(Taken)));
    }
    HOST_CHECK(Smb2ChannelComplete(&Device.Extension.Channel, Header->Xid, Status, 0,
                                   Status == STATUS_SUCCESS && Opcode == SMB2_OP_QUERY_INFO ? Answer : NULL,
                                   Status == STATUS_SUCCESS && Opcode == SMB2_OP_QUERY_INFO ? AnswerLength : 0) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static SRV_OPEN SrvOpen;
static RX_CONTEXT Context;
static IRP Irp;

static VOID Begin(UCHAR Major)
{
    RtlZeroMemory(&Context, sizeof(Context));
    Context.MajorFunction = Major;
    Context.RxDeviceObject = &Device.Rdbss;
    Context.pRelevantSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Context.CurrentIrp = &Irp;
    Asked = 0;
}

static NTSTATUS Query(PUCHAR Buffer, ULONG Length, PULONG Needed)
{
    NTSTATUS Status;

    Begin(IRP_MJ_QUERY_SECURITY);
    memset(Buffer, 0xCC, sizeof(Answer));
    Irp.UserBuffer = Buffer;
    Context.QuerySecurity.SecurityInformation = PARTS;
    Context.QuerySecurity.Length = Length;
    Status = MrxsmbQuerySdInfo(&Context);
    *Needed = (ULONG)Context.InformationToReturn;
    HOST_CHECK(Opcode == SMB2_OP_QUERY_INFO && Type == SMB2_INFO_SECURITY && Parts == PARTS);
    return Status;
}

static NTSTATUS Set(PSECURITY_DESCRIPTOR Descriptor)
{
    Begin(IRP_MJ_SET_SECURITY);
    TakenLength = 0;
    Context.SetSecurity.SecurityInformation = PARTS | PROTECTED_DACL_SECURITY_INFORMATION;
    Context.SetSecurity.SecurityDescriptor = Descriptor;
    return MrxsmbSetSdInfo(&Context);
}

int main(void)
{
    static const ULONG Lengths[] = { 20, 96, 4096, 4097, 65536 };
    static UCHAR Buffer[sizeof(Answer)];
    SECURITY_DESCRIPTOR Descriptor[2] = { { 1 } };
    ULONG Needed, i;
    NTSTATUS Status;

    for (i = 0; i < sizeof(Answer); i++)
        Answer[i] = (UCHAR)(i * 7 + 1);
    Smb2ChannelInitialize(&Device.Extension.Channel);
    Valid = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        AnswerLength = Lengths[i];
        Status = Query(Buffer, AnswerLength, &Needed);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Needed == 0, "%u bytes: 0x%08X, %u needed", (unsigned)AnswerLength,
                       (unsigned)Status, (unsigned)Needed);
        HOST_CHECK(!memcmp(Buffer, Answer, AnswerLength) && Buffer[AnswerLength] == 0xCC);
        HOST_CHECK(Asked == (AnswerLength > 4096 ? 2 : 1) && Offered[0] == 4096 && (Asked == 1 || Offered[1] == 65536));
        Status = Query(Buffer, AnswerLength - 1, &Needed);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW && Needed == AnswerLength, "%u bytes, one missing: 0x%08X, %u needed",
                       (unsigned)AnswerLength, (unsigned)Status, (unsigned)Needed);
        HOST_CHECK(Buffer[0] == 0xCC && !memcmp(Buffer, Buffer + 1, sizeof(Buffer) - 1));
        Status = Query(Buffer, 0, &Needed);
        HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Needed == AnswerLength);
    }
    AnswerLength = 65537;
    HOST_CHECK(Query(Buffer, sizeof(Buffer), &Needed) == STATUS_BUFFER_TOO_SMALL && Asked == 2 && Buffer[0] == 0xCC);
    AnswerLength = 96;
    Valid = FALSE;
    HOST_CHECK(Query(Buffer, sizeof(Buffer), &Needed) == STATUS_INVALID_NETWORK_RESPONSE && Buffer[0] == 0xCC && Needed == 0);
    Valid = TRUE;
    AnswerStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(Query(Buffer, sizeof(Buffer), &Needed) == STATUS_ACCESS_DENIED && Asked == 1 && Buffer[0] == 0xCC && Needed == 0);

    HOST_CHECK(Set(Descriptor) == STATUS_ACCESS_DENIED && Asked == 1);
    AnswerStatus = STATUS_SUCCESS;
    HOST_CHECK(Set(Descriptor) == STATUS_SUCCESS && TakenLength == 60 && Taken[0] == 0x77 && Taken[59] == 0x77);
    HOST_CHECK(Opcode == SMB2_OP_SET_INFO && Type == SMB2_INFO_SECURITY && Parts == (PARTS | PROTECTED_DACL_SECURITY_INFORMATION));
    ((PUCHAR)Descriptor)[59] = 0x5A;
    Descriptor[0].Control = SE_SELF_RELATIVE;
    HOST_CHECK(Set(Descriptor) == STATUS_SUCCESS && TakenLength == 60 && !memcmp(Taken, Descriptor, 60));
    Valid = FALSE;
    HOST_CHECK(Set(Descriptor) == STATUS_INVALID_SECURITY_DESCR && Asked == 0);
    Valid = TRUE;
    Descriptor[0].Revision = 9;
    HOST_CHECK(Set(Descriptor) == STATUS_INVALID_SECURITY_DESCR && Asked == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
