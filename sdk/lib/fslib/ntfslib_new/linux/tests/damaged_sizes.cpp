/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify that wrong sizes and flags in the metadata of a volume are refused where they are used
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ntfs_linux.h>
#include <ntfsformat.h>
#include <ntfslib_new_internal.h>

static const ULONG SectorBytes = 512, ClusterBytes = 4096, RecordBytes = 1024, FileCount = 60;
static const ULONGLONG TotalSectors = 32768;

/* Where the blocks are that the cases change */
static ULONGLONG DirectoryRecord, NodeOffset, OwnerRecord, MftOffset;
static ULONG DirectoryNumber;
static WCHAR Separator[NTFS_MAX_FILE_NAME_LENGTH + 4];
static ULONG SeparatorLength;
static std::string Path;

static NTSTATUS ImageWrite(_In_ PVOID Context, _In_ ULONGLONG Offset, _In_ ULONG Length, _In_ const void* Buffer)
{
    return pwrite(*static_cast<int*>(Context), Buffer, Length, static_cast<off_t>(Offset)) == static_cast<ssize_t>(Length)
        ? STATUS_SUCCESS
        : STATUS_END_OF_FILE;
}

static PVOID ImageAlloc(_In_ PVOID Context, _In_ ULONG Length)
{
    (void)Context;
    return malloc(Length);
}

static void ImageFree(_In_ PVOID Context, _In_ PVOID Buffer)
{
    (void)Context;
    free(Buffer);
}

static ULONG MakeText(_Out_ PWCHAR Text, _In_ const char* Source)
{
    ULONG Length;

    for (Length = 0; Source[Length]; Length++)
        Text[Length] = static_cast<WCHAR>(Source[Length]);
    Text[Length] = 0;
    return Length;
}

static PVolume OpenVolume()
{
    PNtfsVolume Volume = NULL;

    if (!NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Path.c_str(), nullptr)) ||
        !NT_SUCCESS(NtfsProbePartitionAndOpenVolume(SectorBytes, &Volume)))
    {
        return NULL;
    }
    return reinterpret_cast<PVolume>(Volume);
}

static bool Format(_In_ int Fd)
{
    NtfsFormatParameters Params;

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
    return NT_SUCCESS(NtfsVolumeFormat(&Params));
}

