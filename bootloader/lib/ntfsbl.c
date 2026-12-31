/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: files and folders by path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include <ntfsbl.h>
#include "ntfsvol.h"

#define NV_WRITE_CHUNK        0x100000
#define NV_PATH_CHARS         520
#define NV_VOLUME_DIRTY       0x0001
#define NV_REPARSE_KEY        12
#define NV_REPARSE_LIMIT      0x4000
#define NV_SPARSE_UNIT        4

#define NV_KEPT_FLAGS         (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)
#define NV_STORAGE_FLAGS      (FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_REPARSE_POINT | \
                               FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)

typedef struct _NV_PATH
{
    PCSTR Cursor;
    ULONG Chars;
    UCHAR Key[NV_NAME_BYTES];
} NV_PATH, *PNV_PATH;

static PNV_VOLUME NvMounted;

ULONGLONG
NvReadClock(VOID)
{
    TIME_FIELDS Fields;
    LONGLONG Year, Days;

    if (!FwGetTime(&Fields) || Fields.Year < 1980 || Fields.Month < 1 || Fields.Month > 12)
        return 0;

    /* Years start in March here, so that the leap day comes last */
    Year = Fields.Year - (Fields.Month <= 2);
    Days = 365 * Year + Year / 4 - Year / 100 + Year / 400 +
           (153 * (Fields.Month + (Fields.Month > 2 ? -3 : 9)) + 2) / 5 + Fields.Day - 1;
    Days -= 584694;
    return (ULONGLONG)(((Days * 24 + Fields.Hour) * 60 + Fields.Minute) * 60 + Fields.Second) * 10000000 +
           (ULONGLONG)Fields.Milliseconds * 10000;
}

/* ---- Paths ---- */

static
NTSTATUS
NvCheckPath(
    _In_ PCSTR Path)
{
    const UCHAR* Cursor = (const UCHAR*)Path;
    ULONG Extra, Total = 1;
    BOOLEAN Slash = TRUE;

    for (; *Cursor != 0; Cursor++)
    {
        if (*Cursor == '/' || *Cursor == '\\')
        {
            if (Slash)
                return STATUS_OBJECT_NAME_INVALID;
            Slash = TRUE;
            Extra = 0;
        }
        else
        {
            Slash = FALSE;
            Extra = *Cursor < 0x80 ? 0 : (*Cursor & 0xE0) == 0xC0 ? 1 : (*Cursor & 0xF0) == 0xE0 ? 2 :
                    (*Cursor & 0xF8) == 0xF0 ? 3 : 4;
            if (Extra == 4 || *Cursor < 0x20 || strchr(":*?\"<>|", *Cursor) != NULL)
                return STATUS_OBJECT_NAME_INVALID;
        }
        Total += Extra == 3 ? 2 : 1;
        if (Total + 2 > NV_PATH_CHARS)
            return STATUS_NAME_TOO_LONG;
        for (; Extra != 0; Extra--)
        {
            if ((*++Cursor & 0xC0) != 0x80)
                return STATUS_OBJECT_NAME_INVALID;
        }
    }
    return Total > 1 ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID;
}

/* Turns the next part of the path into an index key; the path has been checked before */
static
BOOLEAN
NvNextName(
    _Inout_ PNV_PATH Path)
{
    const UCHAR* Cursor = (const UCHAR*)Path->Cursor;
    ULONG Code, Extra;

    RtlZeroMemory(Path->Key, sizeof(Path->Key));
    Path->Chars = 0;
    while (*Cursor == '/' || *Cursor == '\\')
        Cursor++;

    while (*Cursor != 0 && *Cursor != '/' && *Cursor != '\\')
    {
        Code = *Cursor++;
        Extra = Code < 0x80 ? 0 : (Code & 0xE0) == 0xC0 ? 1 : (Code & 0xF0) == 0xE0 ? 2 : 3;
        if (Extra != 0)
            Code &= 0x3F >> Extra;
        for (; Extra != 0; Extra--)
            Code = (Code << 6) | (*Cursor++ & 0x3F);

        if (Path->Chars + 2 > NV_NAME_CHARS)
        {
            Path->Chars = 0;
            break;
        }
        if (Code >= 0x10000)
        {
            NvPut(Path->Key + NV_NAME_FIXED + Path->Chars++ * 2, 2, 0xD7C0 + (Code >> 10));
            Code = 0xDC00 + (Code & 0x3FF);
        }
        NvPut(Path->Key + NV_NAME_FIXED + Path->Chars++ * 2, 2, Code);
    }
    Path->Key[NV_NAME_LENGTH] = (UCHAR)Path->Chars;
    Path->Cursor = (PCSTR)Cursor;
    return Path->Chars != 0;
}

static
BOOLEAN
NvPathEnds(
    _In_ const NV_PATH* Path)
{
    return Path->Cursor[0] == ANSI_NULL || Path->Cursor[1] == ANSI_NULL;
}

