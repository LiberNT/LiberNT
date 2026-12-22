/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxSetFileInfo and the size callbacks of the write path: SET_INFO upcalls
 *              with the NT buffer of the class passed through
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * RDBSS hands the class's NT information buffer to the mini-redirector (RxpSetInfoMiniRdr,
 * rdbss.c:8047). For the classes of the SMB2 SET_INFO the NT layout is the wire layout
 * (FILE_BASIC_, FILE_DISPOSITION_, FILE_ALLOCATION_ and FILE_END_OF_FILE_INFORMATION), so the
 * buffer travels 1:1 in the record's data section and the engine forwards it untouched
 * (design section 20). A rename's target is a path in the caller's namespace; it is reduced
 * here to the name relative to the share, which is what the server resolves when
 * RootDirectory is 0 ([MS-SMB2] 2.2.34.1). Modelled on nfs41_SetFileInformation
 * (nfs41_driver.c:5731); RxSetRenameInfo (rdbss.c:9128) rebuilds a target directory into the
 * name before the mini-redirector sees it.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* the NT buffer of each class: its size is what goes on the wire */
static ULONG
MrxsmbSetInfoLength(FILE_INFORMATION_CLASS Class)
{
    switch (Class)
    {
    case FileBasicInformation:
        return sizeof(FILE_BASIC_INFORMATION);
    case FileDispositionInformation:
        return sizeof(FILE_DISPOSITION_INFORMATION);
    case FileAllocationInformation:
        return sizeof(FILE_ALLOCATION_INFORMATION);
    case FileEndOfFileInformation:
        return sizeof(FILE_END_OF_FILE_INFORMATION);
    default:
        return 0;
    }
}

/* the one SET_INFO upcall of an open: the class and its NT buffer */
static NTSTATUS
MrxsmbSendSetInfo(PRX_CONTEXT RxContext, PMRX_SRV_OPEN SrvOpen, FILE_INFORMATION_CLASS Class,
                  const VOID *Data, ULONG Length)
{
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_SET_INFO_PARAMS SetInfo;
    ULONG Returned;

    RtlZeroMemory(&SetInfo, sizeof(SetInfo));
    SetInfo.FileInformationClass = (ULONG)Class;
    if (!MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_SET_INFO, &SetInfo, sizeof(SetInfo)))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.Data = Data;
    Request.DataLength = Length;
    Request.DataCapacity = Length;
    return Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
}

/* the first bytes of Name are Prefix, ignoring case */
static BOOLEAN
MrxsmbStartsWith(PUNICODE_STRING Name, PUNICODE_STRING Prefix)
{
    UNICODE_STRING Head;

    if (Name->Length < Prefix->Length)
        return FALSE;
    Head.Buffer = Name->Buffer;
    Head.Length = Head.MaximumLength = Prefix->Length;
    return RtlCompareUnicodeString(&Head, Prefix, TRUE) == 0;
}

static VOID
MrxsmbSkipChars(PUNICODE_STRING Name, ULONG Bytes)
{
    Name->Buffer = (PWCH)((PCHAR)Name->Buffer + Bytes);
    Name->Length -= (USHORT)Bytes;
    Name->MaximumLength -= (USHORT)Bytes;
}

/*
 * The name of a rename target relative to the share. A full path names the file's own server
 * and share ('\server\share\dir\name', in the Win32 layer's NT form '\??\UNC\server\share\...';
 * or in the redirector's namespace, the NET_ROOT's name followed by the rest); anything else
 * with a separator is another device, except the FCB table's form ('\dir\name', relative to the
 * NET_ROOT), which RDBSS rebuilds a full-path rename's target from and which names a file of
 * the same share. A bare name renames within the file's directory, the simple rename of
 * fastfat (fileinfo.c:3086-3096).
 */