/* One directory with more files than an index block holds, so that an entry of a higher level separates two blocks */
static bool Populate()
{
    WCHAR Name[64];
    char Text[64];
    PNtfsFileRecord File;
    PFileRecord Directory = NULL;
    PVolume Volume = OpenVolume();
    PNtfsMasterFileTable Mft;
    PIndexNodeHeader Header;
    PAttribute Attribute;
    PDataRun Run;
    UCHAR Node[ClusterBytes];
    bool Found = false;

    if (!Volume)
        return false;
    Mft = reinterpret_cast<PNtfsMasterFileTable>(Volume->MFT);
    for (ULONG Index = 0; Index <= FileCount; Index++)
    {
        if (Index == 0)
            snprintf(Text, sizeof(Text), "\\d");
        else
            snprintf(Text, sizeof(Text), "\\d\\a_rather_long_file_name_%02u.txt", (unsigned)Index);
        if (!NT_SUCCESS(NtfsMasterFileTableCreateFile(Mft, Name, MakeText(Name, Text), Index == 0, 0, &File)))
            return false;
        if (Index == 0)
            DirectoryNumber = reinterpret_cast<PFileRecord>(File)->RecordNumber;
        if (Index == 1 &&
            !NT_SUCCESS(Volume->MFT->GetFileRecordDiskOffset(reinterpret_cast<PFileRecord>(File)->RecordNumber, &OwnerRecord)))
        {
            return false;
        }
        NtfsFileRecordDestroy(File);
    }

    if (!NT_SUCCESS(Volume->MFT->GetFileRecord(DirectoryNumber, &Directory)) ||
        !NT_SUCCESS(Volume->MFT->GetFileRecordDiskOffset(DirectoryNumber, &DirectoryRecord)) ||
        !NT_SUCCESS(Volume->MFT->GetFileRecordDiskOffset(_MFT, &MftOffset)))
    {
        return false;
    }
    Attribute = Directory->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(L"$I30"));
    if (!Attribute)
        return false;
    Header = &reinterpret_cast<PIndexRootEx>(GetResidentDataPointer(Attribute))->Header;
    Attribute = Directory->GetAttribute(TypeIndexAllocation, const_cast<PWSTR>(L"$I30"));
    for (ULONG Depth = 0; Attribute && Depth < 4 && !Found; Depth++)
    {
        PIndexEntry Entry = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) + Header->IndexOffset);
        ULONGLONG Vcn;

        if (!(Entry->Flags & INDEX_ENTRY_NODE))
            break;
        Vcn = *GetSubnodeVCN(Entry);
        if (!(Entry->Flags & INDEX_ENTRY_END))
        {
            PFileNameEx FileName = reinterpret_cast<PFileNameEx>(Entry->IndexStream);

            SeparatorLength = MakeText(Separator, "\\d\\") + FileName->NameLength;
            std::memcpy(Separator + 3, FileName->Name, FileName->NameLength * sizeof(WCHAR));
            Found = true;
        }
        for (Run = Directory->FindNonResidentData(Attribute); Run && Vcn >= Run->Length; Run = Run->NextRun)
            Vcn -= Run->Length;
        if (!Run)
            return false;
        NodeOffset = (Run->LCN + Vcn) * ClusterBytes;
        if (!NT_SUCCESS(Volume->ReadVolume(NodeOffset, sizeof(Node), Node)) ||
            !NT_SUCCESS(NtfsApplyFixup(&reinterpret_cast<PIndexBuffer>(Node)->RecordHeader, sizeof(Node), SectorBytes)))
        {
            return false;
        }
        Header = &reinterpret_cast<PIndexBuffer>(Node)->IndexHeader;
    }
    delete Directory;
    NtfsVolumeDestroy(reinterpret_cast<PNtfsVolume>(Volume));
    NtfsDiskCloseLinux();
    return Found;
}

struct Change
{
    ULONGLONG Offset;
    std::vector<UCHAR> Data;
};

/* None of the changed fields is in the last two bytes of a sector, which the update sequence replaces */
static bool Patch(_In_ const Change& Change)
{
    int Fd = open(Path.c_str(), O_RDWR);
    bool Done = Fd >= 0 && pwrite(Fd, Change.Data.data(), Change.Data.size(), static_cast<off_t>(Change.Offset)) ==
                               static_cast<ssize_t>(Change.Data.size());

    if (Fd >= 0)
        close(Fd);
    return Done;
}

static ULONGLONG ReadValue(_In_ ULONGLONG Offset, _In_ size_t Length)
{
    ULONGLONG Value = 0;
    int Fd = open(Path.c_str(), O_RDONLY);

    if (Fd < 0 || pread(Fd, &Value, Length, static_cast<off_t>(Offset)) != static_cast<ssize_t>(Length))
        abort();
    close(Fd);
    return Value;
}

/* The disk offset of the value of a resident attribute */
static ULONGLONG FindAttribute(_In_ ULONGLONG Record, _In_ ULONG Type)
{
    UCHAR Data[RecordBytes];
    int Fd = open(Path.c_str(), O_RDONLY);
    ULONG Offset;

    if (Fd < 0 || pread(Fd, Data, sizeof(Data), static_cast<off_t>(Record)) != static_cast<ssize_t>(sizeof(Data)))
        abort();
    close(Fd);
    for (Offset = reinterpret_cast<PFileRecordHeader>(Data)->AttributeOffset; Offset < sizeof(Data);)
    {
        PAttribute Attribute = reinterpret_cast<PAttribute>(Data + Offset);

        if (Attribute->AttributeType == Type && !Attribute->IsNonResident)
            return Record + Offset + Attribute->Resident.DataOffset;
        if (Attribute->AttributeType == TypeAttributeEndMarker || Attribute->Length == 0)
            break;
        Offset += Attribute->Length;
    }
    abort();
}

static NTSTATUS LoadDirectory()
{
    PVolume Volume = OpenVolume();
    PFileRecord File = NULL;
    NTSTATUS Status;

    if (!Volume)
        return STATUS_INVALID_DEVICE_STATE;
    Status = Volume->MFT->GetFileRecord(DirectoryNumber, &File);
    if (NT_SUCCESS(Status))
    {
        Directory Index(Volume);

        Status = Index.LoadDirectory(File);
    }
    return Status;
}

