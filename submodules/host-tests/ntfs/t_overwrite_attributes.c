/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Recheck protected attributes under the NTFS overwrite lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "createdisk.h"

static ULONG Changed;
static BOOLEAN Map;

static VOID ChangeFile(VOID)
{
    Disk.Attributes |= Changed;
    Mapped = Map;
}

static VOID CheckOverwrite(UCHAR Disposition, ULONG Attributes, ULONG Requested, NTSTATUS Expected)
{
    BOOLEAN Allowed = NT_SUCCESS(Expected), Backing = Failure.Call == BackingCall;
    PStreamContextBlock Holder;
    FILE_OBJECT File;

    Records = 0;
    Mount();
    Disk.Attributes = FILE_ATTRIBUTE_ARCHIVE;
    Disk.Size = 4096;
    Disk.Backed = TRUE;
    Holder = OpenStream(NULL);
    Holder->CommonFCBHeader.ValidDataLength.QuadPart = 512;
    Changed = Attributes;
    AtOplock = ChangeFile;
    Mapped = FALSE;

    HOST_CHECK_MSG(Open(Disposition, Requested, &File) == Expected, "disposition %u, 0x%x over 0x%x", Disposition,
                   Requested, Attributes);
    HOST_CHECK(Calls[ReadCall] == 1 && Calls[BackingCall] == (Allowed || Backing));
    HOST_CHECK(Calls[ListCall] == Allowed && Calls[SizeCall] == Allowed && Calls[AttributeCall] == Allowed);
    HOST_CHECK(!Calls[DeleteCall] && Disk.Backed == !Allowed);
    HOST_CHECK(Disk.Attributes == (Allowed ? Requested : Attributes) + FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK(Disk.Size == (Allowed ? 0 : 4096));
    HOST_CHECK(Holder->CommonFCBHeader.FileSize.QuadPart == (Allowed ? 0 : 4096));
    HOST_CHECK(Holder->CommonFCBHeader.ValidDataLength.QuadPart == (Allowed ? 0 : 512));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Holder->MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Holder->PagingIoResource));
    HOST_CHECK(Holder->ReferenceCount == 1 + Allowed && Holder->UncleanCount == Allowed);
    HOST_CHECK(Holder->ShareAccess.OpenCount == Allowed);
    HOST_CHECK(UsnReason == (Allowed ? USN_REASON_DATA_TRUNCATION : 0));
    HOST_CHECK(!!(File.Flags & FO_FILE_SIZE_CHANGED) == Allowed);
}

int main(void)
{
    ULONG Both = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
    FILE_OBJECT File;

    CheckOverwrite(FILE_OVERWRITE, FILE_ATTRIBUTE_HIDDEN, 0, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE_IF, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_HIDDEN, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_SUPERSEDE, Both, FILE_ATTRIBUTE_SYSTEM, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE, FILE_ATTRIBUTE_READONLY, 0, STATUS_ACCESS_DENIED);
    CheckOverwrite(FILE_OVERWRITE_IF, Both, Both, STATUS_SUCCESS);
    CheckOverwrite(FILE_OVERWRITE, 0, 0, STATUS_SUCCESS);
    CheckOverwrite(FILE_SUPERSEDE, 0, Both, STATUS_SUCCESS);

    Map = TRUE;
    CheckOverwrite(FILE_OVERWRITE, 0, 0, STATUS_USER_MAPPED_FILE);
    CheckOverwrite(FILE_OVERWRITE_IF, 0, Both, STATUS_USER_MAPPED_FILE);
    CheckOverwrite(FILE_SUPERSEDE, 0, 0, STATUS_USER_MAPPED_FILE);
    Map = FALSE;

    Failure.Number = 1;
    Failure.Status = STATUS_IO_DEVICE_ERROR;
    Failure.Call = ReadCall;
    CheckOverwrite(FILE_SUPERSEDE, 0, Both, STATUS_IO_DEVICE_ERROR);
    Failure.Call = BackingCall;
    CheckOverwrite(FILE_SUPERSEDE, 0, Both, STATUS_IO_DEVICE_ERROR);
    Failure.Call = NoCall;

    /* An open for writes that keeps the data takes it out of the backing file at once */
    Records = 0;
    Mount();
    Disk.Attributes = FILE_ATTRIBUTE_ARCHIVE;
    Disk.Size = 4096;
    Disk.Backed = TRUE;
    AtOplock = NULL;
    Mapped = FALSE;
    HOST_CHECK(Open(FILE_OPEN, 0, &File) == STATUS_SUCCESS);
    HOST_CHECK(!Disk.Backed && Disk.Size == 4096 && (File.Flags & FO_FILE_MODIFIED));
    return HOST_CHECK_DONE();
}
