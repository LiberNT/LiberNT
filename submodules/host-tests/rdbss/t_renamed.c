/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder that was renamed while it is open is searched under its new name, and reports the one it was opened by
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static ULONG Allocations, Limit = ~0u;
static NTSTATUS Answer;
static ULONG Asked;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    if (Allocations >= Limit)
        return NULL;
    Allocations++;
    return malloc(Bytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    Allocations--;
    free(Memory);
}

static MINIRDR_DISPATCH Dispatch;
static NET_ROOT NetRoot;
static V_NET_ROOT Share;
static SRV_OPEN SrvOpen;
static FOBX Fobx;
static FCB Fcb;
static ERESOURCE FcbResource;

static NTSTATUS NTAPI SetFileInfo(PRX_CONTEXT RxContext) { Asked++; return Answer; }

/* the target as the I/O manager gives it: a bare name, or an open of the target's folder */
static NTSTATUS Rename(PCWSTR Target, FILE_INFORMATION_CLASS Class, ULONG Bytes)
{
    static union { FILE_RENAME_INFORMATION Info; UCHAR Bytes[4096]; } Buffer;
    FCB Folder = { 0 };
    FILE_OBJECT FileObject = { 0 };
    IO_STACK_LOCATION Stack = { 0 };
    RX_CONTEXT Context = { 0 };
    IRP Irp = { 0 };
    NTSTATUS Status;
    ULONG Length = (ULONG)wcslen(Target) * sizeof(WCHAR);

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Info.FileNameLength = Bytes != 0 ? Bytes : Length;
    memcpy(Buffer.Info.FileName, Target, Length);
    Stack.Parameters.SetFile.Length = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Length;
    Stack.Parameters.SetFile.FileInformationClass = Class;
    if (Target[0] == L'\\')
    {
        Folder.Header.NodeTypeCode = RDBSS_NTC_OPENTARGETDIR_FCB;
        Folder.pNetRoot = Fcb.pNetRoot;
        RtlInitUnicodeString(&Folder.FcbTableEntry.Path, Target);
        FileObject.FsContext = &Folder;
        Stack.Parameters.SetFile.FileObject = &FileObject;
    }
    Irp.AssociatedIrp.SystemBuffer = &Buffer;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.pFcb = (PMRX_FCB)&Fcb;
    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    ExAcquireResourceExclusiveLite(&FcbResource, TRUE);
    Status = RxSetRenameInfo(&Context);
    ExReleaseResourceLite(&FcbResource);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    return Status;
}

static const char *Text(PCWSTR Name, ULONG Bytes)
{
    static char Buffer[600];
    ULONG i;

    for (i = 0; i < Bytes / sizeof(WCHAR) && i < sizeof(Buffer) - 1; i++)
        Buffer[i] = (char)Name[i];
    Buffer[i] = 0;
    return Buffer;
}

static VOID CheckAt(ULONG Line, const char *Now)
{
    char Expected[600];
    union { FILE_NAME_INFORMATION Info; UCHAR Bytes[600]; } Name;
    UNICODE_STRING File = RTL_CONSTANT_STRING(L"a.txt"), Full = { 0 };
    FILE_OBJECT FileObject = { 0 };
    IO_STACK_LOCATION Stack = { 0 };
    RX_CONTEXT Context = { 0 };
    NET_ROOT_TYPE Type;

    HOST_CHECK(RxCanonicalizeRelativeName(&Context, &Fcb, &Fobx, &File, &Full, &Type) == STATUS_SUCCESS);
    snprintf(Expected, sizeof(Expected), "\\;:0\\nas\\data%s\\a.txt", Now);
    HOST_CHECK_MSG(!strcmp(Text(Full.Buffer, Full.Length), Expected), "line %u: the file is looked for at %s", (unsigned)Line,
                   Text(Full.Buffer, Full.Length));
    ExFreePoolWithTag(Full.Buffer, 0);

    Stack.FileObject = &FileObject;
    Context.CurrentIrpSp = &Stack;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    Context.Info.LengthRemaining = sizeof(Name);
    HOST_CHECK(RxQueryNameInfo(&Context, &Name.Info) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Text(Name.Info.FileName, Name.Info.FileNameLength), "\\nas\\data\\dir\\old"),
                   "line %u: the open folder says it is %s", (unsigned)Line, Text(Name.Info.FileName, Name.Info.FileNameLength));
    HOST_CHECK(NetRoot.FcbTable.TableLock.ActiveCount == 0);
}

#define Check(Now) CheckAt(__LINE__, Now)

