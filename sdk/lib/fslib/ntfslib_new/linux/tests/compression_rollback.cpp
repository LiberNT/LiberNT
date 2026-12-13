/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check on-disk allocation when changing compression fails
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <ntfs_linux.h>

static ULONG RecordNumber;
static unsigned RecordWrites;
static bool Inject, FailRecovery;
static bool CountOnly;
static long TargetRecord = -1;
static ULONG SeenRecords[64];
static unsigned SeenWrites[64];
static unsigned SeenCount;

static unsigned NoteRecordWrite(ULONG Record)
{
    for (unsigned Index = 0; Index < SeenCount; ++Index)
    {
        if (SeenRecords[Index] == Record)
            return ++SeenWrites[Index];
    }
    if (SeenCount < sizeof(SeenRecords) / sizeof(SeenRecords[0]))
    {
        SeenRecords[SeenCount] = Record;
        SeenWrites[SeenCount] = 1;
        ++SeenCount;
        return 1;
    }
    return 0;
}

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "%s (target record writes: %u)\n", Message, RecordWrites);
        std::exit(1);
    }
}

extern "C" NTFS_WRITE_VOLUME_ROUTINE __real_NtfsWriteVolumeContext;
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position,
                                                  ULONG Length, PUCHAR Data)
{
    if ((Inject || CountOnly) && Length >= sizeof(FileRecordHeader) && !std::memcmp(Data, "FILE", 4))
    {
        FileRecordHeader Header;
        std::memcpy(&Header, Data, sizeof(Header));
        /* A write belongs to the payload file when it hits the base record or an
           extension record whose base reference points at it (low 48 bits of the
           file reference carry the record number). */
        const bool IsBase = Header.MFTRecordNumber == RecordNumber;
        const bool IsExtension = (Header.BaseFileRecord & 0xFFFFFFFFFFFFULL) == RecordNumber &&
                                 Header.MFTRecordNumber != RecordNumber;
        if (IsBase || IsExtension)
        {
            const unsigned Ordinal = NoteRecordWrite(Header.MFTRecordNumber);
            if (CountOnly)
                return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
            if (TargetRecord < 0 || (long)Header.MFTRecordNumber == TargetRecord)
            {
                ++RecordWrites;
                if (Ordinal == 1)
                {
                    // The backend writes the record, then reports a completion error.
                    Check(NT_SUCCESS(__real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data)),
                          "write before ambiguous completion");
                    return STATUS_INVALID_DEVICE_STATE;
                }
                if (FailRecovery)
                    return STATUS_ACCESS_DENIED;
            }
        }
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static PNtfsVolume Open(PNtfsFileRecord *File, const char *Image)
{
    ULONG Sector;
    PNtfsVolume Volume;
    WCHAR Path[] = L"\\payload";
    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image, &Sector)), "open image");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount image");
    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, File)), "open file");
    return Volume;
}

static void Close(PNtfsVolume Volume, PNtfsFileRecord File)
{
    NtfsFileRecordDestroy(File);
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static LONGLONG FreeClusters(PNtfsVolume Volume)
{
    LARGE_INTEGER Count;
    Check(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Count)), "read allocation bitmap");
    return Count.QuadPart;
}

static void CheckAllocatedExtents(PNtfsVolume Volume, PNtfsFileRecord File)
{
    UCHAR Bitmap[1024];
    ULONG BitmapLength = sizeof(Bitmap);
    ULONGLONG Start, Size;
    Check(NT_SUCCESS(NtfsVolumeReadBitmap(Volume, 0, &Start, &Size, Bitmap, &BitmapLength)) && Start == 0,
          "read complete fixture allocation bitmap");
    NtfsRetrievalExtent Extents[1024];
    ULONG Count = sizeof(Extents) / sizeof(Extents[0]);
    ULONGLONG Vcn;
    Check(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(File, TypeData, nullptr, 0, &Vcn, Extents, &Count)),
          "get reopened retrieval pointers");
    for (ULONG Index = 0; Index < Count; ++Index)
    {
        const NtfsRetrievalExtent &Extent = Extents[Index];
        if (Extent.Lcn >= 0)
        {
            for (ULONGLONG Offset = 0; Offset < Extent.NextVcn - Vcn; ++Offset)
            {
                const ULONGLONG Lcn = Extent.Lcn + Offset;
                Check(Lcn < Size && Lcn / 8 < BitmapLength && (Bitmap[Lcn / 8] & (1 << (Lcn % 8))),
                      "a referenced cluster is marked free");
            }
        }
        Vcn = Extent.NextVcn;
    }
}