static NTSTATUS
MrxsmbRenameTarget(PMRX_SRV_OPEN SrvOpen, PUNICODE_STRING Target, PUNICODE_STRING Relative,
                   PWCH Buffer, ULONG BufferChars)
{
    PMRX_NET_ROOT NetRoot = SrvOpen->pVNetRoot->pNetRoot;
    PSMB2_SRVCALL Srv = (PSMB2_SRVCALL)NetRoot->pSrvCall->Context;
    UNICODE_STRING Name = *Target, Share, ShareCopy, Dir, Unc;
    WCHAR ShareBuffer[SMB2_MAX_NAME];
    ULONG i, DirChars, Start, Copy, NameChars;
    NTSTATUS status;

    /* the share of the file, as the CREATE upcall names it (ops.c, MrxsmbOpenNames) */
    Share = *NetRoot->pNetRootName;
    if (Share.Length > NetRoot->pSrvCall->pSrvCallName->Length)
    {
        Share.Buffer = (PWCH)((PCHAR)Share.Buffer + NetRoot->pSrvCall->pSrvCallName->Length);
        Share.Length -= (USHORT)NetRoot->pSrvCall->pSrvCallName->Length;
    }
    status = MrxsmbCopyName(&Share, &ShareCopy, ShareBuffer, SMB2_MAX_NAME);
    if (status != STATUS_SUCCESS)
        return status;
    RtlInitUnicodeString(&Unc, L"\\??\\UNC\\");

    if (MrxsmbStartsWith(&Name, &Unc))
    {
        /* the Win32 layer's NT form of a UNC name (RtlpDosDevicesUncPrefix, path.c:36):
         * 'server\share\dir\name' without its leading separator */
        MrxsmbSkipChars(&Name, Unc.Length);
    }
    else if (MrxsmbStartsWith(&Name, NetRoot->pNetRootName) &&
             (Name.Length == NetRoot->pNetRootName->Length ||
              Name.Buffer[NetRoot->pNetRootName->Length / sizeof(WCHAR)] == OBJ_NAME_PATH_SEPARATOR))
    {
        /* the redirector's own namespace: the NET_ROOT's name, then the rest */
        MrxsmbSkipChars(&Name, NetRoot->pNetRootName->Length);
        if (Name.Length == 0)
            return STATUS_OBJECT_NAME_INVALID;
        goto relative;
    }
    else if (Name.Length != 0 && Name.Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        /* the server's name after the separator is the full form ('\server\share\dir\name');
         * anything else is the FCB table's name of a file, relative to the NET_ROOT
         * ('\dir\name'), which is what RxSetRenameInfo rebuilds a full-path rename's target
         * from (rdbss.c:9175) */
        MrxsmbSkipChars(&Name, sizeof(WCHAR));
        if (!MrxsmbStartsWith(&Name, &Srv->Server))
            goto relative;
    }
    else
    {
        /* a bare name: the file's directory, a separator, the name */
        RtlInitEmptyUnicodeString(&Dir, NULL, 0);
        if (SrvOpen->pAlreadyPrefixedName != NULL)
            Dir = *SrvOpen->pAlreadyPrefixedName;
        DirChars = 0;
        for (i = Dir.Length / sizeof(WCHAR); i > 0; i--)
        {
            if (Dir.Buffer[i - 1] == OBJ_NAME_PATH_SEPARATOR)
            {
                DirChars = i;
                break;
            }
        }
        for (Start = 0; Start < DirChars && Dir.Buffer[Start] == OBJ_NAME_PATH_SEPARATOR; Start++)
            ;
        Copy = DirChars - Start;
        NameChars = Name.Length / sizeof(WCHAR);
        if (Copy + NameChars > BufferChars)
            return STATUS_NAME_TOO_LONG;
        if (Copy != 0)
            RtlCopyMemory(Buffer, Dir.Buffer + Start, Copy * sizeof(WCHAR));
        RtlCopyMemory(Buffer + Copy, Name.Buffer, Name.Length);
        Relative->Buffer = Buffer;
        Relative->Length = Relative->MaximumLength = (USHORT)((Copy + NameChars) * sizeof(WCHAR));
        return STATUS_SUCCESS;
    }

    /* a full path: the file's own server, its own share, a separator, then the name */
    if (!MrxsmbStartsWith(&Name, &Srv->Server))
        return STATUS_NOT_SAME_DEVICE;
    MrxsmbSkipChars(&Name, Srv->Server.Length);
    if (Name.Length < 2 * sizeof(WCHAR) || Name.Buffer[0] != OBJ_NAME_PATH_SEPARATOR)
        return STATUS_NOT_SAME_DEVICE;
    MrxsmbSkipChars(&Name, sizeof(WCHAR));
    if (!MrxsmbStartsWith(&Name, &ShareCopy))
        return STATUS_NOT_SAME_DEVICE;
    MrxsmbSkipChars(&Name, ShareCopy.Length);
    if (Name.Length == 0)
        return STATUS_OBJECT_NAME_INVALID;
    if (Name.Buffer[0] != OBJ_NAME_PATH_SEPARATOR)
        return STATUS_NOT_SAME_DEVICE;

relative:
    return MrxsmbCopyName(&Name, Relative, Buffer, BufferChars);
}

