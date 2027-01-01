/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     POSIX-semantics delete must be gated by image views but not by data views
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Contract basis: MS-FSCC 2.4.12 (updated 2025-11-21):
 *   FILE_DISPOSITION_POSIX_SEMANTICS: "the link is removed from the visible
 *   namespace as soon as the POSIX delete handle is closed, but the file's
 *   data streams remain accessible by other existing handles."
 *   FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK: "If not set and the
 *   FILE_DISPOSITION_POSIX_SEMANTICS flag is set; indicates the file can be
 *   deleted even if it has an image section."
 * Measured on Windows 11 10.0.26300.9457: DeleteFileW, whose kernel32 path
 * requests POSIX semantics, succeeds with a live read-only data mapping and
 * the name disappears at once, while a plain FileDispositionInfo is denied.
 * Measured on Windows 11 10.0.26200.9974: a running program or a loaded DLL
 * is refused with STATUS_CANNOT_DELETE with and without the forced check, in
 * contrast to the text above. POSIX semantics only lift the data view gate.
 */

#include "drivers/filesystems/ntfs_new/disposition.c"
#include <hostrt.h>

static BOOLEAN DataView, ImageView;
static ULONG Attributes;
static FileRecordHeader Header;

PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &Header; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *FileRecord, NtfsFileBasicInformation *Information)
{
    RtlZeroMemory(Information, sizeof(*Information));
    Information->FileAttributes = Attributes;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsTxfSetDisposition(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Flags, PBOOLEAN Handled)
{
    *Handled = FALSE;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER Size)
{
    return !DataView && !ImageView;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Sections, MMFLUSH_TYPE Type)
{
    return !ImageView && !(DataView && Type == MmFlushForDelete);
}

static VOID Expect(ULONG Flags, BOOLEAN Data, BOOLEAN Image, ULONG FileAttributes, NTSTATUS Expected)
{
    FILE_DISPOSITION_INFORMATION_EX Disposition = { .Flags = Flags };
    IO_STACK_LOCATION Stack = { .Parameters.SetFile.FileInformationClass = FileDispositionInformationEx };
    VolumeContextBlock Volume = { 0 };
    StreamContextBlock Stream = { 0 };
    FileContextBlock File = { .DesiredAccess = DELETE, .StreamCB = &Stream, .RequestedType = TypeData };
    FILE_OBJECT Object = { 0 };
    NTFS_CHANGE Change = { .VolCB = &Volume, .FileObject = &Object, .FileCB = &File, .Stack = &Stack, .Buffer = &Disposition };
    NTSTATUS Status;

    DataView = Data;
    ImageView = Image;
    Attributes = FileAttributes;
    Status = NtfsSetDisposition(&Change);
    HOST_CHECK_MSG(Status == Expected, "flags %x, data view %u, image view %u, attributes %x: %x", (unsigned)Flags, Data, Image,
                   (unsigned)FileAttributes, (unsigned)Status);
    HOST_CHECK(Stream.DeletePending == NT_SUCCESS(Expected) && Object.DeletePending == NT_SUCCESS(Expected));
}

int main(void)
{
    const ULONG Posix = FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS;
    const ULONG Forced = Posix | FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK;

    Expect(FILE_DISPOSITION_DELETE, FALSE, FALSE, 0, STATUS_SUCCESS);
    Expect(FILE_DISPOSITION_DELETE, TRUE, FALSE, 0, STATUS_CANNOT_DELETE);
    Expect(FILE_DISPOSITION_DELETE, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Expect(Posix, TRUE, FALSE, 0, STATUS_SUCCESS);
    Expect(Posix, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Expect(Forced, FALSE, FALSE, 0, STATUS_SUCCESS);
    Expect(Forced, TRUE, FALSE, 0, STATUS_CANNOT_DELETE);
    Expect(Forced, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Expect(Posix, TRUE, FALSE, FILE_ATTRIBUTE_READONLY, STATUS_CANNOT_DELETE);
    Expect(Posix | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE, TRUE, FALSE, FILE_ATTRIBUTE_READONLY, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
