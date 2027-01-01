/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens, new files and overwrites on a mounted NTFS volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mounted_volume.h"

#define LONG_LEAF L"a name of more than one hundred and twenty eight characters does not fit into the block of the open and " \
                  L"has to be kept in a buffer of its own until the file is closed"

/* A security descriptor that allows everybody one set of rights */
static PSECURITY_DESCRIPTOR Allow(ACCESS_MASK Mask)
{
    static struct
    {
        SECURITY_DESCRIPTOR_RELATIVE Header;
        ULONG Owner[4], Group[4];
        ACL Acl;
        ACCESS_ALLOWED_ACE Ace;
        ULONG Authority[2];
    } Descriptors[4];
    static ULONG Next;
    static const UCHAR System[] = {1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0}, World[] = {1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
    ULONG Index = Next++ % ARRAYSIZE(Descriptors);

    RtlZeroMemory(&Descriptors[Index], sizeof(Descriptors[Index]));
    Descriptors[Index].Header.Revision = SECURITY_DESCRIPTOR_REVISION;
    Descriptors[Index].Header.Control = SE_SELF_RELATIVE | SE_DACL_PRESENT;
    Descriptors[Index].Header.Owner = (PCHAR)Descriptors[Index].Owner - (PCHAR)&Descriptors[Index];
    Descriptors[Index].Header.Group = (PCHAR)Descriptors[Index].Group - (PCHAR)&Descriptors[Index];
    Descriptors[Index].Header.Dacl = (PCHAR)&Descriptors[Index].Acl - (PCHAR)&Descriptors[Index];
    RtlCopyMemory(Descriptors[Index].Owner, System, sizeof(System));
    RtlCopyMemory(Descriptors[Index].Group, System, sizeof(System));
    Descriptors[Index].Acl.AclRevision = ACL_REVISION;
    Descriptors[Index].Acl.AclSize = sizeof(ACL) + FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + sizeof(World);
    Descriptors[Index].Acl.AceCount = 1;
    Descriptors[Index].Ace.Header.AceSize = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + sizeof(World);
    Descriptors[Index].Ace.Mask = Mask;
    RtlCopyMemory(&Descriptors[Index].Ace.SidStart, World, sizeof(World));
    return &Descriptors[Index];
}

static VOID MakeWith(PCWSTR Name, ULONG Options, ULONG Attributes, ULONG Size, PSECURITY_DESCRIPTOR Security,
                     const VOID *Reparse, ULONG ReparseLength)
{
    HOST_OPEN Open = {.Name = Name, .Disposition = FILE_OPEN_IF, .Options = Options, .Attributes = Attributes,
                      .Access = FILE_READ_DATA, .Share = 7, .Security = Security};
    HOST_FILE File;
    UCHAR Data[8192];
    ULONG Length = Size;
    LARGE_INTEGER Zero = {{0}};

    if (Create(&Open, &File) != STATUS_SUCCESS)
        HostFail("a file of the volume was not made: %x", File.Status);
    memset(Data, 'd', sizeof(Data));
    LockVolume();
    if (Size && NtfsFileRecordWriteFileData(Context(&File)->FileRec, TypeData, Context(&File)->RequestedStream, Data,
                                            &Length, &Zero) != STATUS_SUCCESS)
        HostFail("the data of a file was not written");
    if (Reparse && NtfsFileRecordSetReparsePoint(Context(&File)->FileRec, Reparse, ReparseLength) != STATUS_SUCCESS)
        HostFail("a reparse point was not written");
    UnlockVolume();
    Close(&File);
}

static VOID Make(PCWSTR Name, ULONG Options, ULONG Attributes, ULONG Size)
{
    MakeWith(Name, Options, Attributes, Size, NULL, NULL, 0);
}

static VOID MakeFiles(VOID)
{
    static const struct
    {
        ULONG Tag;
        USHORT Length, Reserved, SubstituteOffset, SubstituteLength, PrintOffset, PrintLength;
        WCHAR Path[10];
    } Junction = {IO_REPARSE_TAG_MOUNT_POINT, 8 + sizeof(Junction.Path), 0, 0, 16, 18, 0, L"\\??\\C:\\x"};
    static const struct
    {
        ULONG Tag;
        USHORT Length, Reserved;
        ULONG Version, Provider, FileVersion, Algorithm;
    } Backing = {IO_REPARSE_TAG_WOF, 16, 0, 1, NTFS_WOF_PROVIDER_FILE, 1, NTFS_WOF_COMPRESSION_XPRESS4K};

    Make(L"\\dir", FILE_DIRECTORY_FILE, 0, 0);
    Make(L"\\dir\\sub", FILE_DIRECTORY_FILE, 0, 0);
    Make(L"\\dir\\file", 0, 0, 100);
    Make(L"\\dir\\file:one", 0, 0, 200);
    Make(L"\\dir\\file:two", 0, 0, 5000);
    Make(L"\\dir\\big", 0, 0, 8192);
    Make(L"\\dir\\readonly", 0, FILE_ATTRIBUTE_READONLY, 10);
    Make(L"\\dir\\hidden", 0, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM, 10);
    Make(L"\\dir\\" LONG_LEAF, 0, 0, 10);
    Make(L"\\dir:named", 0, 0, 10);
    MakeWith(L"\\dir\\link", FILE_DIRECTORY_FILE, 0, 0, NULL, &Junction, sizeof(Junction));
    Make(L"\\dir\\backed:WofCompressedData", 0, 0, 100);
    MakeWith(L"\\dir\\backed", 0, 0, 100, NULL, &Backing, sizeof(Backing));
    MakeWith(L"\\closed", FILE_DIRECTORY_FILE, 0, 0, Allow(0), NULL, 0);
    Make(L"\\closed\\file", 0, 0, 10);
    MakeWith(L"\\reader", FILE_DIRECTORY_FILE, 0, 0, Allow(FILE_GENERIC_READ | FILE_TRAVERSE), NULL, 0);
    MakeWith(L"\\reader\\file", 0, 0, 10, Allow(READ_CONTROL), NULL, 0);
    MakeWith(L"\\dir\\secret", 0, 0, 10, Allow(0), NULL, 0);
}

static NTSTATUS Try(PCWSTR Name, ULONG Disposition, ULONG Options, ACCESS_MASK Access, HOST_FILE *File)
{
    HOST_OPEN Open = {.Name = Name, .Disposition = Disposition, .Options = Options, .Access = Access, .Share = 7, .User = TRUE};

    ClearNotes();
    return Create(&Open, File);
}

/* The same open, closed again */
static NTSTATUS Probe(PCWSTR Name, ULONG Disposition, ULONG Options, ACCESS_MASK Access)
{
    HOST_FILE File;

    if (NT_SUCCESS(Try(Name, Disposition, Options, Access, &File)) && File.Status != STATUS_REPARSE)
        Close(&File);
    return File.Status;
}

/*
 * One letter for each disposition from FILE_SUPERSEDE to FILE_OVERWRITE_IF: Superseded, Opened, Created or oVerwritten;
 * Access denied, not a Directory, name collision (X), Is a directory, Path or Name not found. The I/O manager does not
 * let the ones with a dash through.
 */
static VOID TestDispositions(VOID)
{
    static const struct { PCWSTR Name; ULONG Options; PCSTR Answers; } Rows[] =
    {
        {L"\\$LogFile", 0, "AAAAAA"}, {L"\\$LogFile", FILE_DIRECTORY_FILE, "-DXD--"},
        {L"\\$LogFile", FILE_NON_DIRECTORY_FILE, "AAAAAA"}, {L"\\$LogFile", FILE_OPEN_REPARSE_POINT, "AAAAAA"},
        {L"\\$Bitmap", 0, "AAAAAA"}, {L"\\$Bitmap", FILE_DIRECTORY_FILE, "-DXD--"},
        {L"\\$Boot", 0, "AAAAAA"}, {L"\\$BadClus", 0, "AAAAAA"},
        {L"\\missing\\x", 0, "PPPPPP"}, {L"\\missing\\x", FILE_DIRECTORY_FILE, "-PPP--"},
        {L"\\folder", 0, "XOXOXX"}, {L"\\folder", FILE_DIRECTORY_FILE, "-OXO--"},
        {L"\\folder", FILE_NON_DIRECTORY_FILE, "IIIIII"}, {L"\\folder\\", 0, "XOXOXX"},
        {L"\\folder\\", FILE_DIRECTORY_FILE, "-OXO--"}, {L"\\folder\\", FILE_NON_DIRECTORY_FILE, "IIIIII"},
        {L"\\folder::$DATA", 0, "IIIIII"}, {L"\\folder::$DATA", FILE_DIRECTORY_FILE, "-DDD--"},
        {L"\\folder::$DATA", FILE_NON_DIRECTORY_FILE, "IIIIII"},
        {L"\\folder::$INDEX_ALLOCATION", FILE_DIRECTORY_FILE, "-OXO--"},
        {L"\\folder::$INDEX_ALLOCATION", FILE_NON_DIRECTORY_FILE, "IIIIII"},
        {L"\\new1::$DATA", 0, "COXOVV"}, {L"\\new1::$DATA", FILE_DIRECTORY_FILE, "-DDD--"},
        {L"\\new1::$DATA", FILE_NON_DIRECTORY_FILE, "SOXOVV"},
        {L"\\plain\\", 0, "DDDDDD"}, {L"\\plain\\", FILE_DIRECTORY_FILE, "-DXD--"},
        {L"\\new2\\", 0, "DNDDND"}, {L"\\new2\\", FILE_DIRECTORY_FILE, "-NCO--"},
    };
    static const struct { CHAR Letter; NTSTATUS Status; ULONG_PTR Information; } Letters[] =
    {
        {'S', STATUS_SUCCESS, FILE_SUPERSEDED}, {'O', STATUS_SUCCESS, FILE_OPENED}, {'C', STATUS_SUCCESS, FILE_CREATED},
        {'V', STATUS_SUCCESS, FILE_OVERWRITTEN}, {'A', STATUS_ACCESS_DENIED}, {'D', STATUS_NOT_A_DIRECTORY},
        {'X', STATUS_OBJECT_NAME_COLLISION}, {'I', STATUS_FILE_IS_A_DIRECTORY}, {'P', STATUS_OBJECT_PATH_NOT_FOUND},
        {'N', STATUS_OBJECT_NAME_NOT_FOUND},
    };
    UNICODE_STRING Name;
    HOST_FILE File;
    ULONG Row, Disposition, Letter;

    Make(L"\\folder", FILE_DIRECTORY_FILE, 0, 0);
    Make(L"\\plain", 0, 0, 0);
    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
    {
        RtlInitUnicodeString(&Name, Rows[Row].Name);
        for (Disposition = FILE_SUPERSEDE; Disposition <= FILE_MAXIMUM_DISPOSITION; Disposition++)
        {
            if (Rows[Row].Answers[Disposition] == '-')
                continue;
            for (Letter = 0; Letters[Letter].Letter != Rows[Row].Answers[Disposition]; Letter++)
                ;
            if (NT_SUCCESS(Try(Rows[Row].Name, Disposition, Rows[Row].Options, FILE_READ_ATTRIBUTES, &File)))
                Close(&File);
            HOST_CHECK_MSG(File.Status == Letters[Letter].Status &&
                               (!NT_SUCCESS(File.Status) || File.Information == Letters[Letter].Information),
                           "%s disposition %u options %x: %x/%lx", Narrow(&Name), Disposition, Rows[Row].Options,
                           File.Status, (unsigned long)File.Information);
        }
    }
}

/* An open that fails leaves neither memory nor locks, handles or changes on the disk */
static VOID TestFailedOpens(VOID)
{
    static const struct { PCWSTR Name; ULONG Disposition, Options; ACCESS_MASK Access; NTSTATUS Status; } Rows[] =
    {
        {L"\\$LogFile", FILE_OPEN, 0, FILE_READ_DATA, STATUS_ACCESS_DENIED},
        {L"\\$Bitmap", FILE_OPEN_IF, 0, FILE_READ_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\secret", FILE_OPEN, 0, FILE_READ_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\readonly", FILE_OPEN, 0, FILE_WRITE_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\readonly", FILE_OPEN, FILE_DELETE_ON_CLOSE, DELETE, STATUS_CANNOT_DELETE},
        {L"\\dir\\hidden", FILE_OVERWRITE, 0, FILE_WRITE_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\file", FILE_CREATE, 0, FILE_WRITE_DATA, STATUS_OBJECT_NAME_COLLISION},
        {L"\\dir\\file:one", FILE_CREATE, 0, FILE_WRITE_DATA, STATUS_OBJECT_NAME_COLLISION},
        {L"\\dir\\file:none", FILE_OVERWRITE, 0, FILE_WRITE_DATA, STATUS_OBJECT_NAME_NOT_FOUND},
        {L"\\dir\\readonly:new", FILE_CREATE, 0, FILE_WRITE_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\none", FILE_OPEN, 0, FILE_READ_DATA, STATUS_OBJECT_NAME_NOT_FOUND},
        {L"\\dir\\file\\x", FILE_CREATE, 0, FILE_READ_DATA, STATUS_OBJECT_PATH_NOT_FOUND},
        {L"\\closed\\new", FILE_CREATE, 0, FILE_READ_DATA, STATUS_ACCESS_DENIED},
        {L"\\dir\\link\\x", FILE_OPEN, 0, FILE_READ_DATA, STATUS_REPARSE},
        {L"\\dir\\file::$EA", FILE_OPEN, 0, FILE_READ_DATA, STATUS_ACCESS_DENIED},
    };
    HOST_FILE File;
    ULONGLONG Disk;
    LONG Handles, Blocks;
    ULONG Row, Round;

    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
    {
        Disk = RamVolumeHash();
        Handles = Volume->OpenHandleCount;
        for (Round = 0; Round < 4; Round++)
        {
            /* The first rounds fill the caches of the volume */
            if (Round < 3)
                Blocks = RamVolumeBlocks + HostPoolAllocations - HostPoolFrees;
            Try(Rows[Row].Name, Rows[Row].Disposition, Rows[Row].Options, Rows[Row].Access, &File);
            HOST_CHECK_MSG(File.Status == Rows[Row].Status, "failed open %u: %x", Row, File.Status);
        }
        Blocks = RamVolumeBlocks + HostPoolAllocations - HostPoolFrees - Blocks;
        HOST_CHECK_MSG(!Blocks, "failed open %u keeps %d blocks", Row, Blocks);
        HOST_CHECK_MSG(RamVolumeHash() == Disk, "failed open %u changes the volume", Row);
        HOST_CHECK_MSG(Volume->OpenHandleCount == Handles, "failed open %u keeps the volume open", Row);
    }
}

/* A rename to a name behind a junction opens the directory of the name, and has to be sent to the target of the junction */
static VOID TestTargetBehindJunction(VOID)
{
    HOST_OPEN Open = {.Name = L"\\dir\\link\\x\\y", .Disposition = FILE_OPEN, .Access = FILE_WRITE_DATA, .Share = 7,
                      .Flags = SL_OPEN_TARGET_DIRECTORY, .User = TRUE};
    HOST_FILE File;

    HOST_CHECK(Create(&Open, &File) == STATUS_REPARSE);
    HOST_CHECK(File.Information == IO_REPARSE_TAG_MOUNT_POINT && File.Tag == IO_REPARSE_TAG_MOUNT_POINT);
    HOST_CHECK(File.Unparsed == 4 * sizeof(WCHAR));

    Open.Name = L"\\dir\\sub\\y";
    HOST_CHECK(Create(&Open, &File) == STATUS_SUCCESS && File.Information == FILE_OPENED);
    if (File.Status == STATUS_SUCCESS)
        Close(&File);
}

/* A name that was missing is found as soon as its file exists, whatever spelling asked for it */
static VOID TestStreamSpellings(VOID)
{
    HOST_CHECK(Probe(L"\\dir\\late::$DATA", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Probe(L"\\dir\\late:s", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Probe(L"\\dir\\late", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Probe(L"\\dir\\late", FILE_CREATE, 0, FILE_READ_DATA) == STATUS_SUCCESS);
    HOST_CHECK(Probe(L"\\dir\\late", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_SUCCESS);
    HOST_CHECK(Probe(L"\\dir\\late::$DATA", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_SUCCESS);
    HOST_CHECK(Probe(L"\\dir\\late:s", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Probe(L"\\dir\\late:S:$DATA", FILE_CREATE, 0, FILE_READ_DATA) == STATUS_SUCCESS);
    HOST_CHECK(Probe(L"\\dir\\late:s", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_SUCCESS);
}

static NTSTATUS TryWithReads(ULONG Reads, ULONG Disposition)
{
    PCWSTR Name = L"\\dir\\sub\\unread";
    NTSTATUS Status;

    InterlockedIncrement(&Volume->DirGeneration);
    NtfsForgetMissingName(Volume, Name, (USHORT)wcslen(Name));
    RamVolumeFailedReads = 0;
    RamVolumeFailReadAfter = Reads;
    Status = Probe(Name, Disposition, 0, FILE_READ_DATA);
    RamVolumeFailReadAfter = -1;
    return Status;
}

/* A lookup that cannot read the disk says nothing about the file, so its error is the answer and no file is made */
static VOID TestReadErrors(VOID)
{
    ULONG Reads, Errors = 0;
    NTSTATUS Status;

    for (Reads = 0; Reads < 64; Reads++)
    {
        Status = TryWithReads(Reads, FILE_OPEN);
        if (!RamVolumeFailedReads)
            break;
        if (Status == STATUS_DISK_CORRUPT_ERROR)
        {
            Errors++;
            Status = TryWithReads(Reads, FILE_OPEN_IF);
            HOST_CHECK_MSG(Status == STATUS_DISK_CORRUPT_ERROR && !Noted("assign security"), "%u reads: %x", Reads, Status);
        }
    }
    HOST_CHECK(Errors && Status == STATUS_OBJECT_NAME_NOT_FOUND);
}

static VOID CheckEmptyStream(PStreamContextBlock StreamCB)
{
    HOST_CHECK(StreamCB->CommonFCBHeader.FileSize.QuadPart == 0 && StreamCB->CommonFCBHeader.ValidDataLength.QuadPart == 0);
}

/* The data and the closed streams go, an open stream goes with its last handle */
static VOID TestOverwrite(VOID)
{
    HOST_FILE Kept, File;
    ULONGLONG Disk;
    LONG Handles;

    Make(L"\\dir\\over", 0, 0, 5000);
    Make(L"\\dir\\over:open", 0, 0, 5000);
    Make(L"\\dir\\over:closed", 0, 0, 5000);

    /* A paging write that waited for the lock takes the new size from the header of the stream */
    Kernel.OnPagingRelease = CheckEmptyStream;
    HOST_CHECK(Probe(L"\\dir\\over:closed", FILE_OVERWRITE, 0, FILE_WRITE_DATA) == STATUS_SUCCESS);
    Kernel.OnPagingRelease = NULL;

    HOST_CHECK(Try(L"\\dir\\over:open", FILE_OPEN, 0, FILE_READ_DATA, &Kept) == STATUS_SUCCESS);
    Disk = RamVolumeHash();
    Handles = Volume->OpenHandleCount;
    Kernel.DataMapped = TRUE;
    HOST_CHECK(Try(L"\\dir\\over", FILE_OVERWRITE, 0, FILE_WRITE_DATA, &File) == STATUS_USER_MAPPED_FILE);
    HOST_CHECK(Try(L"\\dir\\over:open", FILE_SUPERSEDE, 0, FILE_WRITE_DATA, &File) == STATUS_USER_MAPPED_FILE);
    Kernel.DataMapped = FALSE;
    HOST_CHECK(RamVolumeHash() == Disk && Volume->OpenHandleCount == Handles);

    Kernel.OnPagingRelease = CheckEmptyStream;
    HOST_CHECK(Try(L"\\dir\\over", FILE_OVERWRITE_IF, 0, FILE_WRITE_DATA, &File) == STATUS_SUCCESS);
    Kernel.OnPagingRelease = NULL;
    HOST_CHECK(File.Information == FILE_OVERWRITTEN && !Stream(&File)->DeletePending);
    HOST_CHECK((File.Object.Flags & (FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED)) == (FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED));
    HOST_CHECK(Stream(&Kept)->DeletePending);
    HOST_CHECK(Probe(L"\\dir\\over:open", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_DELETE_PENDING);
    HOST_CHECK(Probe(L"\\dir\\over:closed", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    Close(&Kept);
    HOST_CHECK(Probe(L"\\dir\\over:open", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_OBJECT_NAME_NOT_FOUND);
    Close(&File);
}

static VOID TestSharing(VOID)
{
    HOST_OPEN Alone = {.Name = L"\\dir\\big", .Disposition = FILE_OPEN, .Access = FILE_READ_DATA, .User = TRUE};
    HOST_FILE First, Second;
    LONG Handles = Volume->OpenHandleCount;

    HOST_CHECK(Create(&Alone, &First) == STATUS_SUCCESS);
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_SHARING_VIOLATION);
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, 0, FILE_READ_ATTRIBUTES) == STATUS_SUCCESS);
    HOST_CHECK(Stream(&First)->ShareAccess.OpenCount == 1 && Stream(&First)->UncleanCount == 1);
    Close(&First);

    HOST_CHECK(Try(L"\\dir\\big", FILE_OPEN, 0, FILE_READ_DATA, &First) == STATUS_SUCCESS);
    Kernel.ImageMapped = TRUE;
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, 0, FILE_WRITE_DATA) == STATUS_SHARING_VIOLATION);
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, FILE_DELETE_ON_CLOSE, DELETE) == STATUS_CANNOT_DELETE);
    Kernel.ImageMapped = FALSE;
    Kernel.OplockStatus = STATUS_CANNOT_BREAK_OPLOCK;
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, 0, FILE_WRITE_DATA) == STATUS_CANNOT_BREAK_OPLOCK);
    Kernel.OplockStatus = STATUS_OPLOCK_BREAK_IN_PROGRESS;
    HOST_CHECK(Try(L"\\dir\\big", FILE_OPEN, FILE_COMPLETE_IF_OPLOCKED, FILE_READ_DATA, &Second) == STATUS_OPLOCK_BREAK_IN_PROGRESS);
    Kernel.OplockStatus = STATUS_SUCCESS;
    HOST_CHECK(Second.Information == FILE_OPENED && Stream(&First)->ShareAccess.OpenCount == 2);
    Close(&Second);

    LockVolume();
    NtfsSetLinkDeletePending(Context(&First), TRUE);
    UnlockVolume();
    HOST_CHECK(Probe(L"\\dir\\big", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_DELETE_PENDING);
    HOST_CHECK(Probe(L"\\dir\\big", FILE_CREATE, 0, FILE_READ_DATA) == STATUS_DELETE_PENDING);
    LockVolume();
    NtfsSetLinkDeletePending(Context(&First), FALSE);
    UnlockVolume();
    HOST_CHECK(Stream(&First)->ShareAccess.OpenCount == 1 && Stream(&First)->ReferenceCount == 1);
    Close(&First);
    HOST_CHECK(Volume->OpenHandleCount == Handles);
}

static VOID TestFileIds(VOID)
{
    HOST_OPEN ById = {.Disposition = FILE_OPEN, .Options = FILE_OPEN_BY_FILE_ID, .Access = FILE_READ_DATA, .Share = 7,
                      .User = TRUE};
    HOST_FILE File;

    HOST_CHECK(Try(L"\\dir\\file", FILE_OPEN, 0, FILE_READ_DATA, &File) == STATUS_SUCCESS);
    ById.Id = Stream(&File)->FileReference;
    Close(&File);
    HOST_CHECK(Create(&ById, &File) == STATUS_SUCCESS && File.Information == FILE_OPENED);
    HOST_CHECK(Stream(&File)->FileReference == ById.Id);
    Close(&File);
    ById.Id += 1ULL << 48;
    HOST_CHECK(Create(&ById, &File) == STATUS_INVALID_PARAMETER);
    ById.Id = 0;
    HOST_CHECK(Create(&ById, &File) == STATUS_INVALID_PARAMETER);
}

static VOID TestVolumeOpens(VOID)
{
    HOST_OPEN Second = {.Name = L"", .Disposition = FILE_OPEN, .Access = FILE_READ_DATA};
    HOST_FILE File, Other;

    HOST_CHECK(Probe(L"", FILE_CREATE, 0, FILE_READ_DATA) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Probe(L"", FILE_OPEN, FILE_DIRECTORY_FILE, FILE_READ_DATA) == STATUS_NOT_A_DIRECTORY);
    HOST_CHECK(Probe(L"", FILE_OPEN, FILE_DELETE_ON_CLOSE, DELETE) == STATUS_CANNOT_DELETE);
    HOST_CHECK(Try(L"", FILE_OPEN, 0, FILE_READ_DATA, &File) == STATUS_SUCCESS && Context(&File)->IsVolumeOpen);
    HOST_CHECK(Volume->VolumeHandleCount == 1);
    HOST_CHECK(Create(&Second, &Other) == STATUS_SHARING_VIOLATION);
    HOST_CHECK(Volume->VolumeHandleCount == 1);
    Volume->VolumeLockOwner = &File.Object;
    HOST_CHECK(Probe(L"", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_ACCESS_DENIED);
    Volume->VolumeLockOwner = NULL;
    Close(&File);
    HOST_CHECK(Volume->VolumeHandleCount == 0);
    Volume->Dismounted = TRUE;
    HOST_CHECK(Probe(L"", FILE_OPEN, 0, FILE_READ_DATA) == STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(!NT_SUCCESS(Probe(L"\\dir", FILE_OPEN, 0, FILE_READ_DATA)));
    Volume->Dismounted = FALSE;
}

/* Every single allocation of an open fails once */
static VOID TestNoMemory(VOID)
{
    static const struct { PCWSTR Name; ULONG Disposition; } Rows[] =
    {
        {L"\\dir", FILE_OPEN}, {L"\\dir\\file", FILE_OPEN}, {L"\\dir\\file:one", FILE_OPEN}, {L"\\dir\\big", FILE_OVERWRITE},
        {L"\\dir\\file:two", FILE_SUPERSEDE}, {L"\\dir\\" LONG_LEAF, FILE_OPEN}, {L"", FILE_OPEN},
    };
    HOST_FILE File;
    LONG Handles = Volume->OpenHandleCount;
    ULONG Row, Allocations;

    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
    {
        for (Allocations = 0; Allocations < 64; Allocations++)
        {
            HostPoolFailAfter = Allocations;
            Try(Rows[Row].Name, Rows[Row].Disposition, 0, FILE_READ_DATA, &File);
            if (HostPoolFailAfter >= 0)
                break;
            HOST_CHECK_MSG(File.Status == STATUS_SUCCESS || File.Status == STATUS_INSUFFICIENT_RESOURCES,
                           "open %u without allocation %u: %x", Row, Allocations, File.Status);
            if (File.Status == STATUS_SUCCESS)
                Close(&File);
            HOST_CHECK(Volume->OpenHandleCount == Handles);
        }
        HostPoolFailAfter = -1;
        HOST_CHECK(Allocations && File.Status == STATUS_SUCCESS);
        if (File.Status == STATUS_SUCCESS)
            Close(&File);
    }
}

int main(void)
{
    HOST_CHECK(RamVolumeFormat() == STATUS_SUCCESS);
    MountVolume();
    MakeFiles();
    TestDispositions();
    TestFailedOpens();
    TestTargetBehindJunction();
    TestStreamSpellings();
    TestReadErrors();
    TestOverwrite();
    TestSharing();
    TestFileIds();
    TestVolumeOpens();
    TestNoMemory();
    return HOST_CHECK_DONE();
}
