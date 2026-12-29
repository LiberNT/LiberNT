/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A volume is marked dirty while its metadata changes, and the check recovers taken names and broken folders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include <ntfs_linux.h>
#include <ntfsformat.h>
#include <ntfslib_new_internal.h>

static const ULONG SectorBytes = 512, ClusterBytes = 4096, RecordBytes = 1024;
static const ULONGLONG TotalSectors = 32768;
static const USHORT Repair = VOL_DIRTY | VOL_FULL_CHKDSK, Scan = VOL_DIRTY | VOL_ONLINE_SCAN;

static std::string Path;
static ULONGLONG VolumeRecord, VolumeMirror;
static bool Watch, FailNext;
static ULONG Early, Watched, Checks, Failures;

#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static USHORT DiskFlags(_In_ ULONGLONG Record)
{
    alignas(8) UCHAR Data[RecordBytes];
    int Fd = open(Path.c_str(), O_RDONLY);

    if (Fd < 0 || pread(Fd, Data, sizeof(Data), static_cast<off_t>(Record)) != static_cast<ssize_t>(sizeof(Data)) ||
        !NT_SUCCESS(NtfsApplyFixup(reinterpret_cast<PNTFSRecordHeader>(Data), sizeof(Data), SectorBytes)))
    {
        abort();
    }
    close(Fd);
    for (ULONG Offset = reinterpret_cast<PFileRecordHeader>(Data)->AttributeOffset; Offset < sizeof(Data);)
    {
        PAttribute Attribute = reinterpret_cast<PAttribute>(Data + Offset);

        if (Attribute->AttributeType == TypeVolumeInformation)
            return reinterpret_cast<PVolumeInformationEx>(GetResidentDataPointer(Attribute))->Flags;
        if (Attribute->AttributeType == TypeAttributeEndMarker || Attribute->Length == 0)
            break;
        Offset += Attribute->Length;
    }
    abort();
}

static bool OnDisk(_In_ USHORT Flags)
{
    return DiskFlags(VolumeRecord) == Flags && DiskFlags(VolumeMirror) == Flags;
}

extern "C" NTFS_WRITE_VOLUME_ROUTINE __real_NtfsWriteVolumeContext;
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void* Context, ULONG Sector, ULONGLONG Offset, ULONG Length, PUCHAR Buffer)
{
    if (Watch && Offset != VolumeRecord && Offset != VolumeMirror)
    {
        Watched++;
        if (!(DiskFlags(VolumeRecord) & VOL_DIRTY))
            Early++;
        if (FailNext)
        {
            FailNext = false;
            return STATUS_INVALID_DEVICE_STATE;
        }
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Offset, Length, Buffer);
}

static NTSTATUS ImageWrite(_In_ PVOID Context, _In_ ULONGLONG Offset, _In_ ULONG Length, _In_ const void* Buffer)
{
    return pwrite(*static_cast<int*>(Context), Buffer, Length, static_cast<off_t>(Offset)) == static_cast<ssize_t>(Length)
        ? STATUS_SUCCESS
        : STATUS_END_OF_FILE;
}

static PVOID ImageAlloc(_In_ PVOID, _In_ ULONG Length)
{
    return malloc(Length);
}

static void ImageFree(_In_ PVOID, _In_ PVOID Buffer)
{
    free(Buffer);
}

static PNtfsVolume Open()
{
    PNtfsVolume Volume = NULL;

    if (!NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Path.c_str(), nullptr)) ||
        !NT_SUCCESS(NtfsProbePartitionAndOpenVolume(SectorBytes, &Volume)))
    {
        abort();
    }
    return Volume;
}

