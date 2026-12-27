/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     POSIX-unlinked files must be finalized when their backing file objects close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef unsigned long long ULONG_PTR;
typedef void VOID;
typedef unsigned short WCHAR;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define TAG_NTFS 0x23534E54u

typedef struct UnicodeStringShim
{
    WCHAR *Buffer;
    unsigned short Length;
    unsigned short MaximumLength;
} UnicodeStringShim;

typedef struct StreamContextBlockShim
{
    BOOLEAN Unlinked;
} StreamContextBlockShim;

typedef struct FileContextBlockShim
{
    void *FileDir;
    void *CachedRecord;
    void *FileRec;
    WCHAR *RequestedStream;
    StreamContextBlockShim *StreamCB;
    UnicodeStringShim FileName;
    WCHAR InlineFileName[1];
    UnicodeStringShim DirSearchPattern;
    UnicodeStringShim NotifyName;
} FileContextBlockShim;
typedef FileContextBlockShim *PFileContextBlock;

typedef struct VolumeContextBlockShim
{
    int Unused;
} VolumeContextBlockShim;
typedef VolumeContextBlockShim *PVolumeContextBlock;

typedef struct FILE_OBJECT
{
    void *PrivateCacheMap;
    void *FsContext;
    void *FsContext2;
} FILE_OBJECT;
typedef FILE_OBJECT *PFILE_OBJECT;

typedef enum CloseEvent
{
    CloseEventRemoveOpenLink,
    CloseEventFinalizeDelete,
    CloseEventRecordDestroy,
    CloseEventStreamDereference,
    CloseEventRetire,
    CloseEventCount
} CloseEvent;

static int EventPositions[CloseEventCount];
static int EventCount;
static ULONG FinalizeCalls;
static BOOLEAN FinalizeDeleteLink = TRUE;
static PFileContextBlock FinalizeFileCB;
static PFILE_OBJECT FinalizeFileObject;

static int Failures;

#define ASSERT(Condition) ((VOID)((Condition) || (AssertFailure(#Condition, __LINE__), 0)))

static int AssertFailure(const char *Condition, int Line)
{
    fprintf(stderr, "FAIL: assertion %s at line %d\n", Condition, Line);
    ++Failures;
    return 0;
}

static VOID NoteEvent(CloseEvent Event)
{
    EventPositions[Event] = EventCount++;
}

static BOOLEAN ReadBooleanAcquire(BOOLEAN const volatile *Source)
{
    return *Source;
}

static BOOLEAN CcUninitializeCacheMap(PFILE_OBJECT FileObject, void *TruncateSize, void *UninitializeEvent)
{
    (void)FileObject;
    (void)TruncateSize;
    (void)UninitializeEvent;
    return TRUE;
}

static VOID KeEnterCriticalRegion(VOID)
{
}

static VOID KeLeaveCriticalRegion(VOID)
{
}

static VOID NtfsCloseDirectory(PVolumeContextBlock VolCB, PFileContextBlock FileCB);

static VOID NtfsRemoveOpenLink(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB;
    (void)FileCB;
    NoteEvent(CloseEventRemoveOpenLink);
}

VOID NtfsFinalizePendingDelete(PVolumeContextBlock VolCB,
                               PFileContextBlock FileCB,
                               PFILE_OBJECT FileObject,
                               BOOLEAN DeleteLink)
{
    (void)VolCB;
    FinalizeCalls++;
    FinalizeDeleteLink = DeleteLink;
    FinalizeFileCB = FileCB;
    FinalizeFileObject = FileObject;
    NoteEvent(CloseEventFinalizeDelete);
}

static VOID NtfsReleaseCachedRecord(PVolumeContextBlock VolCB, void *CachedRecord)
{
    (void)VolCB;
    (void)CachedRecord;
}

static VOID NtfsFileRecordDestroy(void *FileRec)
{
    (void)FileRec;
    NoteEvent(CloseEventRecordDestroy);
}

static VOID ExFreePool(void *Pointer)
{
    (void)Pointer;
}

static VOID ExFreePoolWithTag(void *Pointer, ULONG Tag)
{
    (void)Pointer;
    (void)Tag;
}