static
NTSTATUS
NvFindChild(
    _In_ PNV_FILE Directory,
    _In_ const NV_PATH* Path,
    _Out_ PNV_FILE* Child)
{
    ULONGLONG Reference = 0;
    PUCHAR Entry;
    PNV_TREE Tree;
    NTSTATUS Status;

    *Child = NULL;
    if ((Directory->Flags & NV_FILE_DIRECTORY) == 0)
        return STATUS_NOT_A_DIRECTORY;

    Status = NvTreeOpen(Directory, "$I30", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    Entry = NvTreeFind(Tree, Path->Key, NV_NAME_FIXED + Path->Chars * 2, FALSE);
    Status = Entry ? STATUS_SUCCESS : NvTreeStatus(Tree);
    if (Entry)
        Reference = NvGet(Entry, 8);
    else if (NT_SUCCESS(Status))
        Status = STATUS_NOT_FOUND;
    NvTreeClose(Tree);
    return NT_SUCCESS(Status) ? NvOpenFile(Directory->Volume, Reference, Child) : Status;
}

/* Stops at the folder of the last name; the name itself may be missing */
static
NTSTATUS
NvWalk(
    _In_ PNV_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PNV_FILE* Parent,
    _Out_ PNV_FILE* File,
    _Out_ PNV_PATH Name)
{
    PNV_FILE Directory;
    NTSTATUS Status;

    *Parent = NULL;
    *File = NULL;
    Name->Cursor = Path;
    Status = NvCheckPath(Path);
    if (NT_SUCCESS(Status))
        Status = NvOpenFile(Volume, NV_RECORD_ROOT, &Directory);
    if (!NT_SUCCESS(Status))
        return Status;

    for (;;)
    {
        if (!NvNextName(Name))
        {
            Status = STATUS_OBJECT_NAME_INVALID;
            break;
        }
        Status = NvFindChild(Directory, Name, File);
        if (NvPathEnds(Name))
        {
            *Parent = Directory;
            return Status;
        }
        if (!NT_SUCCESS(Status))
            break;
        NvCloseFile(Directory);
        Directory = *File;
        *File = NULL;
    }
    NvCloseFile(Directory);
    return Status;
}

NTSTATUS
NvLookup(
    _In_ PNV_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PNV_FILE* File)
{
    PNV_FILE Parent;
    NV_PATH Name;
    NTSTATUS Status;

    while (*Path == '\\')
        Path++;
    Status = NvWalk(Volume, Path, &Parent, File, &Name);
    NvCloseFile(Parent);
    return Status;
}

/* ---- What a folder repeats about a file ---- */

VOID
NvDescribe(
    _In_ PNV_FILE File,
    _Inout_ PUCHAR Name)
{
    PNV_ATTR Standard = NvFindAttr(File, NV_TYPE_STANDARD, NULL);
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    PNV_ATTR Reparse = NvFindAttr(File, NV_TYPE_REPARSE, NULL);
    ULONGLONG Allocated = 0, Size = 0;
    ULONG Flags = 0, i;

    if (Standard && Standard->ValueLength >= NV_STANDARD_FLAGS + 4)
    {
        RtlCopyMemory(Name + NV_NAME_TIMES, Standard->Value, 32);
        Flags = (ULONG)NvGet(Standard->Value + NV_STANDARD_FLAGS, 4);
    }
    if (Data)
    {
        Size = Data->DataSize;
        if (Data->Resident)
            Allocated = NV_ALIGN(Size, 8);
        for (i = 0; !Data->Resident && i < Data->Runs.Count; i++)
        {
            if (Data->Runs.Run[i].Lcn != NV_HOLE || (Data->Flags & (NV_FLAG_SPARSE | NV_FLAG_COMPRESSED)) == 0)
                Allocated += Data->Runs.Run[i].Count << File->Volume->ClusterShift;
        }
    }
    if ((File->Flags & NV_FILE_DIRECTORY) != 0)
        Flags |= NV_DUP_DIRECTORY;
    if ((File->Flags & NV_FILE_VIEW) != 0)
        Flags |= NV_DUP_VIEW;

    NvPut(Name + NV_NAME_ALLOCATED, 8, Allocated);
    NvPut(Name + NV_NAME_SIZE, 8, Size);
    NvPut(Name + NV_NAME_FLAGS, 4, Flags);
    if (Reparse)
        NvPut(Name + NV_NAME_TAG, 4, Reparse->Resident && Reparse->ValueLength >= 4 ? NvGet(Reparse->Value, 4) : 0);
    else if ((NvGet(Name + NV_NAME_FLAGS, 4) & FILE_ATTRIBUTE_REPARSE_POINT) == 0 && !NvFindAttr(File, NV_TYPE_EA, NULL))
        NvPut(Name + NV_NAME_TAG, 4, 0);
}

static
NTSTATUS
NvSyncNames(
    _In_ PNV_FILE File)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PNV_FILE Parent;
    PNV_TREE Tree;
    PNV_ATTR Name;
    PUCHAR Entry;

    for (Name = File->Attributes; NT_SUCCESS(Status) && Name; Name = Name->Next)
    {
        if (Name->Type != NV_TYPE_NAME)
            continue;
        if (!Name->Resident || Name->ValueLength < NV_NAME_FIXED)
            return STATUS_FILE_CORRUPT_ERROR;

        Tree = NULL;
        Status = NvOpenFile(File->Volume, NvGet(Name->Value + NV_NAME_PARENT, 8), &Parent);
        if (NT_SUCCESS(Status))
            Status = NvTreeOpen(Parent, "$I30", &Tree);
        if (NT_SUCCESS(Status))
        {
            Entry = NvTreeFind(Tree, Name->Value, Name->ValueLength, TRUE);
            if (Entry && NV_NUMBER(NvGet(Entry, 8)) == File->Number)
            {
                NvDescribe(File, Entry + 0x10);
                NvTreeTouch(Tree);
            }
            Status = Entry ? NvTreeCommit(Tree) : STATUS_FILE_CORRUPT_ERROR;
        }
        NvTreeClose(Tree);
        NvCloseFile(Parent);
    }
    return Status;
}