static NTSTATUS ListDirectory()
{
    PVolume Volume = OpenVolume();
    PFileRecord File = NULL;
    std::vector<UCHAR> Buffer(65536);
    ULONG Length = static_cast<ULONG>(Buffer.size());
    NTSTATUS Status;

    if (!Volume)
        return STATUS_INVALID_DEVICE_STATE;
    Status = Volume->MFT->GetFileRecord(DirectoryNumber, &File);
    if (NT_SUCCESS(Status))
    {
        Directory Index(Volume);

        Status = Index.LoadDirectory(File);
        if (NT_SUCCESS(Status))
            Status = Index.GetFileBothDirInfo(FALSE, TRUE, NULL, FileBothDirectoryInformation, Buffer.data(), &Length);
    }
    return Status;
}

static NTSTATUS DeleteSeparator()
{
    PVolume Volume = OpenVolume();

    return Volume ? NtfsMasterFileTableDeleteFile(reinterpret_cast<PNtfsMasterFileTable>(Volume->MFT), Separator,
                                                  SeparatorLength, FALSE)
                  : STATUS_INVALID_DEVICE_STATE;
}

static NTSTATUS SetLabel()
{
    WCHAR Label[] = L"CHANGED";
    PVolume Volume = OpenVolume();

    return Volume ? NtfsVolumeSetVolumeLabel(reinterpret_cast<PNtfsVolume>(Volume), Label, 7 * sizeof(WCHAR))
                  : STATUS_INVALID_DEVICE_STATE;
}

static NTSTATUS WriteFirstFile()
{
    WCHAR Name[64];
    ULONG Rest, Length = MakeText(Name, "\\d\\a_rather_long_file_name_01.txt");
    PNtfsFileRecord File = NULL;
    std::vector<UCHAR> Data(5000);
    LARGE_INTEGER Offset;
    NTSTATUS Status;
    PVolume Volume = OpenVolume();

    if (!Volume)
        return STATUS_INVALID_DEVICE_STATE;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(reinterpret_cast<PNtfsMasterFileTable>(Volume->MFT), Name, Length,
                                                         TRUE, &Rest, &File);
    if (!NT_SUCCESS(Status))
        return Status;
    Offset.QuadPart = 0;
    Length = static_cast<ULONG>(Data.size());
    return NtfsFileRecordWriteFileData(File, TypeData, NULL, Data.data(), &Length, &Offset);
}

struct DamageCase
{
    const char* Name;
    std::vector<Change> Changes;
    NTSTATUS (*Test)();
    NTSTATUS Expected;
};

static std::vector<UCHAR> Bytes(_In_ ULONGLONG Value, _In_ size_t Length)
{
    std::vector<UCHAR> Data(Length);

    for (size_t Index = 0; Index < Length; Index++)
        Data[Index] = static_cast<UCHAR>(Value >> (8 * Index));
    return Data;
}

