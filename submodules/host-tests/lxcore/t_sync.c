/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count Linux name and ID opens and check synchronous I/O errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/lxcore.h"
#include <hostrt.h>
#ifndef MAXULONG64
#define MAXULONG64 UINT64_MAX
#endif

static LX_FILE File;
static LX_PROCESS Process;
static LX_MOUNT Mount;
static LONG LxVfsDirRenameGeneration;
static LONG64 LxVcacheGeneration;
static ULONG64 Cached;
static ULONG Names, Ids, Queries, Closes, Drops, Flushes, Options;
static NTSTATUS FlushStatus, IdStatus;

static PLX_FILE LxCallFile(PLX_CALL Call, ULONG Index) { return Call->Args[0] ? &File : NULL; }
VOID LxFileDereference(PLX_FILE Item) { HOST_CHECK(Item == &File); Drops++; }
static HANDLE LxMountNtRootHandle(PLX_MOUNT M) { return M; }
static ULONG64 LxVcacheGetFileId(PLX_PROCESS P, PCSTR Path) { return Cached; }
static VOID LxVcachePutFileId(PLX_PROCESS P, PCSTR Path, LONG64 Generation, ULONG64 Id) { Cached = Id; }
static LONG LxVfsOpenTmpfs(PLX_PROCESS P, PLX_NODE Node, ULONG Flags, ULONG Mode, PLX_FILE *Result) { return -LX_EIO; }
static VOID LxVfsNewOwner(PLX_PROCESS P, PCSTR Path, PULONG Mode, PULONG Uid, PULONG Gid) { *Uid = *Gid = 0; }
VOID LxVcacheInvalidate(VOID) { Cached = 0; }
VOID LxInotifyEvent(PLX_PROCESS P, PCSTR Path, ULONG Mask, BOOLEAN Removed) { }
LONG LxNtWriteLxAttributes(HANDLE H, ULONG Mode, ULONG Uid, ULONG Gid, ULONG64 Device, BOOLEAN WriteDevice) { return 0; }
PSTR LxStrDup(PCSTR Path) { return (PSTR)Path; }

PLX_FILE LxFileFromNtHandleOfType(HANDLE Handle, ULONG Flags, BOOLEAN Directory)
{
    File.Handle = Handle;
    File.Flags = Flags;
    File.Directory = Directory;
    return &File;
}

PLX_FILE LxFileFromNtHandle(HANDLE Handle, ULONG Flags)
{
    return LxFileFromNtHandleOfType(Handle, Flags, FALSE);
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attr, PIO_STATUS_BLOCK Iosb,
                            PLARGE_INTEGER Size, ULONG Attributes, ULONG Share, ULONG Disposition, ULONG Opt,
                            PVOID Ea, ULONG Length)
{
    HOST_CHECK(!!(Opt & FILE_WRITE_THROUGH) == !!(Options & LX_O_SYNC));
    HOST_CHECK(Opt & FILE_SYNCHRONOUS_IO_NONALERT);
    if (Opt & FILE_OPEN_BY_FILE_ID)
    {
        Ids++;
        HOST_CHECK(Disposition == FILE_OPEN && Attr->ObjectName->Length == sizeof(ULONG64));
        HOST_CHECK(Attr->ObjectName->Buffer && *(ULONG64 *)Attr->ObjectName->Buffer == 42);
        if (!NT_SUCCESS(IdStatus))
            return IdStatus;
        *Handle = &Ids;
    }
    else
    {
        Names++;
        *Handle = &Names;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &Names);
    Closes++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Size,
                                      FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Handle == &Names && Class == FileInternalInformation);
    ((PFILE_INTERNAL_INFORMATION)Info)->IndexNumber.QuadPart = 42;
    Queries++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Handle == File.Handle);
    Flushes++;
    return Iosb->Status = FlushStatus;
}

#include "sync_error.h"
#include "sync_open.h"
#include "sync_flush.h"

static VOID Open(BOOLEAN Exists, BOOLEAN Warm, ULONG Flags, NTSTATUS Reopen)
{
    LX_NODE Node = {0};
    PLX_FILE Result;
    BOOLEAN Hit = Warm && NT_SUCCESS(Reopen);

    Node.Mount = &Mount;
    Node.Path = "/file";
    RtlInitUnicodeString(&Node.NtPath, L"\\file");
    Node.Type = LX_S_IFREG;
    Node.Exists = Exists;
    Mount.Kind = LxFsNt;
    Cached = Warm ? 42 : 0;
    IdStatus = Reopen;
    Names = Ids = Queries = Closes = 0;
    Options = Flags;
    HOST_CHECK(LxVfsOpenNode(&Process, &Node, Flags | LX_O_RDWR | LX_O_CREAT, 0600, &Result) == 0);
    HOST_CHECK(Result == &File && File.Handle == (NT_SUCCESS(Reopen) ? &Ids : &Names));
    HOST_CHECK(Names == !Hit && Ids == Warm + !Hit && Queries == !Hit);
    HOST_CHECK(Closes == (!Hit && NT_SUCCESS(Reopen)));
    HOST_CHECK((File.Flags & LX_O_SYNC) == Flags);
}

int main(void)
{
    LX_CALL Call = {0};
    ULONG Index;
    ULONG Flags[] = {0, LX_O_DSYNC, LX_O_SYNC};

    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
    {
        Open(FALSE, FALSE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, FALSE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, TRUE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, TRUE, Flags[Index], STATUS_NOT_SUPPORTED);
    }
    HOST_CHECK(LxSysFsync(&Call) == -LX_EBADF && !Drops);
    Call.Args[0] = 3;
    HOST_CHECK(LxSysFsync(&Call) == 0 && Flushes == 1 && Drops == 1);
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(LxSysFsync(&Call) == -LX_EIO && Flushes == 2 && Drops == 2);
    FlushStatus = STATUS_DISK_FULL;
    HOST_CHECK(LxSysFsync(&Call) == -LX_ENOSPC && Flushes == 3 && Drops == 3);
    File.Type = LX_S_IFIFO;
    HOST_CHECK(LxSysFsync(&Call) == -LX_EINVAL && Flushes == 3 && Drops == 4);
    return HOST_CHECK_DONE();
}