/* ---- The indexes under $Extend ---- */

static
NTSTATUS
NvChangeExtend(
    _In_ PNV_VOLUME Volume,
    _In_ PCSTR FileName,
    _In_ PCSTR IndexName,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_ BOOLEAN Insert)
{
    PNV_FILE Extend, File = NULL;
    PNV_TREE Tree = NULL;
    NV_PATH Name;
    NTSTATUS Status;

    Name.Cursor = FileName;
    (VOID)NvNextName(&Name);
    Status = NvOpenFile(Volume, NV_RECORD_EXTEND, &Extend);
    if (NT_SUCCESS(Status))
        Status = NvFindChild(Extend, &Name, &File);
    NvCloseFile(Extend);
    if (NT_SUCCESS(Status))
        Status = NvTreeOpen(File, IndexName, &Tree);
    if (NT_SUCCESS(Status))
        Status = Insert ? NvTreeInsert(Tree, 0, Key, KeyLength, NULL, 0) : NvTreeRemove(Tree, Key, KeyLength);
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Tree);
    else if (!Insert && Status == STATUS_NOT_FOUND)
        Status = STATUS_SUCCESS;
    NvTreeClose(Tree);
    NvCloseFile(File);
    return Status;
}

static
NTSTATUS
NvIndexReparse(
    _In_ PNV_FILE File,
    _In_ ULONG Tag,
    _In_ BOOLEAN Insert)
{
    UCHAR Key[NV_REPARSE_KEY];

    NvPut(Key, 4, Tag);
    NvPut(Key + 4, 8, NV_REFERENCE(File->Number, File->Sequence));
    return NvChangeExtend(File->Volume, "$Reparse", "$R", Key, sizeof(Key), Insert);
}

/* ---- Creating ---- */

