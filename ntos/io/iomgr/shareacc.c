/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keeping track of who may share an open file with whom
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

#define IOP_SHARE_ACCESS_SKIP_LINK_DELETERS 0x00000080

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
IopReadAccessFlags(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PBOOLEAN Read,
    _Out_ PBOOLEAN Write,
    _Out_ PBOOLEAN Delete)
{
    *Read = FileObject->ReadAccess;
    *Write = FileObject->WriteAccess;
    *Delete = FileObject->DeleteAccess;
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
IoSetShareAccess(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_ PFILE_OBJECT FileObject,
    _Out_ PSHARE_ACCESS ShareAccess)
{
    BOOLEAN Read;
    BOOLEAN Write;
    BOOLEAN Delete;

    PAGED_CODE();

    Read = (DesiredAccess & (FILE_READ_DATA | FILE_EXECUTE)) != 0;
    Write = (DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    Delete = (DesiredAccess & DELETE) != 0;

    FileObject->ReadAccess = Read;
    FileObject->WriteAccess = Write;
    FileObject->DeleteAccess = Delete;

    if (!Read && !Write && !Delete)
    {
        ShareAccess->OpenCount = 0;
        ShareAccess->Readers = 0;
        ShareAccess->Writers = 0;
        ShareAccess->Deleters = 0;
        ShareAccess->SharedRead = 0;
        ShareAccess->SharedWrite = 0;
        ShareAccess->SharedDelete = 0;
        return;
    }

    FileObject->SharedRead = (DesiredShareAccess & FILE_SHARE_READ) != 0;
    FileObject->SharedWrite = (DesiredShareAccess & FILE_SHARE_WRITE) != 0;
    FileObject->SharedDelete = (DesiredShareAccess & FILE_SHARE_DELETE) != 0;

    ShareAccess->OpenCount = 1;
    ShareAccess->Readers = Read ? 1 : 0;
    ShareAccess->Writers = Write ? 1 : 0;
    ShareAccess->Deleters = Delete ? 1 : 0;
    ShareAccess->SharedRead = FileObject->SharedRead ? 1 : 0;
    ShareAccess->SharedWrite = FileObject->SharedWrite ? 1 : 0;
    ShareAccess->SharedDelete = FileObject->SharedDelete ? 1 : 0;
}

NTSTATUS
NTAPI
IoCheckShareAccess(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _In_ BOOLEAN Update)
{
    BOOLEAN Read;
    BOOLEAN Write;
    BOOLEAN Delete;
    BOOLEAN SharedRead;
    BOOLEAN SharedWrite;
    BOOLEAN SharedDelete;

    PAGED_CODE();

    Read = (DesiredAccess & (FILE_READ_DATA | FILE_EXECUTE)) != 0;
    Write = (DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    Delete = (DesiredAccess & DELETE) != 0;

    FileObject->ReadAccess = Read;
    FileObject->WriteAccess = Write;
    FileObject->DeleteAccess = Delete;

    if (!Read && !Write && !Delete) return STATUS_SUCCESS;

    SharedRead = (DesiredShareAccess & FILE_SHARE_READ) != 0;
    SharedWrite = (DesiredShareAccess & FILE_SHARE_WRITE) != 0;
    SharedDelete = (DesiredShareAccess & FILE_SHARE_DELETE) != 0;

    if ((Read && ShareAccess->SharedRead < ShareAccess->OpenCount) ||
        (Write && ShareAccess->SharedWrite < ShareAccess->OpenCount) ||
        (Delete && ShareAccess->SharedDelete < ShareAccess->OpenCount) ||
        (ShareAccess->Readers != 0 && !SharedRead) ||
        (ShareAccess->Writers != 0 && !SharedWrite) ||
        (ShareAccess->Deleters != 0 && !SharedDelete))
    {
        return STATUS_SHARING_VIOLATION;
    }

    if (!Update) return STATUS_SUCCESS;

    FileObject->SharedRead = SharedRead;
    FileObject->SharedWrite = SharedWrite;
    FileObject->SharedDelete = SharedDelete;

    ShareAccess->OpenCount++;

    if (Read) ShareAccess->Readers++;
    if (Write) ShareAccess->Writers++;
    if (Delete) ShareAccess->Deleters++;

    if (SharedRead) ShareAccess->SharedRead++;
    if (SharedWrite) ShareAccess->SharedWrite++;
    if (SharedDelete) ShareAccess->SharedDelete++;

    return STATUS_SUCCESS;
}

VOID
NTAPI
IoUpdateShareAccess(
    _Inout_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess)
{
    BOOLEAN Read;
    BOOLEAN Write;
    BOOLEAN Delete;

    PAGED_CODE();

    IopReadAccessFlags(FileObject, &Read, &Write, &Delete);

    if (!Read && !Write && !Delete) return;

    ShareAccess->OpenCount++;

    if (Read) ShareAccess->Readers++;
    if (Write) ShareAccess->Writers++;
    if (Delete) ShareAccess->Deleters++;

    if (FileObject->SharedRead) ShareAccess->SharedRead++;
    if (FileObject->SharedWrite) ShareAccess->SharedWrite++;
    if (FileObject->SharedDelete) ShareAccess->SharedDelete++;
}

VOID
NTAPI
IoRemoveShareAccess(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess)
{
    BOOLEAN Read;
    BOOLEAN Write;
    BOOLEAN Delete;

    PAGED_CODE();

    IopReadAccessFlags(FileObject, &Read, &Write, &Delete);

    if (!Read && !Write && !Delete) return;

    ASSERT(ShareAccess->OpenCount > 0);
    ShareAccess->OpenCount--;

    if (Read) ShareAccess->Readers--;
    if (Write) ShareAccess->Writers--;
    if (Delete) ShareAccess->Deleters--;

    if (FileObject->SharedRead) ShareAccess->SharedRead--;
    if (FileObject->SharedWrite) ShareAccess->SharedWrite--;
    if (FileObject->SharedDelete) ShareAccess->SharedDelete--;
}

#define IOP_LINK_SHARE_FLAGS (IO_CHECK_SHARE_ACCESS_UPDATE_SHARE_ACCESS | IO_CHECK_SHARE_ACCESS_DONT_UPDATE_FILE_OBJECT | \
                              IO_CHECK_SHARE_ACCESS_DONT_CHECK_READ | IO_CHECK_SHARE_ACCESS_DONT_CHECK_WRITE | \
                              IO_CHECK_SHARE_ACCESS_DONT_CHECK_DELETE | IO_CHECK_SHARE_ACCESS_FORCE_CHECK | \
                              IO_CHECK_SHARE_ACCESS_FORCE_USING_SCB)

static
ULONG
IopEffectiveShareAccess(
    _In_ ULONG DesiredShareAccess,
    _In_opt_ PBOOLEAN WritePermission)
{
    UNREFERENCED_PARAMETER(WritePermission);
    /* TODO: how the caller's write permission changes the sharing check is not known; Windows 11 leaves write sharing untouched */
    return DesiredShareAccess;
}

NTSTATUS
NTAPI
IoCheckShareAccessEx(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _In_ BOOLEAN Update,
    _In_opt_ PBOOLEAN WritePermission)
{
    PAGED_CODE();

    return IoCheckShareAccess(DesiredAccess, IopEffectiveShareAccess(DesiredShareAccess, WritePermission),
                              FileObject, ShareAccess, Update);
}

VOID
NTAPI
IoSetShareAccessEx(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_ PFILE_OBJECT FileObject,
    _Out_ PSHARE_ACCESS ShareAccess,
    _In_opt_ PBOOLEAN WritePermission)
{
    PAGED_CODE();

    IoSetShareAccess(DesiredAccess, IopEffectiveShareAccess(DesiredShareAccess, WritePermission), FileObject, ShareAccess);
}

NTSTATUS
NTAPI
IoCheckLinkShareAccess(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_opt_ PFILE_OBJECT FileObject,
    _Inout_opt_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess,
    _In_ ULONG IoShareAccessFlags)
{
    BOOLEAN Read, Write, Delete, SharedRead, SharedWrite, SharedDelete;
    ULONG DeleteOpens, DeleteShared, DeleteHolders;

    PAGED_CODE();
    ASSERT((IoShareAccessFlags & ~IOP_LINK_SHARE_FLAGS) == 0);

    Read = (DesiredAccess & (FILE_READ_DATA | FILE_EXECUTE)) != 0;
    Write = (DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    Delete = (DesiredAccess & DELETE) != 0;
    SharedRead = (DesiredShareAccess & FILE_SHARE_READ) != 0;
    SharedWrite = (DesiredShareAccess & FILE_SHARE_WRITE) != 0;
    SharedDelete = (DesiredShareAccess & FILE_SHARE_DELETE) != 0;

    if (FileObject != NULL && !(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_DONT_UPDATE_FILE_OBJECT))
    {
        FileObject->ReadAccess = Read;
        FileObject->WriteAccess = Write;
        FileObject->DeleteAccess = Delete;
    }

    if (!Read && !Write && !Delete && !(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_FORCE_CHECK))
        return STATUS_SUCCESS;

    if (ShareAccess != NULL)
    {
        if (!(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_DONT_CHECK_READ) &&
            ((Read && ShareAccess->SharedRead < ShareAccess->OpenCount) || (ShareAccess->Readers != 0 && !SharedRead)))
            return STATUS_SHARING_VIOLATION;
        if (!(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_DONT_CHECK_WRITE) &&
            ((Write && ShareAccess->SharedWrite < ShareAccess->OpenCount) || (ShareAccess->Writers != 0 && !SharedWrite)))
            return STATUS_SHARING_VIOLATION;
    }

    if (!(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_DONT_CHECK_DELETE))
    {
        if (LinkShareAccess != NULL && !(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_FORCE_USING_SCB))
        {
            DeleteOpens = LinkShareAccess->OpenCount;
            DeleteShared = LinkShareAccess->SharedDelete;
            DeleteHolders = LinkShareAccess->Deleters;
        }
        else if (ShareAccess != NULL)
        {
            DeleteOpens = ShareAccess->OpenCount;
            DeleteShared = ShareAccess->SharedDelete;
            DeleteHolders = ShareAccess->Deleters;
        }
        else
        {
            DeleteOpens = DeleteShared = DeleteHolders = 0;
        }
        if ((Delete && DeleteShared < DeleteOpens) || (DeleteHolders != 0 && !SharedDelete))
            return STATUS_SHARING_VIOLATION;
    }

    if (!(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_UPDATE_SHARE_ACCESS))
        return STATUS_SUCCESS;

    if (FileObject != NULL && !(IoShareAccessFlags & IO_CHECK_SHARE_ACCESS_DONT_UPDATE_FILE_OBJECT))
    {
        FileObject->SharedRead = SharedRead;
        FileObject->SharedWrite = SharedWrite;
        FileObject->SharedDelete = SharedDelete;
    }

    if (ShareAccess != NULL)
    {
        ShareAccess->OpenCount++;
        if (Read) ShareAccess->Readers++;
        if (Write) ShareAccess->Writers++;
        if (SharedRead) ShareAccess->SharedRead++;
        if (SharedWrite) ShareAccess->SharedWrite++;
        if (Delete) ShareAccess->Deleters++;
        if (SharedDelete) ShareAccess->SharedDelete++;
    }
    if (LinkShareAccess != NULL)
    {
        LinkShareAccess->OpenCount++;
        if (Delete) LinkShareAccess->Deleters++;
        if (SharedDelete) LinkShareAccess->SharedDelete++;
    }
    return STATUS_SUCCESS;
}

VOID
NTAPI
IoSetLinkShareAccess(
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG DesiredShareAccess,
    _Inout_ PFILE_OBJECT FileObject,
    _Out_ PSHARE_ACCESS ShareAccess,
    _Out_opt_ PLINK_SHARE_ACCESS LinkShareAccess,
    _In_ ULONG IoShareAccessFlags)
{
    BOOLEAN Ignoring;

    PAGED_CODE();

    FileObject->ReadAccess = (DesiredAccess & (FILE_READ_DATA | FILE_EXECUTE)) != 0;
    FileObject->WriteAccess = (DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    FileObject->DeleteAccess = (DesiredAccess & DELETE) != 0;
    Ignoring = IoIsFileObjectIgnoringSharing(FileObject);

    if (!FileObject->ReadAccess && !FileObject->WriteAccess && !FileObject->DeleteAccess)
    {
        RtlZeroMemory(ShareAccess, sizeof(*ShareAccess));
        return;
    }

    FileObject->SharedRead = (DesiredShareAccess & FILE_SHARE_READ) != 0;
    FileObject->SharedWrite = (DesiredShareAccess & FILE_SHARE_WRITE) != 0;
    FileObject->SharedDelete = (DesiredShareAccess & FILE_SHARE_DELETE) != 0;
    if ((LONG)IoShareAccessFlags < 0 && !FileObject->SharedRead)
        FileObject->SharedRead = TRUE;

    if (Ignoring)
    {
        RtlZeroMemory(ShareAccess, sizeof(*ShareAccess));
        return;
    }
    ShareAccess->OpenCount = 1;
    ShareAccess->Readers = FileObject->ReadAccess;
    ShareAccess->Writers = FileObject->WriteAccess;
    ShareAccess->Deleters = FileObject->DeleteAccess;
    ShareAccess->SharedRead = FileObject->SharedRead;
    ShareAccess->SharedWrite = FileObject->SharedWrite;
    ShareAccess->SharedDelete = FileObject->SharedDelete;
    if (LinkShareAccess != NULL)
    {
        LinkShareAccess->OpenCount++;
        if (!(IoShareAccessFlags & IOP_SHARE_ACCESS_SKIP_LINK_DELETERS))
            LinkShareAccess->Deleters += FileObject->DeleteAccess;
        LinkShareAccess->SharedDelete += FileObject->SharedDelete;
    }
}

static
VOID
IopAdjustLinkShareAccess(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess,
    _In_ ULONG Flags,
    _In_ LONG Delta)
{
    if (IoIsFileObjectIgnoringSharing(FileObject))
        return;
    if (!FileObject->ReadAccess && !FileObject->WriteAccess && !FileObject->DeleteAccess)
        return;

    ASSERT(Delta > 0 || ShareAccess->OpenCount > 0);
    ShareAccess->OpenCount += Delta;
    if (FileObject->ReadAccess) ShareAccess->Readers += Delta;
    if (FileObject->WriteAccess) ShareAccess->Writers += Delta;
    if (FileObject->SharedRead) ShareAccess->SharedRead += Delta;
    if (FileObject->SharedWrite) ShareAccess->SharedWrite += Delta;
    if (FileObject->DeleteAccess) ShareAccess->Deleters += Delta;
    if (FileObject->SharedDelete) ShareAccess->SharedDelete += Delta;
    if (LinkShareAccess != NULL)
    {
        ASSERT(Delta > 0 || LinkShareAccess->OpenCount > 0);
        LinkShareAccess->OpenCount += Delta;
        if (FileObject->DeleteAccess && !(Flags & IOP_SHARE_ACCESS_SKIP_LINK_DELETERS))
            LinkShareAccess->Deleters += Delta;
        if (FileObject->SharedDelete) LinkShareAccess->SharedDelete += Delta;
    }
}

VOID
NTAPI
IoUpdateLinkShareAccess(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess)
{
    PAGED_CODE();
    IopAdjustLinkShareAccess(FileObject, ShareAccess, LinkShareAccess, 0, 1);
}

VOID
NTAPI
IoUpdateLinkShareAccessEx(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess,
    _In_ ULONG IoShareAccessFlags)
{
    PAGED_CODE();
    IopAdjustLinkShareAccess(FileObject, ShareAccess, LinkShareAccess, IoShareAccessFlags, 1);
}

VOID
NTAPI
IoRemoveLinkShareAccess(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess)
{
    PAGED_CODE();
    IopAdjustLinkShareAccess(FileObject, ShareAccess, LinkShareAccess, 0, -1);
}

VOID
NTAPI
IoRemoveLinkShareAccessEx(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PSHARE_ACCESS ShareAccess,
    _Inout_opt_ PLINK_SHARE_ACCESS LinkShareAccess,
    _In_ ULONG IoShareAccessFlags)
{
    PAGED_CODE();
    IopAdjustLinkShareAccess(FileObject, ShareAccess, LinkShareAccess, IoShareAccessFlags, -1);
}