static void Close(_In_ PNtfsVolume Volume)
{
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static void Format()
{
    NtfsFormatParameters Params;
    int Fd = open(Path.c_str(), O_RDWR | O_TRUNC);
    PNtfsVolume Volume;
    PVolume V;

    std::memset(&Params, 0, sizeof(Params));
    Params.TotalSectors = TotalSectors;
    Params.BytesPerSector = SectorBytes;
    Params.SectorsPerCluster = ClusterBytes / SectorBytes;
    Params.MediaDescriptor = 0xF8;
    Params.QuickFormat = TRUE;
    Params.IoContext = &Fd;
    Params.Write = ImageWrite;
    Params.Allocate = ImageAlloc;
    Params.Free = ImageFree;
    if (Fd < 0 || ftruncate(Fd, static_cast<off_t>(TotalSectors * SectorBytes)) != 0 || !NT_SUCCESS(NtfsVolumeFormat(&Params)))
        abort();
    close(Fd);

    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    if (!NT_SUCCESS(V->MFT->GetFileRecordDiskOffset(_Volume, &VolumeRecord)))
    {
        abort();
    }
    PFileRecord Mirror;
    if (!NT_SUCCESS(V->MFT->GetFileRecord(_MFTMirr, &Mirror)))
        abort();
    VolumeMirror = Mirror->FindNonResidentData(Mirror->GetAttribute(TypeData, NULL))->LCN * ClusterBytes + _Volume * RecordBytes;
    delete Mirror;
    Close(Volume);
}

static NTSTATUS Create(_In_ PNtfsVolume Volume, _In_ const char* Text, _In_ BOOLEAN Directory, _Out_opt_ PULONGLONG Reference = NULL)
{
    WCHAR Name[64];
    ULONG Length = 0;
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;

    for (; Text[Length]; Length++)
        Name[Length] = static_cast<WCHAR>(Text[Length]);
    Name[Length] = 0;
    Status = NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(Volume), Name, Length, Directory, 0, &File);
    if (NT_SUCCESS(Status) && Reference)
    {
        PFileRecord Record = reinterpret_cast<PFileRecord>(File);

        *Reference = Record->RecordNumber | (static_cast<ULONGLONG>(Record->Header->SequenceNumber) << 48);
    }
    NtfsFileRecordDestroy(File);
    return Status;
}

static USHORT Reported(_In_ PNtfsVolume Volume)
{
    USHORT Flags = 0xFFFF;

    CHECK(NT_SUCCESS(NtfsVolumeQueryFlags(Volume, &Flags)));
    return Flags;
}

/* The driver writes file data after it has released the metadata lock, and the mark needs that lock */
static void TestDataLeavesMark()
{
    static UCHAR Data[2 * ClusterBytes];
    PNtfsVolume Volume;
    PFileRecord Record;
    PNtfsFileRecord File;
    ULONGLONG Reference;
    ULONG Length = sizeof(Data);
    LARGE_INTEGER Start;

    Format();
    Volume = Open();
    CHECK(NT_SUCCESS(NtfsVolumeTrackUse(Volume, TRUE)));
    if (!NT_SUCCESS(Create(Volume, "\\data.bin", FALSE, &Reference)) ||
        !NT_SUCCESS(reinterpret_cast<PVolume>(Volume)->MFT->GetFileRecord(static_cast<ULONG>(Reference), &Record)))
    {
        abort();
    }
    File = reinterpret_cast<PNtfsFileRecord>(Record);
    Start.QuadPart = 0;
    CHECK(NT_SUCCESS(NtfsFileRecordWriteFileData(File, TypeData, NULL, Data, &Length, &Start)));
    CHECK(OnDisk(VOL_DIRTY));
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(0));

    std::memset(Data, 0x5A, sizeof(Data));
    PDataRun Runs = NtfsFileRecordSnapshotRuns(File, NtfsFileRecordGetAttribute(File, TypeData, NULL));
    CHECK(NT_SUCCESS(NtfsWriteAndFreeRunSnapshot(Volume, Runs, 0, ClusterBytes, Data, ClusterBytes, NULL)));
    CHECK(OnDisk(0));

    std::memset(Data, 0, sizeof(Data));
    Length = sizeof(Data);
    CHECK(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, NULL, Data, &Length, 0)));
    CHECK(Data[0] == 0 && Data[ClusterBytes - 1] == 0 && Data[ClusterBytes] == 0x5A && Data[2 * ClusterBytes - 1] == 0x5A);
    NtfsFileRecordDestroy(File);
    Close(Volume);
}