int main()
{
    char Template[] = "/tmp/ntfslib-damaged.XXXXXX";
    int Fd = mkstemp(Template), Failures = 0;
    std::vector<UCHAR> Image(TotalSectors * SectorBytes);

    if (Fd < 0)
        return 1;
    Path = Template;
    if (ftruncate(Fd, static_cast<off_t>(Image.size())) != 0 || !Format(Fd) || !Populate() ||
        pread(Fd, Image.data(), Image.size(), 0) != static_cast<ssize_t>(Image.size()))
    {
        fprintf(stderr, "could not make the volume\n");
        unlink(Template);
        return 1;
    }

    const ULONGLONG RootHeader = FindAttribute(DirectoryRecord, TypeIndexRoot) + FIELD_OFFSET(IndexRootEx, Header);
    const ULONGLONG NodeHeader = NodeOffset + FIELD_OFFSET(IndexBuffer, IndexHeader);
    const ULONGLONG Permissions = FIELD_OFFSET(StandardInformationEx, FilePermissions);
    /* The first two names of the index block, as the long and the short name of one file */
    const ULONGLONG FirstEntry = NodeHeader + ReadValue(NodeHeader, 4);
    const ULONGLONG SecondEntry = FirstEntry + ReadValue(FirstEntry + FIELD_OFFSET(IndexEntry, EntryLength), 2);
    const ULONGLONG NameType = FIELD_OFFSET(IndexEntry, IndexStream) + FIELD_OFFSET(FileNameEx, NameType);
    const DamageCase Cases[] =
    {
        { "unchanged: load", {}, LoadDirectory, STATUS_SUCCESS },
        { "unchanged: list", {}, ListDirectory, STATUS_SUCCESS },
        { "unchanged: delete", {}, DeleteSeparator, STATUS_SUCCESS },
        { "unchanged: label", {}, SetLabel, STATUS_SUCCESS },
        { "unchanged: write", {}, WriteFirstFile, STATUS_SUCCESS },
        { "index root sizes that wrap", { { RootHeader, Bytes(0xFFFFFFF8FFFFFF00ULL, 8) } }, LoadDirectory,
          STATUS_FILE_CORRUPT_ERROR },
        { "index block sizes that wrap", { { NodeHeader, Bytes(0xFFFFFFF8FFFFFF00ULL, 8) } }, LoadDirectory,
          STATUS_FILE_CORRUPT_ERROR },
        { "entries beyond the index block", { { NodeHeader + 4, Bytes(0x00400000, 4) } }, DeleteSeparator,
          STATUS_FILE_CORRUPT_ERROR },
        { "space beyond the index block", { { NodeHeader + 8, Bytes(0x00400000, 4) } }, DeleteSeparator,
          STATUS_FILE_CORRUPT_ERROR },
        { "short name that is long",
          { { FirstEntry + NameType, Bytes(NAME_TYPE_WIN32, 1) }, { SecondEntry, Bytes(ReadValue(FirstEntry, 8), 8) },
            { SecondEntry + NameType, Bytes(NAME_TYPE_DOS, 1) } }, ListDirectory, STATUS_FILE_CORRUPT_ERROR },
        { "sparse $MFT", { { FindAttribute(MftOffset, TypeStandardInformation) + Permissions, Bytes(FILE_PERM_SPARSE, 4) } },
          SetLabel, STATUS_SUCCESS },
        { "sparse $MFTMirr", { { FindAttribute(MftOffset + RecordBytes, TypeStandardInformation) + Permissions,
          Bytes(FILE_PERM_SPARSE, 4) } }, SetLabel, STATUS_SUCCESS },
        { "no $MFTMirr record", { { MftOffset + RecordBytes, Bytes(0x44414142, 4) } }, SetLabel, STATUS_SUCCESS },
        { "file in an extension record", { { OwnerRecord + FIELD_OFFSET(FileRecordHeader, BaseFileRecord), Bytes(5, 8) } },
          WriteFirstFile, STATUS_FILE_CORRUPT_ERROR },
    };

    for (const DamageCase& Case : Cases)
    {
        int Result = 0;
        pid_t Child;

        if (pwrite(Fd, Image.data(), Image.size(), 0) != static_cast<ssize_t>(Image.size()) ||
            !std::all_of(Case.Changes.begin(), Case.Changes.end(), Patch))
        {
            return 1;
        }
        fflush(stdout);
        fflush(stderr);
        Child = fork();
        if (Child == 0)
        {
            NTSTATUS Status = Case.Test();

            if (Status != Case.Expected)
                printf("FAIL %s: got 0x%08x, expected 0x%08x\n", Case.Name, (unsigned)Status, (unsigned)Case.Expected);
            fflush(stdout);
            _exit(Status == Case.Expected ? 0 : 1);
        }
        if (Child < 0 || waitpid(Child, &Result, 0) != Child)
            return 1;
        if (WIFSIGNALED(Result))
            printf("FAIL %s: stopped by signal %d\n", Case.Name, WTERMSIG(Result));
        if (Result != 0)
            Failures++;
    }
    printf("%d cases, %d failures\n", (int)(sizeof(Cases) / sizeof(Cases[0])), Failures);
    close(Fd);
    unlink(Template);
    return Failures != 0;
}