NTSTATUS NTAPI
MrxsmbSetFileInfo(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    PFCB Fcb = (PFCB)RxContext->pFcb;
    FILE_INFORMATION_CLASS Class = RxContext->Info.FileInformationClass;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_SET_INFO_PARAMS SetInfo;
    UNICODE_STRING Target, Relative;
    PWCH Buffer;
    ULONG Length, Chars, Returned;
    NTSTATUS status;

    Length = MrxsmbSetInfoLength(Class);
    if (Length == 0 && Class != FileRenameInformation && Class != FileLinkInformation)
        return STATUS_NOT_SUPPORTED;
    if (RxContext->Info.Buffer == NULL || SrvOpen == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlInitEmptyUnicodeString(&Relative, NULL, 0);
    Buffer = NULL;

    if (Class != FileRenameInformation && Class != FileLinkInformation)
    {
        FILE_BASIC_INFORMATION Basic;
        const VOID *Data = RxContext->Info.Buffer;

        if (RxContext->Info.Length < Length)
            return STATUS_INVALID_PARAMETER;
        /* the NT structure ends at FileAttributes: the four bytes of padding that follow it in
         * its 40-byte layout are the wire's EaSize, which the Samba server refuses unless zero,
         * and the caller's buffer holds anything there */
        if (Class == FileBasicInformation)
        {
            RtlZeroMemory(&Basic, sizeof(Basic));
            RtlCopyMemory(&Basic, Data, Length - sizeof(ULONG));
            Data = &Basic;
        }
        status = MrxsmbSendSetInfo(RxContext, SrvOpen, Class, Data, Length);
    }
    else
    {
        PFILE_RENAME_INFORMATION Rename = RxContext->Info.Buffer;

        C_ASSERT(FIELD_OFFSET(FILE_LINK_INFORMATION, RootDirectory) == FIELD_OFFSET(FILE_RENAME_INFORMATION, RootDirectory));
        C_ASSERT(FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) == FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName));

        if (RxContext->Info.Length < FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) ||
            Rename->FileNameLength == 0 || Rename->FileNameLength > 0xFFFEu ||
            Rename->FileNameLength > RxContext->Info.Length - FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName))
            return STATUS_INVALID_PARAMETER;
        /* RDBSS resolves a target directory into the name (rdbss.c:9160-9176): a handle left
         * here is one it did not resolve, and a handle is nothing the server can use */
        if (Rename->RootDirectory != NULL)
            return STATUS_NOT_SUPPORTED;
        RtlZeroMemory(&SetInfo, sizeof(SetInfo));
        SetInfo.FileInformationClass = (ULONG)Class;
        if (Rename->ReplaceIfExists)
            SetInfo.Flags |= SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS;
        if (!MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_SET_INFO, &SetInfo, sizeof(SetInfo)))
            return STATUS_CONNECTION_DISCONNECTED;
        Target.Buffer = Rename->FileName;
        Target.Length = Target.MaximumLength = (USHORT)Rename->FileNameLength;
        Chars = Target.Length / sizeof(WCHAR) + 1;
        if (SrvOpen->pAlreadyPrefixedName != NULL)
            Chars += SrvOpen->pAlreadyPrefixedName->Length / sizeof(WCHAR);
        Buffer = RxAllocatePoolWithTag(NonPagedPool, Chars * sizeof(WCHAR), SMB2_POOL_TAG);
        if (Buffer == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        status = MrxsmbRenameTarget(SrvOpen, &Target, &Relative, Buffer, Chars);
        if (status == STATUS_SUCCESS)
        {
            Request.Path = &Relative;
            status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
        }
        RxFreePool(Buffer);
    }
    if (status != STATUS_SUCCESS)
        return status;

    /* the FCB follows the server for the sizes; RDBSS keeps the attributes, the times and the
     * delete-on-close state itself (RxSetBasicInfo, RxSetDispositionInfo, rdbss.c:8958, 9061) */
    if (Fcb != NULL)
    {
        switch (Class)
        {
        case FileEndOfFileInformation:
            Fcb->Header.FileSize.QuadPart = ((PFILE_END_OF_FILE_INFORMATION)RxContext->Info.Buffer)->EndOfFile.QuadPart;
            Fcb->Header.ValidDataLength.QuadPart = Fcb->Header.FileSize.QuadPart; /* uncached: the server has every byte */
            if (Fcb->Header.AllocationSize.QuadPart < Fcb->Header.FileSize.QuadPart)
                Fcb->Header.AllocationSize.QuadPart = Fcb->Header.FileSize.QuadPart;
            break;
        case FileAllocationInformation:
            Fcb->Header.AllocationSize.QuadPart = ((PFILE_ALLOCATION_INFORMATION)RxContext->Info.Buffer)->AllocationSize.QuadPart;
            if (Fcb->Header.FileSize.QuadPart > Fcb->Header.AllocationSize.QuadPart)
            {
                /* an allocation below the end of the file truncates it */
                Fcb->Header.FileSize.QuadPart = Fcb->Header.AllocationSize.QuadPart;
                Fcb->Header.ValidDataLength.QuadPart = Fcb->Header.AllocationSize.QuadPart;
            }
            break;
        default:
            break;
        }
    }
    return STATUS_SUCCESS;
}