static void TestMark()
{
    WCHAR Label[] = L"CHANGED";
    PNtfsVolume Volume;

    Format();
    Volume = Open();
    CHECK(NT_SUCCESS(NtfsVolumeTrackUse(Volume, TRUE)));
    CHECK(OnDisk(0));
    Watch = true;
    CHECK(NT_SUCCESS(Create(Volume, "\\first.txt", FALSE)));
    CHECK(Watched != 0 && Early == 0);
    CHECK(OnDisk(VOL_DIRTY) && Reported(Volume) == 0);
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(0));

    /* The label is in the record that carries the mark */
    CHECK(NT_SUCCESS(NtfsVolumeSetVolumeLabel(Volume, Label, 7 * sizeof(WCHAR))));
    CHECK(OnDisk(VOL_DIRTY));
    CHECK(NT_SUCCESS(NtfsVolumeSetVolumeLabel(Volume, Label, 6 * sizeof(WCHAR))));
    CHECK(OnDisk(VOL_DIRTY));
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(0));

    /* A repair somebody asked for outlives the clean end of the use, whether it came before the first write or after */
    CHECK(NT_SUCCESS(NtfsVolumeSetFlags(Volume, Repair, 0)));
    CHECK(Reported(Volume) == Repair);
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(Repair));
    CHECK(NT_SUCCESS(NtfsVolumeSetFlags(Volume, 0, Repair)));
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(0));

    /* An interruption needs a repair even where only a scan was needed before */
    CHECK(NT_SUCCESS(NtfsVolumeSetFlags(Volume, Scan, 0)));
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(Scan));
    CHECK(NT_SUCCESS(Create(Volume, "\\second.txt", FALSE)));
    CHECK(OnDisk(VOL_DIRTY) && Reported(Volume) == Scan);
    CHECK(NtfsVolumeNeedsStartupRepair(DiskFlags(VolumeRecord)));
    CHECK(NT_SUCCESS(NtfsVolumeTrackUse(Volume, FALSE)));
    CHECK(OnDisk(Scan));

    /* The owner of a locked volume changes the flags itself */
    Watch = false;
    CHECK(NT_SUCCESS(NtfsVolumeSetFlags(Volume, 0, Scan)));
    CHECK(NT_SUCCESS(Create(Volume, "\\third.txt", FALSE)));
    CHECK(OnDisk(0));

    CHECK(NT_SUCCESS(NtfsVolumeTrackUse(Volume, TRUE)));
    Watch = FailNext = true;
    CHECK(!NT_SUCCESS(Create(Volume, "\\fourth.txt", FALSE)));
    CHECK(NT_SUCCESS(NtfsVolumeSettle(Volume)));
    CHECK(OnDisk(VOL_DIRTY));
    CHECK(Early == 0);
    Watch = FailNext = false;
    Close(Volume);
}

