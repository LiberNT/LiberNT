/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hidden/system files must reject replacement without the same attribute
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Contract basis: MS-FSA 2.1.5.1 (v20250811), the overwrite phase of the
 * existing-stream open: "If File.FileAttributes.FILE_ATTRIBUTE_HIDDEN is TRUE
 * and DesiredFileAttributes.FILE_ATTRIBUTE_HIDDEN is FALSE, then the operation
 * MUST be failed with STATUS_ACCESS_DENIED", and likewise for
 * FILE_ATTRIBUTE_SYSTEM. The check applies to the unnamed stream only.
 *
 * The decision region - the read-only overwrite check through the end of the
 * hidden/system replacement check - is extracted verbatim from the production
 * create.c at build time by extract_replace_region.py, delimited by comments
 * that exist in both the unfixed and the fixed source. The harness drives the
 * region through the MS-FSA decision matrix: on the unfixed source the
 * hidden/system rows resolve to success because no denial exists anywhere in
 * the region, so the test fails behaviorally; on the fixed source every row
 * matches the contract.
 */

#include <stdio.h>
#include <string.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef unsigned long long ULONGLONG;

#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#define FILE_ATTRIBUTE_READONLY 0x1u
#define FILE_ATTRIBUTE_HIDDEN 0x2u
#define FILE_ATTRIBUTE_SYSTEM 0x4u
#define FILE_ATTRIBUTE_ARCHIVE 0x20u
#define FILE_WRITE_DATA 0x2u
#define FILE_APPEND_DATA 0x4u
#define DELETE_ACCESS 0x10000u
#define FILE_SUPERSEDE 0u
#define FILE_OPEN 1u
#define FILE_OVERWRITE 3u
#define FILE_OVERWRITE_IF 5u
#define FR_IS_DIRECTORY 0x2000

/* ---- minimal scaffolding mirroring the driver types the region reads ---- */
typedef struct NtfsFileBasicInformation
{
    ULONG FileAttributes;
    char Rest[64];
} NtfsFileBasicInformation;

static ULONG CurrentRecordAttributes;
typedef struct FileRecordHeaderShim { ULONG Flags; } FileRecordHeaderShim;
static FileRecordHeaderShim RecordHeader;
typedef struct FileRecordShim { FileRecordHeaderShim *Header; } FileRecordShim;
static FileRecordShim RecordInstance = { &RecordHeader };
typedef FileRecordShim *PNtfsFileRecord;

static FileRecordHeaderShim *NtfsFileRecordGetHeader(PNtfsFileRecord Record)
{
    (void)Record;
    return &RecordHeader;
}

static NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord Record, NtfsFileBasicInformation *Out)
{
    (void)Record;
    memset(Out, 0, sizeof(*Out));
    Out->FileAttributes = CurrentRecordAttributes;
    return STATUS_SUCCESS;
}

/* extraction context: the verbatim region uses these names */
typedef struct FileContextBlockShim { ULONGLONG DesiredAccess; } FileContextBlockShim;
typedef struct IrpShim { int Unused; } IrpShim;
typedef struct VolumeDeviceObjectShim { int Unused; } VolumeDeviceObjectShim;
typedef struct CachedRecordShim { int Unused; } CachedRecordShim;
typedef struct VolCBShim { int Unused; } VolCBShim;

static int FailCreateCalled;
static NTSTATUS FailCreateStatus;
static void NtfsReleaseMetadata(VolCBShim *VolCB) { (void)VolCB; }
static void KeLeaveCriticalRegion(void) {}
static NTSTATUS NtfsCompleteFailedCreate(VolumeDeviceObjectShim *VolumeDeviceObject,
                                         IrpShim *Irp,
                                         FileContextBlockShim *FileCB,
                                         PNtfsFileRecord CurrentFile,
                                         CachedRecordShim *CachedRecord,
                                         NTSTATUS Status)
{
    (void)VolumeDeviceObject; (void)Irp; (void)FileCB; (void)CurrentFile; (void)CachedRecord;
    FailCreateCalled = 1;
    FailCreateStatus = Status;
    return Status;
}

/* Run the extracted verbatim decision region with the given scenario.
 * Returns the status the region resolves to: STATUS_SUCCESS when no check
 * in it fails the create. */