static
NTSTATUS
NvMakeFile(
    _In_ PNV_FILE Parent,
    _Inout_ PNV_PATH Path,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG FileAttributes,
    _In_ ULONGLONG BackedSize,
    _In_reads_bytes_opt_(ReparseLength) const UCHAR* Reparse,
    _In_ ULONG ReparseLength,
    _Out_ PNV_FILE* Result)
{
    PNV_VOLUME Volume = Parent->Volume;
    ULONG NameLength = NV_NAME_FIXED + Path->Chars * 2, Security, i;
    UCHAR Standard[NV_STANDARD_BYTES] = {0};
    ULONGLONG Reference;
    PNV_ATTR Data, Name;
    PNV_TREE Tree = NULL;
    PNV_FILE File = NULL;
    BOOLEAN Indexed = FALSE;
    NTSTATUS Status;

    *Result = NULL;
    i = (ULONG)NvGet(Path->Key + NameLength - 2, 2);
    if (i == ' ' || i == '.')
        return STATUS_OBJECT_NAME_INVALID;

    Status = NvInheritSecurity(Volume, Parent, IsDirectory, &Security);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NvClaimRecord(Volume, FALSE, &Reference);
    if (!NT_SUCCESS(Status))
        return Status;
    File = NvNewFile(Volume, Reference, IsDirectory ? NV_FILE_DIRECTORY : 0);
    if (!File)
    {
        (VOID)NvReleaseRecord(Volume, Reference);
        return STATUS_NO_MEMORY;
    }
    File->Links = 1;

    for (i = 0; i < 4; i++)
        NvPut(Standard + i * 8, 8, Volume->Time);
    NvPut(Standard + NV_STANDARD_FLAGS, 4, FileAttributes);
    NvPut(Standard + NV_STANDARD_SECURITY, 4, Security);

    Status = STATUS_NO_MEMORY;
    if (!NvAddAttr(File, NV_TYPE_STANDARD, NULL, Standard, sizeof(Standard)))
        goto Failed;
    if (IsDirectory)
    {
        Status = NvTreeCreate(File, "$I30", NV_TYPE_NAME, 1);
        if (!NT_SUCCESS(Status))
            goto Failed;
    }
    else
    {
        Data = NvAddAttr(File, NV_TYPE_DATA, NULL, NULL, 0);
        if (!Data)
            goto Failed;
        if (Reparse)
        {
            Data->Resident = FALSE;
            NvFree(Data->Value);
            Data->Value = NULL;
            Data->Flags = NV_FLAG_SPARSE;
            Data->Unit = NV_SPARSE_UNIT;
            Data->DataSize = BackedSize;
            Data->ValidSize = BackedSize;
            Status = NvAppendRun(&Data->Runs,
                                 NV_HOLE,
                                 NV_ALIGN(BackedSize, (ULONGLONG)Volume->ClusterSize << NV_SPARSE_UNIT) >>
                                     Volume->ClusterShift);
            if (!NT_SUCCESS(Status))
                goto Failed;
            Status = STATUS_NO_MEMORY;
            if (!NvAddAttr(File, NV_TYPE_REPARSE, NULL, Reparse, ReparseLength))
                goto Failed;
        }
    }

    NvPut(Path->Key + NV_NAME_PARENT, 8, NV_REFERENCE(Parent->Number, Parent->Sequence));
    Path->Key[NV_NAME_SPACE] = NV_SPACE_POSIX;
    NvDescribe(File, Path->Key);
    Name = NvAddAttr(File, NV_TYPE_NAME, NULL, Path->Key, NameLength);
    if (!Name)
    {
        Status = STATUS_NO_MEMORY;
        goto Failed;
    }
    Name->Indexed = TRUE;

    Status = NvStoreFile(File);
    if (NT_SUCCESS(Status) && Reparse)
    {
        Status = NvIndexReparse(File, (ULONG)NvGet(Reparse, 4), TRUE);
        Indexed = NT_SUCCESS(Status);
    }
    if (NT_SUCCESS(Status))
        Status = NvTreeOpen(Parent, "$I30", &Tree);
    if (NT_SUCCESS(Status))
        Status = NvTreeInsert(Tree, Reference, Path->Key, NameLength, NULL, 0);
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Tree);
    NvTreeClose(Tree);
    if (NT_SUCCESS(Status))
    {
        *Result = File;
        return STATUS_SUCCESS;
    }

Failed:
    ASSERT(!NT_SUCCESS(Status));
    if (Indexed)
        (VOID)NvIndexReparse(File, (ULONG)NvGet(Reparse, 4), FALSE);
    NvForgetFile(File);
    NvCloseFile(File);
    if (NT_SUCCESS(Volume->Failure))
        (VOID)NvReleaseRecord(Volume, Reference);
    return Status;
}

/* Opens the file or folder and makes whatever part of the path is missing */
static
NTSTATUS
NvOpenOrMake(
    _In_ PNV_VOLUME Volume,
    _In_ PCSTR Path,
    _In_ BOOLEAN IsDirectory,
    _Out_ PNV_FILE* File)
{
    PNV_FILE Directory;
    BOOLEAN Last;
    NV_PATH Name;
    NTSTATUS Status;

    *File = NULL;
    Name.Cursor = Path;
    Status = NvCheckPath(Path);
    if (NT_SUCCESS(Status))
        Status = NvBeginWrite(Volume);
    if (NT_SUCCESS(Status))
        Status = NvOpenFile(Volume, NV_RECORD_ROOT, &Directory);
    if (!NT_SUCCESS(Status))
        return Status;

    for (;;)
    {
        if (!NvNextName(&Name))
        {
            Status = STATUS_OBJECT_NAME_INVALID;
            break;
        }
        Last = NvPathEnds(&Name);
        Status = NvFindChild(Directory, &Name, File);
        if (Status == STATUS_NOT_FOUND)
        {
            Status = NvMakeFile(Directory,
                                &Name,
                                !Last || IsDirectory,
                                !Last || IsDirectory ? 0 : FILE_ATTRIBUTE_ARCHIVE,
                                0,
                                NULL,
                                0,
                                File);
        }
        if (!NT_SUCCESS(Status))
            break;
        if (((*File)->Flags & NV_FILE_DIRECTORY) == 0 && (!Last || IsDirectory))
            Status = STATUS_NOT_A_DIRECTORY;
        else if (((*File)->Flags & NV_FILE_DIRECTORY) != 0 && Last && !IsDirectory)
            Status = STATUS_FILE_IS_A_DIRECTORY;
        if (Last || !NT_SUCCESS(Status))
            break;
        NvCloseFile(Directory);
        Directory = *File;
        *File = NULL;
    }
    NvCloseFile(Directory);
    if (!NT_SUCCESS(Status))
    {
        NvCloseFile(*File);
        *File = NULL;
    }
    return Status;
}