static void TestTakenName()
{
    WCHAR Text[] = L"same.txt";
    UNICODE_STRING Name;
    ULONGLONG Parent, Orphan, Owner;
    PFileRecord Directory_, Found;
    NtfsCheckResult Result;
    PNtfsVolume Volume;
    PVolume V;

    Format();
    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(Create(Volume, "\\d", TRUE, &Parent)));
    Name.Buffer = Text;
    Name.Length = Name.MaximumLength = 8 * sizeof(WCHAR);
    for (ULONG Index = 0; Index < 2; Index++)
    {
        CHECK(NT_SUCCESS(Create(Volume, "\\d\\same.txt", FALSE, &Orphan)));
        CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Parent), &Directory_)));
        {
            Directory Listing(V);

            CHECK(NT_SUCCESS(Listing.RemoveFileFromDirectory(Directory_, Orphan, &Name)));
        }
        delete Directory_;
    }
    CHECK(NT_SUCCESS(Create(Volume, "\\d\\same.txt", FALSE, &Owner)));
    CHECK(static_cast<ULONG>(Owner) != static_cast<ULONG>(Orphan));

    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, TRUE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0 && Result.RecoveredFiles == 2);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0);

    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Parent), &Directory_)));
    CHECK(NT_SUCCESS(V->MFT->GetFileRecordInDirectory(Directory_, Text, &Found)) && Found->RecordNumber == static_cast<ULONG>(Owner));
    delete Found;
    delete Directory_;
    Close(Volume);
}

/* A replaced file whose rename was cut short: the new file still has both names, the old one owns the second. */
static void TestHalfRenamed()
{
    WCHAR Path_[] = L"\\d\\new.tmp", Link[] = L"\\d\\new.dat", Kept[] = L"new.tmp", Taken[] = L"new.dat";
    UNICODE_STRING Name;
    ULONGLONG Parent, File, Owner;
    PFileRecord Directory_, Found;
    NtfsCheckResult Result;
    PNtfsVolume Volume;
    PVolume V;

    Format();
    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(Create(Volume, "\\d", TRUE, &Parent)));
    CHECK(NT_SUCCESS(Create(Volume, "\\d\\new.tmp", FALSE, &File)));
    CHECK(NT_SUCCESS(V->MFT->CreateHardLink(Path_, Link)));
    Name.Buffer = Taken;
    Name.Length = Name.MaximumLength = 7 * sizeof(WCHAR);
    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Parent), &Directory_)));
    {
        Directory Listing(V);

        CHECK(NT_SUCCESS(Listing.RemoveFileFromDirectory(Directory_, File, &Name)));
    }
    delete Directory_;
    CHECK(NT_SUCCESS(Create(Volume, "\\d\\new.dat", FALSE, &Owner)));

    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, TRUE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0 && Result.RemovedNames == 1 && Result.RecoveredFiles == 0);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0);
    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Parent), &Directory_)));
    CHECK(NT_SUCCESS(V->MFT->GetFileRecordInDirectory(Directory_, Kept, &Found)) && Found->RecordNumber == static_cast<ULONG>(File) &&
          Found->Header->HardLinkCount == 1);
    delete Found;
    CHECK(NT_SUCCESS(V->MFT->GetFileRecordInDirectory(Directory_, Taken, &Found)) && Found->RecordNumber == static_cast<ULONG>(Owner));
    delete Found;
    delete Directory_;
    Close(Volume);
}

enum Damage { LostNode, WrongName, UnreachableNode };

static const ULONG FolderFiles = 120;

static void FileName(_Out_ PWCHAR Name, _In_ ULONG Number)
{
    char Text[32];

    snprintf(Text, sizeof(Text), "a file in the folder %03u", static_cast<unsigned>(Number));
    for (ULONG Index = 0; Index < sizeof(Text); Index++)
        Name[Index] = static_cast<WCHAR>(Text[Index]);
}

static PIndexEntry FirstEntry(_In_ PIndexNodeHeader Header)
{
    return reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) + Header->IndexOffset);
}

static ULONGLONG NodeOffset(_In_ PFileRecord File, _In_ PIndexEntry Entry)
{
    PDataRun Runs = File->FindNonResidentData(File->GetAttribute(TypeIndexAllocation, const_cast<PWSTR>(NtfsI30Name)));
    ULONGLONG Vcn = *GetSubnodeVCN(Entry), Offset = 0;

    for (PDataRun Run = Runs; Run && !Offset; Run = Run->NextRun)
    {
        if (Vcn < Run->Length)
            Offset = (Run->LCN + Vcn) * ClusterBytes;
        else
            Vcn -= Run->Length;
    }
    FreeDataRun(Runs);
    return Offset;
}