static NTSTATUS RunRegion(ULONG RecordAttributes, ULONG RequestedAttributes,
                          ULONGLONG DesiredAccess, ULONG Disposition,
                          int NamedStream, int IsDirectory, int Existed)
{
    /* inputs the verbatim region reads */
    BOOLEAN FileExisted = Existed ? TRUE : FALSE;
    BOOLEAN OpenTargetDirectory = FALSE;
    BOOLEAN NamedDataStream = NamedStream ? TRUE : FALSE;
    BOOLEAN StreamExisted = TRUE;
    ULONG FileAttributes = RequestedAttributes;
    NTSTATUS Status = STATUS_SUCCESS;
    FileContextBlockShim FileCBInstance = { DesiredAccess };
    FileContextBlockShim *FileCB = &FileCBInstance;
    PNtfsFileRecord CurrentFile = &RecordInstance;
    VolumeDeviceObjectShim *VolumeDeviceObject = NULL;
    IrpShim *Irp = NULL;
    CachedRecordShim *CachedRecord = NULL;
    VolCBShim *VolCB = NULL;
    (void)VolumeDeviceObject; (void)Irp; (void)CachedRecord; (void)VolCB;

    CurrentRecordAttributes = RecordAttributes;
    RecordHeader.Flags = IsDirectory ? FR_IS_DIRECTORY : 0;
    FailCreateCalled = 0;

#include "replace_region_extracted.inc"

    return FailCreateCalled ? FailCreateStatus : STATUS_SUCCESS;
}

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

int main(void)
{
    const ULONG H = FILE_ATTRIBUTE_HIDDEN, S = FILE_ATTRIBUTE_SYSTEM, A = FILE_ATTRIBUTE_ARCHIVE;
    const ULONG R = FILE_ATTRIBUTE_READONLY;
    const ULONGLONG WriteAccess = FILE_WRITE_DATA | DELETE_ACCESS;

    /* MS-FSA MUST rows: replacing a hidden/system file without the same attribute is denied */
    Expect("hidden overwritten without hidden", RunRegion(H, A, WriteAccess, FILE_OVERWRITE, 0, 0, 1), STATUS_ACCESS_DENIED);
    Expect("system superseded without system", RunRegion(S, A, WriteAccess, FILE_SUPERSEDE, 0, 0, 1), STATUS_ACCESS_DENIED);
    Expect("hidden+system overwrite_if with hidden only", RunRegion(H | S, H | A, WriteAccess, FILE_OVERWRITE_IF, 0, 0, 1), STATUS_ACCESS_DENIED);
    Expect("system overwritten with hidden only", RunRegion(S, H | A, WriteAccess, FILE_OVERWRITE, 0, 0, 1), STATUS_ACCESS_DENIED);

    /* permission rows: the same attribute in the request satisfies the check */
    Expect("hidden overwritten with hidden", RunRegion(H, H | A, WriteAccess, FILE_OVERWRITE, 0, 0, 1), STATUS_SUCCESS);
    Expect("system superseded with system", RunRegion(S, S | A, WriteAccess, FILE_SUPERSEDE, 0, 0, 1), STATUS_SUCCESS);
    Expect("hidden+system overwrite_if with both", RunRegion(H | S, H | S | A, WriteAccess, FILE_OVERWRITE_IF, 0, 0, 1), STATUS_SUCCESS);

    /* scope rows: named streams, directories, non-replacing dispositions and new files are untouched */
    Expect("hidden named stream overwritten", RunRegion(H, A, WriteAccess, FILE_OVERWRITE, 1, 0, 1), STATUS_SUCCESS);
    Expect("hidden directory overwrite passes this check", RunRegion(H, A, WriteAccess, FILE_OVERWRITE, 0, 1, 1), STATUS_SUCCESS);
    Expect("hidden opened without replacement", RunRegion(H, A, WriteAccess, FILE_OPEN, 0, 0, 1), STATUS_SUCCESS);
    Expect("supersede creating a new file", RunRegion(0, A, WriteAccess, FILE_SUPERSEDE, 0, 0, 0), STATUS_SUCCESS);

    /* pre-existing read-only protection must survive the change */
    Expect("readonly overwritten for write", RunRegion(R, A, WriteAccess, FILE_OVERWRITE, 0, 0, 1), STATUS_ACCESS_DENIED);
    Expect("readonly opened read-only", RunRegion(R, A, 0, FILE_OPEN, 0, 0, 1), STATUS_SUCCESS);

    if (Failures)
    {
        fprintf(stderr, "ntfs_create_replace_attrs: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: replacement of hidden/system files follows the MS-FSA decision table\n");
    return 0;
}