static VOID NtfsTxfReleaseFileContext(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB;
    (void)FileCB;
}

static VOID NtfsPagingFileClose(PFileContextBlock FileCB)
{
    (void)FileCB;
}

static VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, StreamContextBlockShim *StreamCB)
{
    (void)VolCB;
    (void)StreamCB;
    NoteEvent(CloseEventStreamDereference);
}

static VOID NtfsRetireFileContext(PVolumeContextBlock VolCB, PFileContextBlock FileCB);

#include "close_extracted.inc"

static VOID NtfsCloseDirectory(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB;
    (void)FileCB;
}

static VOID NtfsRetireFileContext(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB;
    (void)FileCB;
    NoteEvent(CloseEventRetire);
}

static VOID ExpectTrue(const char *Name, BOOLEAN Condition)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Name);
        ++Failures;
    }
}

static VOID ResetEvents(VOID)
{
    ULONG Index;

    for (Index = 0; Index < CloseEventCount; Index++)
        EventPositions[Index] = -1;
    EventCount = 0;
    FinalizeCalls = 0;
    FinalizeDeleteLink = TRUE;
    FinalizeFileCB = NULL;
    FinalizeFileObject = NULL;
}

static VOID RunClose(BOOLEAN Unlinked,
                     PVolumeContextBlock VolCB,
                     PFILE_OBJECT FileObject,
                     PFileContextBlock FileCB,
                     StreamContextBlockShim *StreamCB)
{
    memset(VolCB, 0, sizeof(*VolCB));
    memset(FileObject, 0, sizeof(*FileObject));
    memset(FileCB, 0, sizeof(*FileCB));
    memset(StreamCB, 0, sizeof(*StreamCB));
    ResetEvents();

    StreamCB->Unlinked = Unlinked;
    FileCB->StreamCB = StreamCB;
    FileCB->FileRec = (void *)1;
    FileCB->FileName.Buffer = FileCB->InlineFileName;
    FileCB->FileName.Length = sizeof(WCHAR);
    FileCB->FileName.MaximumLength = sizeof(FileCB->InlineFileName);
    FileObject->FsContext = FileCB;
    FileObject->FsContext2 = FileCB;

    NtfsCloseFileContext(VolCB, FileObject, FileCB);
}

int main(void)
{
    VolumeContextBlockShim VolCB;
    FILE_OBJECT FileObject;
    FileContextBlockShim FileCB;
    StreamContextBlockShim StreamCB;

    RunClose(TRUE, &VolCB, &FileObject, &FileCB, &StreamCB);
    ExpectTrue("close of an unlinked stream must retry final deletion",
               FinalizeCalls == 1);
    ExpectTrue("close retry must pass the file object being closed",
               FinalizeFileObject == &FileObject);
    ExpectTrue("close retry must pass the file context being torn down",
               FinalizeFileCB == &FileCB);
    ExpectTrue("close retry must not repeat namespace deletion",
               FinalizeCalls != 0 && FinalizeDeleteLink == FALSE);
    ExpectTrue("close retry must happen after the open-link removal",
               EventPositions[CloseEventRemoveOpenLink] >= 0 &&
               EventPositions[CloseEventFinalizeDelete] > EventPositions[CloseEventRemoveOpenLink]);
    ExpectTrue("close retry must happen while the file record is still valid",
               EventPositions[CloseEventFinalizeDelete] >= 0 &&
               EventPositions[CloseEventRecordDestroy] > EventPositions[CloseEventFinalizeDelete]);
    ExpectTrue("close retry must happen while the stream context is still valid",
               EventPositions[CloseEventFinalizeDelete] >= 0 &&
               EventPositions[CloseEventStreamDereference] > EventPositions[CloseEventFinalizeDelete]);

    RunClose(FALSE, &VolCB, &FileObject, &FileCB, &StreamCB);
    ExpectTrue("close of a linked stream must not retry final deletion",
               FinalizeCalls == 0);

    if (Failures)
    {
        fprintf(stderr, "ntfs_posix_close_finalize: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: close finalizes a POSIX-unlinked stream before releasing its record and stream\n");
    return 0;
}