int main(void)
{
    static WCHAR Opened[] = L"\\dir\\old", Long[1000];
    ULONG i;

    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxSetFileInfo = SetFileInfo;
    RxInitializeFcbTable(&NetRoot.FcbTable, TRUE);
    NetRoot.Type = NET_ROOT_DISK;
    RtlInitUnicodeString(&NetRoot.PrefixEntry.Prefix, L"\\nas\\data");
    NodeType(&Share) = RDBSS_NTC_V_NETROOT;
    Share.NetRoot = &NetRoot;
    RtlInitUnicodeString(&Share.PrefixEntry.Prefix, L"\\;:0\\nas\\data");
    SrvOpen.pVNetRoot = (PMRX_V_NET_ROOT)&Share;
    NodeType(&Fobx) = RDBSS_NTC_FOBX;
    Fobx.Flags = FOBX_FLAG_UNC_NAME;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    NodeType(&Fcb) = RDBSS_NTC_STORAGE_TYPE_DIRECTORY;
    ExInitializeResourceLite(&FcbResource);
    Fcb.Header.Resource = &FcbResource;
    Fcb.NodeReferenceCount = 2;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fcb.VNetRoot = &Share;
    Fcb.MRxDispatch = &Dispatch;
    RtlInitUnicodeString(&Fcb.PrivateAlreadyPrefixedName, Opened);
    Fcb.FcbTableEntry.Path = Fcb.PrivateAlreadyPrefixedName;
    ExAcquireResourceExclusiveLite(&NetRoot.FcbTable.TableLock, TRUE);
    RxFcbTableInsertFcb(&NetRoot.FcbTable, &Fcb);
    ExReleaseResourceLite(&NetRoot.FcbTable.TableLock);
    Check("\\dir\\old");

    Answer = STATUS_SUCCESS;
    HOST_CHECK(Rename(L"\\else\\a much longer name", FileRenameInformation, 0) == STATUS_SUCCESS);
    Check("\\else\\a much longer name");
    HOST_CHECK(Rename(L"n", FileRenameInformation, 0) == STATUS_SUCCESS);
    Check("\\else\\n");
    HOST_CHECK(Rename(L"\\top", FileRenameInformation, 0) == STATUS_SUCCESS);
    Check("\\top");
    HOST_CHECK(Rename(L"new", FileRenameInformation, 0) == STATUS_SUCCESS);
    Check("\\new");
    HOST_CHECK_MSG(Allocations == 1, "%u names are kept", (unsigned)Allocations);

    /* a second name is no new name, and a server that refuses changes nothing */
    HOST_CHECK(Rename(L"\\link", FileLinkInformation, 0) == STATUS_SUCCESS);
    HOST_CHECK(Rename(L"link", FileLinkInformation, 0) == STATUS_SUCCESS);
    Answer = STATUS_OBJECT_NAME_COLLISION;
    HOST_CHECK(Rename(L"\\taken", FileRenameInformation, 0) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Rename(L"taken", FileRenameInformation, 0) == STATUS_OBJECT_NAME_COLLISION);
    Check("\\new");

    /* what can't be remembered isn't asked of the server */
    Answer = STATUS_SUCCESS;
    Asked = 0;
    for (Limit = Allocations; Rename(L"\\more", FileRenameInformation, 0) == STATUS_INSUFFICIENT_RESOURCES; Limit++)
        HOST_CHECK(Asked == 0);
    Check("\\more");
    Limit = Allocations;
    HOST_CHECK(Rename(L"less", FileRenameInformation, 0) == STATUS_INSUFFICIENT_RESOURCES && Asked == 1);
    Limit = ~0u;
    HOST_CHECK(Rename(L"less", FileRenameInformation, 1000) == STATUS_INVALID_PARAMETER && Asked == 1);
    HOST_CHECK(Rename(L"less", FileRenameInformation, 7) == STATUS_INVALID_PARAMETER && Asked == 1);
    Check("\\more");
    HOST_CHECK(Allocations == 1);

    for (i = 0; i < RTL_NUMBER_OF(Long) - 1; i++)
        Long[i] = L'x';
    HOST_CHECK(Rename(Long, FileRenameInformation, 0) == STATUS_SUCCESS && Fcb.FcbTableEntry.Path.Length == sizeof(Long));
    HOST_CHECK(Rename(L"short", FileRenameInformation, 0) == STATUS_SUCCESS);
    Check("\\short");
    RxFreeRenamedPath(&Fcb);
    HOST_CHECK_MSG(Allocations == 0, "%u names are left", (unsigned)Allocations);
    return HOST_CHECK_DONE();
}