static PIndexNodeHeader ReadNode(_In_ PVolume V, _In_ ULONGLONG Offset, _Out_ PUCHAR Node)
{
    PIndexBuffer Buffer = reinterpret_cast<PIndexBuffer>(Node);

    if (!NT_SUCCESS(V->ReadVolume(Offset, ClusterBytes, Node)) ||
        !NT_SUCCESS(NtfsApplyFixup(&Buffer->RecordHeader, ClusterBytes, SectorBytes)))
    {
        abort();
    }
    return &Buffer->IndexHeader;
}

/* The files of the folder take three levels: the root leads to one node, whose entries lead to the leaves. */
static void Break(_In_ PVolume V, _In_ ULONG Folder, _In_ Damage Kind)
{
    alignas(8) UCHAR Node[ClusterBytes], Leaf[ClusterBytes];
    PUCHAR Changed = Leaf;
    PFileRecord File;
    PIndexEntry First, Second;
    ULONGLONG Offset, LeafOffset;

    if (!NT_SUCCESS(V->MFT->GetFileRecord(Folder, &File)))
        abort();
    First = FirstEntry(&reinterpret_cast<PIndexRootEx>(
        GetResidentDataPointer(File->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(NtfsI30Name))))->Header);
    CHECK(First->Flags == (INDEX_ENTRY_NODE | INDEX_ENTRY_END));
    Offset = NodeOffset(File, First);
    First = FirstEntry(ReadNode(V, Offset, Node));
    CHECK(First->Flags == INDEX_ENTRY_NODE);
    Second = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(First) + First->EntryLength);
    CHECK(Second->Flags & INDEX_ENTRY_NODE);
    LeafOffset = NodeOffset(File, First);
    delete File;

    if (Kind == UnreachableNode)
    {
        *GetSubnodeVCN(First) = *GetSubnodeVCN(Second);
        Changed = Node;
    }
    else
    {
        Offset = LeafOffset;
        reinterpret_cast<PFileNameEx>(FirstEntry(ReadNode(V, Offset, Leaf))->IndexStream)->Name[0] = 'z';
    }
    CHECK(NT_SUCCESS(NtfsCommitFixup(&reinterpret_cast<PIndexBuffer>(Changed)->RecordHeader, ClusterBytes, SectorBytes)));
    if (Kind == LostNode)
        std::memset(Changed, 0x5A, ClusterBytes);
    CHECK(NT_SUCCESS(V->WriteVolume(Offset, ClusterBytes, Changed)));
}

static void TestBrokenFolder(_In_ Damage Kind)
{
    WCHAR Text[32];
    UNICODE_STRING Name;
    ULONGLONG Folder, Unlisted, Files[FolderFiles];
    PFileRecord Directory_, Found;
    NtfsCheckResult Result;
    PNtfsVolume Volume;
    PVolume V;

    Format();
    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(Create(Volume, "\\d", TRUE, &Folder)));

    /* An older file claims the last name without being listed; the listed one has to keep it */
    FileName(Text, FolderFiles - 1);
    Name.Buffer = Text;
    Name.Length = Name.MaximumLength = 24 * sizeof(WCHAR);
    CHECK(NT_SUCCESS(Create(Volume, "\\d\\a file in the folder 119", FALSE, &Unlisted)));
    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Folder), &Directory_)));
    {
        Directory Listing(V);

        CHECK(NT_SUCCESS(Listing.RemoveFileFromDirectory(Directory_, Unlisted, &Name)));
    }
    delete Directory_;
    for (ULONG Index = 0; Index < FolderFiles; Index++)
    {
        char Path_[40];

        snprintf(Path_, sizeof(Path_), "\\d\\a file in the folder %03u", static_cast<unsigned>(Index));
        CHECK(NT_SUCCESS(Create(Volume, Path_, FALSE, &Files[Index])));
    }
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 1);

    Break(V, static_cast<ULONG>(Folder), Kind);
    CHECK(NT_SUCCESS(V->FlushVolume()));
    Close(Volume);

    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors > 1);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, TRUE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0 && Result.RecoveredFiles == 1);
    Close(Volume);

    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0);
    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Folder), &Directory_)));
    ULONG Missing = 0;
    for (ULONG Index = 0; Index < FolderFiles; Index++)
    {
        FileName(Text, Index);
        if (!NT_SUCCESS(V->MFT->GetFileRecordInDirectory(Directory_, Text, &Found)))
        {
            Missing++;
            continue;
        }
        if (Found->RecordNumber != static_cast<ULONG>(Files[Index]))
            Missing++;
        delete Found;
    }
    CHECK(Missing == 0);
    printf("broken folder %d: %u of %u files missing, %llu errors left\n", Kind, Missing, FolderFiles,
           static_cast<unsigned long long>(Result.Errors));
    delete Directory_;
    Close(Volume);
}

