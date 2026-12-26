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
 *
 * NtfsSetDisposition is extracted verbatim from the production fileinfo.c at
 * build time (host_extract); this file supplies only the shim types and the
 * configurable memory-manager gate mocks around it. A live data
 * view means MmCanFileBeTruncated and the delete form of MmFlushImageSection
 * fail; an image section means MmFlushImageSection fails. On the unfixed
 * source the POSIX rows resolve to STATUS_CANNOT_DELETE because the gates are
 * unconditional, so the test fails behaviorally.
 */

#include <stdio.h>
#include <string.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef void VOID;

#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#define STATUS_CANNOT_DELETE ((NTSTATUS)0xC0000121L)
#define STATUS_MEDIA_WRITE_PROTECTED ((NTSTATUS)0xC00000A2L)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056L)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)

#define FILE_DISPOSITION_DELETE 0x1u
#define FILE_DISPOSITION_POSIX_SEMANTICS 0x2u
#define FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK 0x4u
#define FILE_DISPOSITION_ON_CLOSE 0x8u
#define FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE 0x10u
#define DELETE 0x10000u
#define FILE_ATTRIBUTE_READONLY 0x1u
typedef enum { MmFlushForDelete, MmFlushForWrite } MMFLUSH_TYPE;
#define TypeData 0x80u
#define FILE_DELETE_ON_CLOSE 0x1000u
#define NTAPI
#define _In_
#define _Inout_

typedef struct SOP { int Unused; } SOP;
typedef SOP *PSECTION_OBJECT_POINTERS;

/* ---- minimal type scaffolding mirroring the driver ---- */
typedef struct StreamContextBlockShim
{
    SOP SectionObjectPointers;
    BOOLEAN DeletePending;
} StreamContextBlockShim;
typedef struct LcbShim { ULONG CleanupCount; } LcbShim;
typedef struct NativeCcbShim { LcbShim *Lcb; } NativeCcbShim;
typedef struct FileContextBlockShim
{
    ULONG DesiredAccess;
    NativeCcbShim NativeCcb;
    StreamContextBlockShim *StreamCB;
    BOOLEAN PosixDelete;
    BOOLEAN DeletePending;
    ULONG CreateOptions;
    void *FileDir;
    ULONG RequestedType;
    const unsigned short *RequestedStream;
    void *FileRec;
} FileContextBlockShim;
typedef FileContextBlockShim *PFileContextBlock;
typedef struct VolumeContextBlockShim { void *NotifySync; void *DiskVolume; void *NotifyList; } VolumeContextBlockShim;
typedef VolumeContextBlockShim *PVolumeContextBlock;
typedef struct FILE_OBJECT { BOOLEAN DeletePending; void *FsContext; } FILE_OBJECT;
typedef FILE_OBJECT *PFILE_OBJECT;
typedef struct NtfsFileBasicInformation { ULONG FileAttributes; char Rest[64]; } NtfsFileBasicInformation;

/* ---- configurable mock state ---- */
static BOOLEAN MockCanTruncate = TRUE;
static BOOLEAN MockFlushImage = TRUE;
static ULONG MockFileAttributes = 0;

static BOOLEAN MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionObjectPointers, void *NewSize)
{
    (void)SectionObjectPointers; (void)NewSize;
    return MockCanTruncate;
}

static BOOLEAN MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionObjectPointers, MMFLUSH_TYPE FlushType)
{
    (void)SectionObjectPointers;
    if (FlushType == MmFlushForDelete && !MockCanTruncate)
        return FALSE;
    return MockFlushImage;
}

static NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB; (void)FileCB;
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsFileRecordGetBasicInformation(void *FileRec, NtfsFileBasicInformation *Out)
{
    (void)FileRec;
    memset(Out, 0, sizeof(*Out));
    Out->FileAttributes = MockFileAttributes;
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsCheckDirectoryEmpty(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB; (void)FileCB;
    return STATUS_SUCCESS;
}

static BOOLEAN NtfsVolumeIsReadOnly(void *DiskVolume)
{
    (void)DiskVolume;
    return FALSE;
}

static BOOLEAN NtfsIsLinkDetached(LcbShim *Lcb)
{
    (void)Lcb;
    return FALSE;
}

static void NtfsSetLinkDeletePending(PFileContextBlock FileCB, BOOLEAN Value)
{
    FileCB->DeletePending = Value;
}

static void FsRtlNotifyFullChangeDirectory(void *NotifySync, void *NotifyList, void *FsContext, void *FileName,
                                           int Action, int Filter, ULONG Length, void *Buffer, void *Data, void *More)
{
    (void)NotifySync; (void)NotifyList; (void)FsContext; (void)FileName;
    (void)Action; (void)Filter; (void)Length; (void)Buffer; (void)Data; (void)More;
}

#include "setdisposition_extracted.inc"

static int Failures;
static void Expect(const char *Name, NTSTATUS Actual, NTSTATUS Wanted)
{
    if (Actual != Wanted)
    {
        fprintf(stderr, "FAIL: %s: got 0x%08lx, want 0x%08lx\n",
                Name, (unsigned long)Actual, (unsigned long)Wanted);
        ++Failures;
    }
}

/* Drive the extracted function with a live-mapping scenario. */
static NTSTATUS Run(ULONG Flags, BOOLEAN CanTruncate, BOOLEAN FlushImage, ULONG FileAttributes)
{
    VolumeContextBlockShim VolCB;
    StreamContextBlockShim StreamCB;
    LcbShim Lcb;
    FileContextBlockShim FileCB;
    FILE_OBJECT FileObject;

    memset(&VolCB, 0, sizeof VolCB);
    memset(&StreamCB, 0, sizeof StreamCB);
    memset(&Lcb, 0, sizeof Lcb);
    memset(&FileCB, 0, sizeof FileCB);
    memset(&FileObject, 0, sizeof FileObject);

    FileCB.DesiredAccess = DELETE;
    FileCB.StreamCB = &StreamCB;
    FileCB.NativeCcb.Lcb = &Lcb;
    Lcb.CleanupCount = 1;
    MockCanTruncate = CanTruncate;
    MockFlushImage = FlushImage;
    MockFileAttributes = FileAttributes;

    return NtfsSetDisposition(&VolCB, &FileCB, &FileObject, Flags);
}

int main(void)
{
    /* Legacy rows: the gates apply without POSIX semantics. */
    Expect("plain delete, live data view",
           Run(FILE_DISPOSITION_DELETE, FALSE, TRUE, 0), STATUS_CANNOT_DELETE);
    Expect("plain delete, image section",
           Run(FILE_DISPOSITION_DELETE, TRUE, FALSE, 0), STATUS_CANNOT_DELETE);
    Expect("plain delete, nothing mapped",
           Run(FILE_DISPOSITION_DELETE, TRUE, TRUE, 0), STATUS_SUCCESS);

    /* POSIX rows: images always gate; data views gate only when forced. */
    Expect("posix delete, live data view",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS, FALSE, TRUE, 0), STATUS_SUCCESS);
    Expect("posix delete, image section",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS, TRUE, FALSE, 0), STATUS_CANNOT_DELETE);
    Expect("posix+force delete, image section",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS |
               FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK, TRUE, FALSE, 0), STATUS_CANNOT_DELETE);
    Expect("posix+force delete, no image",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS |
               FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK, TRUE, TRUE, 0), STATUS_SUCCESS);
    Expect("posix+force delete, live data view",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS |
               FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK, FALSE, TRUE, 0), STATUS_CANNOT_DELETE);

    /* Orthogonal rows stay intact. */
    Expect("posix delete of read-only file",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS, FALSE, TRUE,
               FILE_ATTRIBUTE_READONLY), STATUS_CANNOT_DELETE);
    Expect("posix delete of read-only file, ignore flag",
           Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS |
               FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE, FALSE, TRUE,
               FILE_ATTRIBUTE_READONLY), STATUS_SUCCESS);

    if (Failures)
    {
        fprintf(stderr, "ntfs_set_disposition: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: disposition semantics match the Windows 11 measurements\n");
    return 0;
}