static NtfsDirectoryEntry PayloadIndexEntry(PNtfsVolume Volume)
{
    WCHAR RootPath[] = L"\\";
    PNtfsFileRecord Root;
    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)),
          "open root directory");
    PNtfsDirectory Directory = NtfsDirectoryCreate(Volume);
    Check(Directory && NT_SUCCESS(NtfsDirectoryLoadDirectory(Directory, Root)), "open directory index");
    NtfsDirectoryEntry Entry;
    BOOLEAN Restart = TRUE;
    do
    {
        Check(NT_SUCCESS(NtfsDirectoryReadNext(Directory, Restart, &Entry)), "look up payload in directory index");
        Restart = FALSE;
    } while (Entry.NameLength != 7 || std::memcmp(Entry.Name, L"payload", 7 * sizeof(WCHAR)));
    NtfsDirectoryDestroy(Directory);
    NtfsFileRecordDestroy(Root);
    return Entry;
}

static unsigned WritesToRecord(ULONG Record)
{
    for (unsigned Index = 0; Index < SeenCount; ++Index)
        if (SeenRecords[Index] == Record)
            return SeenWrites[Index];
    return 0;
}

int main(int argc, char **argv)
{
    Check(argc >= 4, "expected an image, recovery mode and operation");
    const bool Rewrite = !std::strcmp(argv[3], "rewrite");
    CountOnly = !std::strcmp(argv[2], "count");
    FailRecovery = !std::strcmp(argv[2], "uncertain");
    if (argc >= 5)
        TargetRecord = std::strtol(argv[4], nullptr, 10);
    PNtfsFileRecord File;
    PNtfsVolume Volume = Open(&File, argv[1]);
    BOOLEAN OriginallyCompressed;
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &OriginallyCompressed)), "initial compression flag");
    const LONGLONG Before = FreeClusters(Volume);
    const NtfsDirectoryEntry Initial = PayloadIndexEntry(Volume);
    RecordNumber = NtfsFileRecordGetHeader(File)->MFTRecordNumber;
    Inject = !CountOnly;
    NTSTATUS Status;
    if (Rewrite)
    {
        Check(OriginallyCompressed, "rewrite requires a compressed fixture");
        std::vector<UCHAR> Block(128 * 1024, 'y');
        ULONG Length = Block.size();
        LARGE_INTEGER Offset = {};
        Status = NtfsFileRecordWriteFileData(File, TypeData, nullptr, Block.data(), &Length, &Offset);
    }
    else
    {
        Status = NtfsFileRecordSetCompression(File, nullptr, !OriginallyCompressed);
    }
    Inject = false;
    Close(Volume, File);

    if (CountOnly)
    {
        for (unsigned Index = 0; Index < SeenCount; ++Index)
            std::printf("record %lu writes %u\n", (unsigned long)SeenRecords[Index], SeenWrites[Index]);
        std::printf("total-records %u\n", SeenCount);
        return 0;
    }

    Volume = Open(&File, argv[1]);
    BOOLEAN Compressed;
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &Compressed)), "read compression flag");
    PAttribute Attr = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(Attr && Attr->IsNonResident, "read file allocation");
    CheckAllocatedExtents(Volume, File);
    if (FailRecovery)
    {
        Check(Compressed == (Rewrite || !OriginallyCompressed), "failed recovery leaves the published mapping");
        LONGLONG Size = Compressed ? Attr->NonResident.CompressedDataSize : Attr->NonResident.AllocatedSize;
        Check(Size > 0 && !(Size % 4096) && FreeClusters(Volume) == Before - Size / 4096,
              "keep every newly referenced cluster allocated");
        Check(Status == STATUS_ACCESS_DENIED, "report recovery failure");
    }
    else
    {
        Check(Compressed == OriginallyCompressed, "restore the original mapping after an ambiguous completion");
        const NtfsDirectoryEntry Final = PayloadIndexEntry(Volume);
        Check(Final.FileAttributes == Initial.FileAttributes && Final.EndOfFile == Initial.EndOfFile &&
              Final.AllocationSize == Initial.AllocationSize, "restore parent index flags and sizes");
        Check(FreeClusters(Volume) == Before, "release unused compression allocation");
        Check(Status == STATUS_INVALID_DEVICE_STATE, "report original failure");
    }
    if (TargetRecord >= 0)
        Check(WritesToRecord((ULONG)TargetRecord) >= 2, "attempt durable recovery at the target record");
    else
        Check(RecordWrites == 2, "attempt durable recovery");
    Close(Volume, File);
    return 0;
}
