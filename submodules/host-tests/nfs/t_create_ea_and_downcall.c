/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NFS redirector checks the length of an NfsV3Attributes value and reports a failed downcall allocation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/nfs/nfs41_driver.c"
#include <hostrt.h>

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return NULL;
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
    return HOST_CHECK_DONE();
}
