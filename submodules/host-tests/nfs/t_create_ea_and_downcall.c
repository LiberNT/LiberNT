/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NFS redirector checks the length of an NfsV3Attributes value, reports a failed downcall allocation
 *              and keeps a file query inside the buffer of the daemon
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/nfs/nfs41_driver.c"
#include <hostrt.h>

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return NULL;
}

ULONG __cdecl DbgP(PCCH Format, ...)
{
    return 0;
}

const char *opcode2string(int Opcode)
{
    return "";
}

BOOLEAN NTAPI MmIsAddressValid(PVOID VirtualAddress)
{
    return VirtualAddress != NULL;
}

void print_hexbuf(int level, unsigned char *title, unsigned char *buf, int len)
{
}

static NTSTATUS CheckEa(USHORT ValueLength)
{
    static union { CHAR Bytes[256]; ULONG Align; } Buffer;
    static WCHAR NameBuffer[] = L"\\file";
    static UNICODE_STRING Name = { sizeof(NameBuffer) - sizeof(WCHAR), sizeof(NameBuffer), NameBuffer };
    static NFS41_NETROOT_EXTENSION NetRootExtension;
    static NFS41_V_NET_ROOT_EXTENSION VNetRootExtension;
    static MRX_NET_ROOT NetRoot;
    static MRX_V_NET_ROOT VNetRoot;
    static MRX_SRV_OPEN SrvOpen;
    static NFS41_FCB Nfs41Fcb;
    static MRX_FCB Fcb;
    static IRP Irp;
    static IO_STACK_LOCATION Stack;
    static RX_CONTEXT Context;
    PFILE_FULL_EA_INFORMATION Ea = (PFILE_FULL_EA_INFORMATION)Buffer.Bytes;

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Ea->EaNameLength = (UCHAR)strlen("NfsV3Attributes");
    Ea->EaValueLength = ValueLength;
    memcpy(Ea->EaName, "NfsV3Attributes", Ea->EaNameLength + 1);
    NetRootExtension.mounts_init = TRUE;
    NetRoot.Type = NET_ROOT_DISK;
    NetRoot.Context = &NetRootExtension;
    VNetRootExtension.FsAttrs.MaximumComponentNameLength = 255;
    VNetRoot.pNetRoot = &NetRoot;
    VNetRoot.Context = &VNetRootExtension;
    SrvOpen.pVNetRoot = &VNetRoot;
    SrvOpen.pAlreadyPrefixedName = &Name;
    Fcb.pNetRoot = &NetRoot;
    Fcb.Context = &Nfs41Fcb;
    Irp.AssociatedIrp.SystemBuffer = Ea;
    Stack.Parameters.Create.EaLength = sizeof(Buffer);
    Context.pRelevantSrvOpen = &SrvOpen;
    Context.pFcb = &Fcb;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.Create.NtCreateParameters.Disposition = FILE_OPEN;
    Context.Create.NtCreateParameters.DesiredAccess = FILE_READ_DATA;
    return check_nfs41_create_args(&Context);
}

static void CheckFileQuery(void)
{
    const ULONG HeaderLength = sizeof(DWORD) + sizeof(LONGLONG) + sizeof(DWORD) + 2 * sizeof(HANDLE);
    const ULONG Needed = HeaderLength + 2 * sizeof(ULONG);
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\file");
    static nfs41_updowncall_entry Entry;
    UCHAR Buffer[128];
    ULONG Length, Size, i, Value, Written;

    Entry.version = 1;
    Entry.xid = 2;
    Entry.opcode = NFS41_FILE_QUERY;
    Entry.session = (HANDLE)(ULONG_PTR)0x1111111111111111ULL;
    Entry.open_state = (HANDLE)(ULONG_PTR)0x2222222222222222ULL;
    Entry.filename = &Name;
    Entry.buf_len = 0x33333333;
    Entry.u.QueryFile.InfoClass = FileBasicInformation;

    for (Size = 0; Size <= sizeof(Buffer); Size++)
    {
        NTSTATUS Status;

        memset(Buffer, 0xCC, sizeof(Buffer));
        Length = 0;
        Status = marshal_nfs41_filequery(&Entry, Buffer, Size, &Length);
        HOST_CHECK_MSG(Status == (Size < Needed ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS),
                       "%u bytes: status 0x%08x", (unsigned)Size, (unsigned)Status);

        for (i = sizeof(Buffer), Written = 0; i > 0 && Written == 0; i--)
            if (Buffer[i - 1] != 0xCC)
                Written = i;
        HOST_CHECK_MSG(Written <= Size, "%u bytes: %u bytes were written", (unsigned)Size, (unsigned)Written);
        if (Size < Needed)
            continue;

        HOST_CHECK_MSG(Length == Needed, "%u bytes: length %u", (unsigned)Size, (unsigned)Length);
        HOST_CHECK_MSG(Written == Length, "%u bytes: %u bytes were written, %u reported", (unsigned)Size,
                       (unsigned)Written, (unsigned)Length);
        memcpy(&Value, Buffer + HeaderLength, sizeof(Value));
        HOST_CHECK_MSG(Value == FileBasicInformation, "%u bytes: class %u", (unsigned)Size, (unsigned)Value);
        memcpy(&Value, Buffer + HeaderLength + sizeof(ULONG), sizeof(Value));
        HOST_CHECK_MSG(Value == Entry.buf_len, "%u bytes: buffer length 0x%x", (unsigned)Size, (unsigned)Value);
    }
}

int main(void)
{
    static RX_CONTEXT Context;
    static UCHAR Input[64];

    HOST_CHECK_MSG(CheckEa(0) == STATUS_INVALID_PARAMETER, "an empty NfsV3Attributes value was taken");
    HOST_CHECK_MSG(CheckEa(sizeof(nfs3_attrs) - 1) == STATUS_INVALID_PARAMETER,
                   "an NfsV3Attributes value shorter than nfs3_attrs was taken");
    HOST_CHECK_MSG(CheckEa(sizeof(nfs3_attrs)) == STATUS_SUCCESS, "an NfsV3Attributes value that holds nfs3_attrs was refused");
    Context.LowIoContext.ParamsFor.IoCtl.InputBufferLength = sizeof(Input);
    Context.LowIoContext.ParamsFor.IoCtl.pInputBuffer = Input;
    HOST_CHECK_MSG(nfs41_downcall(&Context) != STATUS_SUCCESS, "a downcall entry that could not be allocated was reported as done");
    CheckFileQuery();
    return HOST_CHECK_DONE();
}