/* One file with so many names that most of them live in extension records. */
static void TestBrokenFolderOfLinks()
{
    WCHAR Text[32];
    ULONGLONG Folder, File;
    PFileRecord Directory_, Found;
    NtfsCheckResult Result;
    PNtfsVolume Volume;
    PVolume V;
    ULONG Missing = 0;

    Format();
    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(Create(Volume, "\\d", TRUE, &Folder)));
    CHECK(NT_SUCCESS(Create(Volume, "\\d\\a file in the folder 000", FALSE, &File)));
    for (ULONG Index = 1; Index < FolderFiles; Index++)
    {
        WCHAR Existing[40] = L"\\d\\", Link[40] = L"\\d\\";

        FileName(Existing + 3, 0);
        FileName(Link + 3, Index);
        CHECK(NT_SUCCESS(V->MFT->CreateHardLink(Existing, Link)));
    }
    Break(V, static_cast<ULONG>(Folder), LostNode);
    CHECK(NT_SUCCESS(V->FlushVolume()));
    Close(Volume);

    Volume = Open();
    V = reinterpret_cast<PVolume>(Volume);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, TRUE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0 && Result.RecoveredFiles == 0 && Result.RemovedNames == 0);
    CHECK(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, NULL, NULL, &Result)));
    CHECK(Result.Errors == 0);
    CHECK(NT_SUCCESS(V->MFT->GetFileRecord(static_cast<ULONG>(Folder), &Directory_)));
    for (ULONG Index = 0; Index < FolderFiles; Index++)
    {
        FileName(Text, Index);
        if (!NT_SUCCESS(V->MFT->GetFileRecordInDirectory(Directory_, Text, &Found)))
        {
            Missing++;
            continue;
        }
        if (Found->RecordNumber != static_cast<ULONG>(File) || Found->Header->HardLinkCount != FolderFiles)
            Missing++;
        delete Found;
    }
    delete Directory_;
    CHECK(Missing == 0);
    printf("folder of links: %u of %u names missing, %llu errors left\n", Missing, FolderFiles,
           static_cast<unsigned long long>(Result.Errors));
    Close(Volume);
}

int main()
{
    char Template[] = "/tmp/ntfslib-interrupted.XXXXXX";
    int Fd = mkstemp(Template);

    if (Fd < 0)
        return 1;
    close(Fd);
    Path = Template;
    TestDataLeavesMark();
    TestMark();
    TestTakenName();
    TestHalfRenamed();
    TestBrokenFolderOfLinks();
    TestBrokenFolder(LostNode);
    TestBrokenFolder(WrongName);
    TestBrokenFolder(UnreachableNode);
    unlink(Template);
    printf("interrupted_volume: %u checks, %u failures, %u watched writes, %u before the mark\n", Checks, Failures, Watched, Early);
    return Failures != 0;
}