/* ---- Contents ---- */

static
VOID
NvStamp(
    _In_ PNV_FILE File,
    _In_ ULONG Clear,
    _In_ ULONG Set)
{
    PNV_ATTR Standard = NvFindAttr(File, NV_TYPE_STANDARD, NULL);
    ULONG Flags;

    if (!Standard || Standard->ValueLength < NV_STANDARD_FLAGS + 4)
        return;
    NvPut(Standard->Value + NV_STANDARD_WRITTEN, 8, File->Volume->Time);
    NvPut(Standard->Value + NV_STANDARD_CHANGED, 8, File->Volume->Time);
    Flags = (ULONG)NvGet(Standard->Value + NV_STANDARD_FLAGS, 4);
    NvPut(Standard->Value + NV_STANDARD_FLAGS, 4, (Flags & ~Clear) | Set);
}

static
NTSTATUS
NvCheckReplace(
    _In_ PNV_FILE File)
{
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);

    if (File->Number < NV_RECORD_FIRST_USER)
        return STATUS_ACCESS_DENIED;
    if (NvFindAttr(File, NV_TYPE_REPARSE, NULL) && !NvIsBacked(File))
        return STATUS_NOT_SUPPORTED;
    if (Data && (Data->Flags & NV_FLAG_ENCRYPTED) != 0)
        return STATUS_ACCESS_DENIED;
    return STATUS_SUCCESS;
}

/* The new contents go to free clusters first, so the file has either its old or its new contents at any moment */
static
NTSTATUS
NvReplaceContents(
    _In_ PNV_FILE File,
    _In_reads_bytes_(Size) const VOID* Contents,
    _In_ ULONG Size)
{
    PNV_VOLUME Volume = File->Volume;
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    PNV_ATTR Stream, Reparse;
    NV_RUNS Old = {0}, OldStream = {0};
    BOOLEAN Backed = NvIsBacked(File);
    ULONG Tag = 0;
    NV_FILE Holder = {0};
    PNV_ATTR Fresh;
    NTSTATUS Status;

    Status = NvCheckReplace(File);
    if (!NT_SUCCESS(Status))
        return Status;

    Holder.Volume = Volume;
    Fresh = NvAddAttr(&Holder, NV_TYPE_DATA, NULL, NULL, 0);
    if (!Fresh)
        return STATUS_NO_MEMORY;
    Status = NvWriteAttr(&Holder, Fresh, 0, Contents, Size);
    if (!NT_SUCCESS(Status))
    {
        NvReleaseRuns(Volume, &Fresh->Runs, 0);
        NvRemoveAttr(&Holder, Fresh);
        return Status;
    }

    if (Backed)
    {
        Reparse = NvFindAttr(File, NV_TYPE_REPARSE, NULL);
        Tag = (ULONG)NvGet(Reparse->Value, 4);
        NvRemoveAttr(File, Reparse);
        Stream = NvFindAttr(File, NV_TYPE_DATA, "WofCompressedData");
        if (Stream)
        {
            OldStream = Stream->Runs;
            RtlZeroMemory(&Stream->Runs, sizeof(Stream->Runs));
            NvRemoveAttr(File, Stream);
        }
        if (File->Backing)
            FwFreePages(File->Backing, (SIZE_T)File->BackingSize);
        File->Backing = NULL;
    }
    if (Data)
    {
        Old = Data->Runs;
        RtlZeroMemory(&Data->Runs, sizeof(Data->Runs));
        NvRemoveAttr(File, Data);
    }
    File->DecodedUnit = NV_HOLE;

    Data = NvAddAttr(File, NV_TYPE_DATA, NULL, Fresh->Value, Fresh->ValueLength);
    if (!Data)
    {
        NvReleaseRuns(Volume, &Fresh->Runs, 0);
        NvRemoveAttr(&Holder, Fresh);
        NvClearRuns(&Old);
        NvClearRuns(&OldStream);
        NvForgetFile(File);
        return STATUS_NO_MEMORY;
    }
    if (!Fresh->Resident)
    {
        NvFree(Data->Value);
        Data->Value = NULL;
        Data->Resident = FALSE;
        Data->Runs = Fresh->Runs;
        Data->DataSize = Fresh->DataSize;
        Data->ValidSize = Fresh->ValidSize;
        RtlZeroMemory(&Fresh->Runs, sizeof(Fresh->Runs));
    }
    NvRemoveAttr(&Holder, Fresh);

    NvStamp(File, NV_STORAGE_FLAGS, FILE_ATTRIBUTE_ARCHIVE);
    Status = NvStoreFile(File);
    if (!NT_SUCCESS(Status))
    {
        NvReleaseRuns(Volume, &Data->Runs, 0);
        NvClearRuns(&Old);
        NvClearRuns(&OldStream);
        return Status;
    }

    NvReleaseRuns(Volume, &Old, 0);
    NvReleaseRuns(Volume, &OldStream, 0);
    if (Backed)
        Status = NvIndexReparse(File, Tag, FALSE);
    return NT_SUCCESS(Status) ? NvSyncNames(File) : Status;
}

