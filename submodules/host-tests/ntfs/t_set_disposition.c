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

#include "drivers/filesystems/ntfs_new/fileinfo.c"
#include <hostrt.h>

static VolumeContextBlock Volume;
static FileContextBlock File;
static StreamContextBlock Stream;
static NTFS_NATIVE_LCB Link;
static FILE_OBJECT Object;
static LIST_ENTRY Parent;
static FileRecordHeader Header;
static BOOLEAN DataView, ImageView, ReadOnlyVolume;
static ULONG Attributes, Notified;

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER NewSize)
{
    HOST_CHECK(Sections == &Stream.SectionObjectPointers && NewSize == NULL);
    return !DataView;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Sections, MMFLUSH_TYPE Type)
{
    HOST_CHECK(Sections == &Stream.SectionObjectPointers);
    return !ImageView && !(Type == MmFlushForDelete && DataView);
}

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Vol) { return ReadOnlyVolume; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Rec) { return &Header; }

NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord Rec, PNtfsFileBasicInformation Out)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->FileAttributes = Attributes;
    return STATUS_SUCCESS;
}

VOID NtfsSetLinkDeletePending(PFileContextBlock FileCB, BOOLEAN DeletePending)
{
    HOST_CHECK(FileCB == &File);
    File.DeletePending = DeletePending;
}

VOID NTAPI FsRtlNotifyFullChangeDirectory(PNOTIFY_SYNC Sync, PLIST_ENTRY List, PVOID FsContext, PSTRING Name,
                                          BOOLEAN Tree, BOOLEAN IgnoreBuffer, ULONG Filter, PIRP Irp,
                                          PCHECK_FOR_TRAVERSE_ACCESS Traverse, PSECURITY_SUBJECT_CONTEXT Subject)
{
    HOST_CHECK(List == &Volume.NotifyList && FsContext == Object.FsContext && Irp == NULL);
    Notified++;
}

static VOID Reset(VOID)
{
    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&File, sizeof(File));
    RtlZeroMemory(&Stream, sizeof(Stream));
    RtlZeroMemory(&Object, sizeof(Object));
    InitializeListHead(&Parent);
    InsertTailList(&Parent, &Link.ParentEntry);
    File.DesiredAccess = DELETE;
    File.StreamCB = &Stream;
    File.NativeCcb.Lcb = &Link;
    Object.FsContext = &File;
    DataView = ImageView = ReadOnlyVolume = FALSE;
    Attributes = Notified = 0;
}

static VOID Check(ULONG Flags, BOOLEAN Data, BOOLEAN Image, ULONG FileAttributes, NTSTATUS Expected)
{
    NTSTATUS Status;

    Reset();
    DataView = Data;
    ImageView = Image;
    Attributes = FileAttributes;
    Status = NtfsSetDisposition(&Volume, &File, &Object, Flags);
    HOST_CHECK_MSG(Status == Expected, "flags %x, data %u, image %u, attributes %x: 0x%08x, expected 0x%08x", Flags,
                   Data, Image, FileAttributes, Status, Expected);
    HOST_CHECK(File.DeletePending == NT_SUCCESS(Expected));
    HOST_CHECK(!!File.PosixDelete == (NT_SUCCESS(Expected) && (Flags & FILE_DISPOSITION_POSIX_SEMANTICS)));
}

#define POSIX (FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS)
#define FORCED (POSIX | FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK)

int main(void)
{
    static WCHAR StreamName[] = L"s";

    /* Any view stops a plain delete */
    Check(FILE_DISPOSITION_DELETE, TRUE, FALSE, 0, STATUS_CANNOT_DELETE);
    Check(FILE_DISPOSITION_DELETE, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Check(FILE_DISPOSITION_DELETE, FALSE, FALSE, 0, STATUS_SUCCESS);

    /* An image always stops a POSIX delete, a data view only when the check is forced */
    Check(POSIX, TRUE, FALSE, 0, STATUS_SUCCESS);
    Check(POSIX, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Check(FORCED, FALSE, TRUE, 0, STATUS_CANNOT_DELETE);
    Check(FORCED, FALSE, FALSE, 0, STATUS_SUCCESS);
    Check(FORCED, TRUE, FALSE, 0, STATUS_CANNOT_DELETE);
    Check(POSIX, TRUE, FALSE, FILE_ATTRIBUTE_READONLY, STATUS_CANNOT_DELETE);
    Check(POSIX | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE, TRUE, FALSE, FILE_ATTRIBUTE_READONLY, STATUS_SUCCESS);
    Check(0x80000000, FALSE, FALSE, 0, STATUS_INVALID_PARAMETER);

    Reset();
    File.DesiredAccess = FILE_READ_DATA;
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, POSIX) == STATUS_ACCESS_DENIED);
    Reset();
    ReadOnlyVolume = TRUE;
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, POSIX) == STATUS_MEDIA_WRITE_PROTECTED);
    Reset();
    InitializeListHead(&Link.ParentEntry);
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, POSIX) == STATUS_DELETE_PENDING && !File.DeletePending);

    /* The two forms on close only change the create option of this handle */
    Reset();
    DataView = ImageView = TRUE;
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, POSIX | FILE_DISPOSITION_ON_CLOSE) == STATUS_SUCCESS);
    HOST_CHECK(File.CreateOptions == FILE_DELETE_ON_CLOSE && !File.DeletePending);
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, FILE_DISPOSITION_ON_CLOSE) == STATUS_SUCCESS);
    HOST_CHECK(File.CreateOptions == 0);

    /* A named stream is marked on its own, not the link of the file */
    Reset();
    File.RequestedType = TypeData;
    File.RequestedStream = StreamName;
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, FILE_DISPOSITION_DELETE) == STATUS_SUCCESS);
    HOST_CHECK(Stream.DeletePending && Object.DeletePending && !File.DeletePending);
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, 0) == STATUS_SUCCESS);
    HOST_CHECK(!Stream.DeletePending && !Object.DeletePending);

    Reset();
    File.FileDir = (PVOID)&Header;
    Volume.NotifySync = (PVOID)&Header;
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, POSIX) == STATUS_SUCCESS && Notified == 1);
    HOST_CHECK(NtfsSetDisposition(&Volume, &File, &Object, 0) == STATUS_SUCCESS && Notified == 1 && !File.DeletePending);
    return HOST_CHECK_DONE();
}