/*
 * MRxSetFileInfoAtCleanup: RDBSS asks at cleanup for the times and the end of a modified file
 * (RxAdjustFileTimesAndSize, rdbss.c:929-945) with the sizes of its own FCB, which an uncached
 * redirector never kept current; the server took every write, so there is nothing to send.
 */
NTSTATUS NTAPI
MrxsmbSetFileInfoAtCleanup(PRX_CONTEXT RxContext)
{
    UNREFERENCED_PARAMETER(RxContext);
    return STATUS_SUCCESS;
}

/*
 * MRxTruncate: the file is cut on the server to the size RDBSS decided (the FCB's,
 * FCB_STATE_TRUNCATE_ON_CLOSE, rdbss.c:2131-2135): the EOF SET_INFO is the truncation.
 */
NTSTATUS NTAPI
MrxsmbTruncate(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    PFCB Fcb = (PFCB)RxContext->pFcb;
    FILE_END_OF_FILE_INFORMATION EndOfFile;

    if (Fcb == NULL || SrvOpen == NULL)
        return STATUS_INVALID_PARAMETER;
    EndOfFile.EndOfFile.QuadPart = Fcb->Header.FileSize.QuadPart;
    return MrxsmbSendSetInfo(RxContext, SrvOpen, FileEndOfFileInformation, &EndOfFile, sizeof(EndOfFile));
}

/*
 * MRxZeroExtend: every write past the end of the file made the server extend it with zeroes,
 * so the file on the server is already what RDBSS asks for.
 */
NTSTATUS NTAPI
MrxsmbZeroExtend(PRX_CONTEXT RxContext)
{
    UNREFERENCED_PARAMETER(RxContext);
    return STATUS_SUCCESS;
}