/* ---- Deleting ---- */

static
NTSTATUS
NvDestroyContents(
    _In_ PNV_FILE File)
{
    PNV_VOLUME Volume = File->Volume;
    PNV_ATTR Attr, ObjectId = NvFindAttr(File, NV_TYPE_OBJECT_ID, NULL);
    PNV_ATTR Reparse = NvFindAttr(File, NV_TYPE_REPARSE, NULL);
    NTSTATUS Status = STATUS_SUCCESS;
    UCHAR Tag[4];

    if (Reparse)
    {
        Status = NvReadAttr(File, Reparse, 0, Tag, sizeof(Tag));
        if (NT_SUCCESS(Status))
            Status = NvIndexReparse(File, (ULONG)NvGet(Tag, 4), FALSE);
    }
    if (NT_SUCCESS(Status) && ObjectId && ObjectId->Resident && ObjectId->ValueLength >= 16)
        Status = NvChangeExtend(Volume, "$ObjId", "$O", ObjectId->Value, 16, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The records go first: clusters without an owner are only lost, clusters with two owners are damage */
    Status = NvReleaseRecord(Volume, NV_REFERENCE(File->Number, File->Sequence));
    while (NT_SUCCESS(Status) && File->ExtensionCount != 0)
        Status = NvReleaseRecord(Volume, File->Extensions[--File->ExtensionCount]);
    if (NT_SUCCESS(Status))
    {
        for (Attr = File->Attributes; Attr; Attr = Attr->Next)
            NvReleaseRuns(Volume, &Attr->Runs, 0);
        NvReleaseRuns(Volume, &File->ListRuns, 0);
    }
    NvForgetFile(File);
    return Status;
}

static
BOOLEAN
NvIsPairedName(
    _In_ const NV_ATTR* First,
    _In_ const NV_ATTR* Second)
{
    ULONG Spaces = First->Value[NV_NAME_SPACE] + Second->Value[NV_NAME_SPACE];

    return First != Second &&
           First->Value[NV_NAME_SPACE] != Second->Value[NV_NAME_SPACE] &&
           Spaces == NV_SPACE_LONG + NV_SPACE_SHORT &&
           NvGet(First->Value, 8) == NvGet(Second->Value, 8);
}

static
NTSTATUS
NvDropName(
    _In_ PNV_FILE Parent,
    _In_ PNV_FILE File,
    _In_ const NV_PATH* Path)
{
    ULONGLONG ParentReference = NV_REFERENCE(Parent->Number, Parent->Sequence);
    PNV_ATTR Name, Other = NULL, Found = NULL, Pair;
    ULONG Names = 0, Removed = 0;
    PNV_TREE Tree;
    PUCHAR Entry;
    NTSTATUS Status;

    Status = NvTreeOpen(Parent, "$I30", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;

    Entry = NvTreeFind(Tree, Path->Key, NV_NAME_FIXED + Path->Chars * 2, FALSE);
    for (Name = File->Attributes; Entry && Name; Name = Name->Next)
    {
        if (Name->Type != NV_TYPE_NAME)
            continue;
        Names++;
        if (NvGet(Name->Value, 8) == ParentReference &&
            Name->Value[NV_NAME_LENGTH] == Entry[0x10 + NV_NAME_LENGTH] &&
            RtlEqualMemory(Name->Value + NV_NAME_FIXED,
                           Entry + 0x10 + NV_NAME_FIXED,
                           Name->Value[NV_NAME_LENGTH] * 2))
        {
            Found = Name;
        }
    }
    if (!Found)
    {
        Status = NT_SUCCESS(NvTreeStatus(Tree)) ? STATUS_FILE_CORRUPT_ERROR : NvTreeStatus(Tree);
        goto Done;
    }
    for (Pair = File->Attributes; Pair; Pair = Pair->Next)
    {
        if (Pair->Type == NV_TYPE_NAME && NvIsPairedName(Found, Pair))
            Other = Pair;
    }

    Status = NvTreeRemove(Tree, Found->Value, Found->ValueLength);
    Removed = 1;
    if (NT_SUCCESS(Status) && Other)
    {
        Status = NvTreeRemove(Tree, Other->Value, Other->ValueLength);
        Removed = 2;
    }
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Tree);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (Names > Removed)
    {
        NvRemoveAttr(File, Found);
        if (Other)
            NvRemoveAttr(File, Other);
        File->Links = Names - Removed;
        Status = NvStoreFile(File);
    }
    else
    {
        Status = NvDestroyContents(File);
    }

Done:
    NvTreeClose(Tree);
    return Status;
}

/* ---- The interface of the loader ---- */

NTSTATUS
NtfsBlUnmount(VOID)
{
    BOOLEAN Flushed = TRUE;
    NTSTATUS Status = STATUS_SUCCESS;

    if (NvMounted)
    {
        Status = NvMounted->Failure;
        if (NvMounted->Written)
            Flushed = DkFlush(&NvMounted->Device);
        NvCloseVolume(NvMounted);
        NvMounted = NULL;
    }
    return NT_SUCCESS(Status) && !Flushed ? STATUS_UNEXPECTED_IO_ERROR : Status;
}

NTSTATUS
NtfsBlMount(
    _In_ struct _DK_DEVICE* Device)
{
    (VOID)NtfsBlUnmount();
    return NvOpenVolume(Device, &NvMounted);
}

NTSTATUS
NtfsBlOpenFile(
    _In_ PCSTR Path,
    _Out_ PVOID* Handle,
    _Out_opt_ PULONGLONG Size,
    _Out_opt_ PBOOLEAN IsDirectory)
{
    PNV_FILE File;
    PNV_ATTR Data;
    NTSTATUS Status;

    *Handle = NULL;
    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvLookup(NvMounted, Path, &File);
    if (!NT_SUCCESS(Status))
        return Status;

    Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    if (Size)
        *Size = Data ? Data->DataSize : 0;
    if (IsDirectory)
        *IsDirectory = (File->Flags & NV_FILE_DIRECTORY) != 0;
    *Handle = File;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsBlReadFileAt(
    _In_ PVOID Handle,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Read)
{
    PNV_FILE File = Handle;
    PNV_ATTR Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    NTSTATUS Status;

    *Read = 0;
    if (!Data)
        return (File->Flags & NV_FILE_DIRECTORY) != 0 ? STATUS_FILE_IS_A_DIRECTORY : STATUS_NOT_FOUND;
    if (Offset >= Data->DataSize)
        return STATUS_SUCCESS;

    Length = (ULONG)min((ULONGLONG)Length, Data->DataSize - Offset);
    Status = NvIsBacked(File) ? NvReadBacked(File, Offset, Buffer, Length)
                              : NvReadAttr(File, Data, Offset, Buffer, Length);
    if (NT_SUCCESS(Status))
        *Read = Length;
    return Status;
}

VOID
NtfsBlCloseFile(
    _In_opt_ PVOID Handle)
{
    NvCloseFile(Handle);
}

NTSTATUS
NtfsBlReadFile(
    _In_ PCSTR Path,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Read)
{
    PVOID File;
    NTSTATUS Status;

    *Read = 0;
    Status = NtfsBlOpenFile(Path, &File, NULL, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsBlReadFileAt(File, 0, Buffer, Length, Read);
        NtfsBlCloseFile(File);
    }
    return Status;
}

NTSTATUS
NtfsBlWriteFile(
    _In_ PCSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ ULONG Size)
{
    PNV_FILE File;
    NTSTATUS Status;

    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvOpenOrMake(NvMounted, Path, FALSE, &File);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NvReplaceContents(File, Data, Size);
    if (Status == STATUS_DISK_FULL && NT_SUCCESS(NvMounted->Failure))
    {
        /* No room for both: the old contents make way, which is what the caller planned its space for */
        Status = NvReplaceContents(File, NULL, 0);
        if (NT_SUCCESS(Status))
            Status = NvReplaceContents(File, Data, Size);
    }
    NvCloseFile(File);
    return Status;
}

NTSTATUS
NtfsBlWriteFileAt(
    _In_ PVOID Handle,
    _In_ ULONGLONG Offset,
    _In_reads_bytes_(Length) const VOID* Buffer,
    _In_ ULONG Length)
{
    PNV_FILE File = Handle;
    PNV_ATTR Data;
    NTSTATUS Status;

    Status = NvBeginWrite(File->Volume);
    if (NT_SUCCESS(Status))
        Status = NvCheckReplace(File);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NvIsBacked(File) || !File->Listed)
        return STATUS_NOT_SUPPORTED;

    Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    if (!Data)
        return STATUS_FILE_IS_A_DIRECTORY;
    Status = NvWriteAttr(File, Data, Offset, Buffer, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    NvStamp(File, 0, FILE_ATTRIBUTE_ARCHIVE);
    Status = NvStoreFile(File);
    return NT_SUCCESS(Status) ? NvSyncNames(File) : Status;
}

NTSTATUS
NtfsBlCreateDirectory(
    _In_ PCSTR Path)
{
    PNV_FILE File;
    NTSTATUS Status;

    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvOpenOrMake(NvMounted, Path, TRUE, &File);
    NvCloseFile(File);
    return Status;
}

NTSTATUS
NtfsBlDeleteFile(
    _In_ PCSTR Path,
    _In_ BOOLEAN IsDirectory)
{
    PNV_FILE Parent = NULL, File = NULL;
    PNV_TREE Tree;
    NV_PATH Name;
    NTSTATUS Status;

    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvBeginWrite(NvMounted);
    if (NT_SUCCESS(Status))
        Status = NvWalk(NvMounted, Path, &Parent, &File, &Name);
    if (NT_SUCCESS(Status) && File->Number < NV_RECORD_FIRST_USER)
        Status = STATUS_ACCESS_DENIED;
    if (NT_SUCCESS(Status) && ((File->Flags & NV_FILE_DIRECTORY) != 0) != (IsDirectory != FALSE))
        Status = IsDirectory ? STATUS_NOT_A_DIRECTORY : STATUS_FILE_IS_A_DIRECTORY;
    if (NT_SUCCESS(Status) && IsDirectory)
    {
        Status = NvTreeOpen(File, "$I30", &Tree);
        if (NT_SUCCESS(Status))
        {
            if (!NvTreeIsEmpty(Tree))
                Status = NT_SUCCESS(NvTreeStatus(Tree)) ? STATUS_DIRECTORY_NOT_EMPTY : NvTreeStatus(Tree);
            NvTreeClose(Tree);
        }
    }
    if (NT_SUCCESS(Status))
        Status = NvDropName(Parent, File, &Name);
    NvCloseFile(File);
    NvCloseFile(Parent);
    return Status;
}

NTSTATUS
NtfsBlCreateWimFile(
    _In_ PCSTR Path,
    _In_ ULONG FileAttributes,
    _In_ ULONGLONG Size,
    _In_reads_bytes_opt_(ReparseLength) const UCHAR* Reparse,
    _In_ ULONG ReparseLength)
{
    PNV_FILE Parent = NULL, File = NULL;
    NV_PATH Name;
    NTSTATUS Status;

    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;
    if (Size != 0 && (!Reparse || ReparseLength < 8 || ReparseLength > NV_REPARSE_LIMIT))
        return STATUS_INVALID_PARAMETER;

    Status = NvBeginWrite(NvMounted);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NvWalk(NvMounted, Path, &Parent, &File, &Name);
    if (NT_SUCCESS(Status))
    {
        Status = STATUS_OBJECT_NAME_COLLISION;
    }
    else if (Status == STATUS_NOT_FOUND && Parent)
    {
        FileAttributes = (FileAttributes & NV_KEPT_FLAGS) | FILE_ATTRIBUTE_ARCHIVE;
        if (Size != 0)
            FileAttributes |= FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_REPARSE_POINT;
        Status = NvMakeFile(Parent, &Name, FALSE, FileAttributes, Size, Size != 0 ? Reparse : NULL, ReparseLength, &File);
    }
    NvCloseFile(File);
    NvCloseFile(Parent);
    return Status;
}

NTSTATUS
NtfsBlSetDirty(
    _In_ BOOLEAN Dirty)
{
    PNV_FILE File;
    PNV_ATTR Info;
    ULONG Flags;
    NTSTATUS Status;

    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvBeginWrite(NvMounted);
    if (NT_SUCCESS(Status))
        Status = NvOpenFile(NvMounted, NV_RECORD_VOLUME, &File);
    if (!NT_SUCCESS(Status))
        return Status;

    Info = NvFindAttr(File, NV_TYPE_VOLUME_INFO, NULL);
    ASSERT(Info != NULL);
    ASSERT(Info->ValueLength >= 12);
    Flags = (ULONG)NvGet(Info->Value + 10, 2);
    Flags = Dirty ? Flags | NV_VOLUME_DIRTY : Flags & ~NV_VOLUME_DIRTY;
    NvPut(Info->Value + 10, 2, Flags);
    Status = NvStoreFile(File);
    NvCloseFile(File);
    if (NT_SUCCESS(Status) && !DkFlush(&NvMounted->Device))
        Status = STATUS_UNEXPECTED_IO_ERROR;
    return Status;
}

NTSTATUS
NtfsBlQuerySpace(
    _Out_ PULONGLONG FreeBytes,
    _Out_ PULONG ClusterSize)
{
    NTSTATUS Status;

    *FreeBytes = 0;
    *ClusterSize = 0;
    if (!NvMounted)
        return STATUS_DEVICE_NOT_READY;

    Status = NvCountFree(NvMounted, FreeBytes);
    if (NT_SUCCESS(Status))
    {
        *FreeBytes <<= NvMounted->ClusterShift;
        *ClusterSize = NvMounted->ClusterSize;
    }
    return Status;
}
