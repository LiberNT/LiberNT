/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Persistent change journal storage on a host-formatted volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>

#include <ntfs_linux.h>
#include <ntfsformat.h>
#include <ntfslib_new_internal.h>

#define USN_TEST_CREATE 0x00000100u
#define USN_TEST_CLOSE 0x80000000u
#define USN_TEST_WRITE 0x00000002u
#define USN_TEST_MAX_READS 16
#define USN_TEST_RECORD_MAX 4096

namespace
{

struct FormatContext
{
    int Fd;
};

struct ReadSink
{
    ULONG Count;
    ULONG StoreCount;
    UINT64 FirstUsn;
    UINT64 LastUsn;
    ULONG Lengths[USN_TEST_MAX_READS];
    UINT64 Usns[USN_TEST_MAX_READS];
    UCHAR Records[USN_TEST_MAX_READS][USN_TEST_RECORD_MAX];
};

PNtfsVolume Volume;
char ImagePath[64];

void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "usn_journal: %s\n", Message);
        std::exit(1);
    }
}

NTSTATUS
FormatWrite(void* Context, ULONGLONG Offset, ULONG Length, const void* Buffer)
{
    FormatContext* Io = static_cast<FormatContext*>(Context);
    const UCHAR* Bytes = static_cast<const UCHAR*>(Buffer);
    ULONG Done = 0;

    while (Done < Length)
    {
        ssize_t Written = pwrite(Io->Fd, Bytes + Done, Length - Done,
                                 static_cast<off_t>(Offset + Done));
        if (Written <= 0)
            return STATUS_INVALID_DEVICE_STATE;
        Done += static_cast<ULONG>(Written);
    }
    return STATUS_SUCCESS;
}

void*
FormatAllocate(void*, ULONG Length)
{
    return std::malloc(Length);
}

void
FormatFree(void*, void* Buffer)
{
    std::free(Buffer);
}

ULONGLONG
CurrentNtTime(void)
{
    return (static_cast<ULONGLONG>(std::time(nullptr)) + 11644473600ULL) * 10000000ULL;
}

void
FormatVolume(const char* Path)
{
    const ULONG SectorBytes = 512;
    const ULONGLONG TotalSectors = 65536;
    NtfsFormatParameters Parameters;
    FormatContext Io;
    WCHAR Label[] = L"USNTEST";
    NTSTATUS Status;

    int Fd = mkstemp(ImagePath);
    Check(Fd >= 0, "mkstemp");
    Check(ftruncate(Fd, static_cast<off_t>(TotalSectors * SectorBytes)) == 0, "ftruncate");
    std::memset(&Parameters, 0, sizeof(Parameters));
    Parameters.TotalSectors = TotalSectors;
    Parameters.BytesPerSector = SectorBytes;
    Parameters.SectorsPerCluster = 8;
    Parameters.MediaDescriptor = 0xF8;
    Parameters.VolumeLabel = Label;
    Parameters.CurrentTime = CurrentNtTime();
    Parameters.QuickFormat = TRUE;
    Parameters.IoContext = &Io;
    Parameters.Write = FormatWrite;
    Parameters.Allocate = FormatAllocate;
    Parameters.Free = FormatFree;
    Io.Fd = Fd;
    Status = NtfsVolumeFormat(&Parameters);
    Check(NT_SUCCESS(Status), "format");
    Check(fsync(Fd) == 0, "fsync format");
    close(Fd);
    (void)Path;
}

void
MountWritable()
{
    ULONG Sector = 0;

    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(ImagePath, &Sector)), "open writable image");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount writable");
}

void
MountReadOnly()
{
    ULONG Sector = 0;

    Check(NT_SUCCESS(NtfsDiskInitializeLinux(ImagePath, &Sector)), "open read-only image");
    NtfsSetReadOnlyMode(TRUE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount read-only");
}

void
Unmount()
{
    if (Volume)
        NtfsVolumeDestroy(Volume);
    Volume = NULL;
    NtfsDiskCloseLinux();
}

ULONG
BuildRecord(UCHAR* Record,
            ULONG Length,
            const WCHAR* Name,
            ULONG NameLength,
            UINT64 FileReference,
            UINT64 ParentReference,
            ULONG Reason)
{
    UsnJrnlEntry* Entry = reinterpret_cast<UsnJrnlEntry*>(Record);
    ULONG NameBytes = NameLength * sizeof(WCHAR);
    ULONG Aligned = (60 + NameBytes + 7) & ~7UL;

    Check(Aligned == Length, "record length shape");
    Check(Length <= USN_TEST_RECORD_MAX, "record fits buffer");
    std::memset(Record, 0, Length);
    Entry->EntrySize = Length;
    Entry->MajorVersion = 2;
    Entry->MinorVersion = 0;
    Entry->MFTReference = FileReference;
    Entry->ParentMFTReference = ParentReference;
    Entry->Timestamp = 123456789ULL;
    Entry->Reason = Reason;
    Entry->SourceInfo = 0;
    Entry->SecurityID = 0;
    Entry->FileAttributes = 0x20;
    Entry->FileNameSize = static_cast<USHORT>(NameBytes);
    Entry->FileNameOffset = 60;
    std::memcpy(Record + 60, Name, NameBytes);
    return Length;
}

NTSTATUS
CollectRecord(void* Context, const UCHAR* Record, ULONG RecordLength, UINT64 Usn)
{
    ReadSink* Sink = static_cast<ReadSink*>(Context);

    if (Sink->Count == 0)
        Sink->FirstUsn = Usn;
    Sink->LastUsn = Usn;
    if (Sink->StoreCount < USN_TEST_MAX_READS)
    {
        ULONG Slot = Sink->StoreCount;

        Sink->Lengths[Slot] = RecordLength;
        Sink->Usns[Slot] = Usn;
        std::memcpy(Sink->Records[Slot], Record, RecordLength);
        Sink->StoreCount++;
    }
    Sink->Count++;
    return STATUS_SUCCESS;
}

void
ReadAll(ReadSink* Sink, UINT64 StartUsn, UINT64* NextUsn)
{
    NTSTATUS Status;

    std::memset(Sink, 0, sizeof(*Sink));
    Status = NtfsVolumeUsnJournalRead(Volume, StartUsn, CollectRecord, Sink, NextUsn);
    Check(NT_SUCCESS(Status), "read journal");
}

PNtfsFileRecord
OpenFileRecord(const WCHAR* Path)
{
    PNtfsFileRecord File = NULL;
    PWCHAR Mutable = const_cast<PWCHAR>(Path);

    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Mutable, &File)),
          "lookup file");
    return File;
}

void
ReadMaxRaw(PNtfsFileRecord Journal, UCHAR* Value)
{
    WCHAR MaxName[] = L"$Max";
    ULONG Length = 32;

    std::memset(Value, 0, 32);
    Check(NT_SUCCESS(NtfsFileRecordCopyData(Journal, TypeData, MaxName, Value, &Length, 0)), "read $Max");
    Check(Length == 0, "$Max is 32 bytes");
}

void
CheckExtendHasUsnJrnl(bool Expected, UINT32 ExpectedAttributes)
{
    PNtfsFileRecord Extend = OpenFileRecord(L"\\$Extend");
    PNtfsDirectory Directory = NtfsDirectoryCreate(Volume);
    NtfsDirectoryEntry Entry;
    BOOLEAN Restart = TRUE;
    bool Found = false;
    UINT32 Attributes = 0;
    NTSTATUS Status;

    Check(Directory != NULL, "create directory reader");
    Check(NT_SUCCESS(NtfsDirectoryLoadDirectory(Directory, Extend)), "load $Extend");
    for (;;)
    {
        Status = NtfsDirectoryReadNext(Directory, Restart, &Entry);
        if (Status == STATUS_NO_MORE_FILES)
            break;
        Check(NT_SUCCESS(Status), "enumerate $Extend");
        Restart = FALSE;
        if (Entry.NameLength == 8 &&
            RtlCompareMemory(Entry.Name, L"$UsnJrnl", 16) == 16)
        {
            Found = true;
            Attributes = Entry.FileAttributes;
            break;
        }
    }
    NtfsDirectoryDestroy(Directory);
    NtfsFileRecordDestroy(Extend);
    if (Expected)
    {
        Check(Found, "$Extend lists $UsnJrnl");
        Check(Attributes == ExpectedAttributes, "$UsnJrnl index attributes");
    }
    else
    {
        Check(!Found, "$Extend no longer lists $UsnJrnl");
    }
}

PNtfsFileRecord
OpenJournalRecord(void)
{
    PNtfsFileRecord Journal = NULL;
    WCHAR Path[] = L"\\$Extend\\$UsnJrnl";

    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &Journal)),
          "open $UsnJrnl");
    return Journal;
}

bool
ContainsWide(const UCHAR* Data, ULONG Length, const WCHAR* Needle, size_t Chars)
{
    size_t Bytes = Chars * sizeof(WCHAR);

    if (!Data || !Needle || Bytes > Length)
        return false;
    for (ULONG Offset = 0; Offset + Bytes <= Length; Offset++)
    {
        if (std::memcmp(Data + Offset, Needle, Bytes) == 0)
            return true;
    }
    return false;
}

void
CheckJournalFileLayout(UINT64 ExpectedMax, UINT64 ExpectedDelta, UINT64 ExpectedJournalId)
{
    PNtfsFileRecord Journal = OpenJournalRecord();
    PFileRecordHeader Header = NtfsFileRecordGetHeader(Journal);
    WCHAR JName[] = L"$J";
    PAttribute JAttribute;
    UCHAR MaxRaw[32];
    UINT64 MaxSize, Delta, JournalId, LowestValid;
    UCHAR Standard[72];
    PStandardInformationEx StandardInfo = reinterpret_cast<PStandardInformationEx>(Standard);
    PAttribute StandardAttribute;
    PAttribute NameAttribute;

    Check(Header->Flags == (FR_IN_USE | FR_IS_EXTENSION), "$UsnJrnl record flags");
    Check(Header->BaseFileRecord == 0, "$UsnJrnl base record");
    Check(NtfsFileRecordGetAttribute(Journal, TypeData, NULL) == NULL, "$UsnJrnl has no unnamed data");
    StandardAttribute = NtfsFileRecordGetAttribute(Journal, TypeStandardInformation, NULL);
    Check(StandardAttribute && !StandardAttribute->IsNonResident &&
              StandardAttribute->Resident.DataLength >= sizeof(Standard),
          "$UsnJrnl standard information");
    if (StandardAttribute && !StandardAttribute->IsNonResident &&
        StandardAttribute->Resident.DataLength >= sizeof(Standard))
    {
        std::memcpy(Standard, GetResidentDataPointer(StandardAttribute), sizeof(Standard));
        Check(StandardInfo->FilePermissions == (FILE_PERM_HIDDEN | FILE_PERM_SYSTEM | FILE_PERM_SPARSE),
              "$UsnJrnl file attributes");
        Check(StandardInfo->UpdateSequenceNumber == 0, "$UsnJrnl own USN stays zero");
    }
    NameAttribute = NtfsFileRecordGetAttribute(Journal, TypeFileName, NULL);
    Check(NameAttribute && !NameAttribute->IsNonResident &&
              NameAttribute->Resident.DataLength >= FIELD_OFFSET(FileNameEx, Name),
          "$UsnJrnl file name attribute");
    if (NameAttribute && !NameAttribute->IsNonResident &&
        NameAttribute->Resident.DataLength >= FIELD_OFFSET(FileNameEx, Name))
    {
        PFileNameEx NameInfo = reinterpret_cast<PFileNameEx>(GetResidentDataPointer(NameAttribute));

        Check(NameInfo->Flags == (FILE_PERM_HIDDEN | FILE_PERM_SYSTEM),
              "$UsnJrnl file name flags exclude sparse");
    }
    JAttribute = NtfsFileRecordGetAttribute(Journal, TypeData, JName);
    Check(JAttribute && JAttribute->IsNonResident, "$J is nonresident");
    Check(JAttribute->Flags == ATTR_SPARSE, "$J is sparse");
    ReadMaxRaw(Journal, MaxRaw);
    std::memcpy(&MaxSize, MaxRaw + 0, 8);
    std::memcpy(&Delta, MaxRaw + 8, 8);
    std::memcpy(&JournalId, MaxRaw + 16, 8);
    std::memcpy(&LowestValid, MaxRaw + 24, 8);
    Check(MaxSize == ExpectedMax, "$Max MaximumSize");
    Check(Delta == ExpectedDelta, "$Max AllocationDelta");
    Check(JournalId == ExpectedJournalId, "$Max JournalId");
    Check(LowestValid == 0, "$Max LowestValidUsn");
    NtfsFileRecordDestroy(Journal);
}

void
CheckJournalEmpty(UINT64 ExpectedMax, UINT64 ExpectedDelta, UINT64 ExpectedJournalId)
{
    PNtfsFileRecord Journal = OpenJournalRecord();
    WCHAR JName[] = L"$J";
    PAttribute JAttribute = NtfsFileRecordGetAttribute(Journal, TypeData, JName);

    Check(JAttribute && JAttribute->IsNonResident && JAttribute->Flags == ATTR_SPARSE, "$J sparse stream");
    Check(JAttribute->NonResident.AllocatedSize == 0, "$J allocation empty");
    Check(JAttribute->NonResident.DataSize == 0, "$J data empty");
    Check(JAttribute->NonResident.InitalizedDataSize == 0, "$J initialized empty");
    Check(JAttribute->NonResident.LastVCN == ~(ULONGLONG)0, "$J empty last VCN");
    NtfsFileRecordDestroy(Journal);
    CheckJournalFileLayout(ExpectedMax, ExpectedDelta, ExpectedJournalId);
}

void
TestCreateAndAppend(void)
{
    NtfsUsnJournalInformation Info;
    NtfsUsnJournalInformation After;
    UINT64 Before = 0, AfterTime = 0;
    UINT64 FileReference;
    UINT64 RootReference;
    PNtfsFileRecord Root;
    PNtfsFileRecord File = NULL;
    UCHAR Record[USN_TEST_RECORD_MAX];
    UINT64 Usn = 0;
    UINT64 FileUsn = 999;
    UCHAR Raw[512];
    ULONG ReadLength;
    PNtfsFileRecord Journal;
    WCHAR JName[] = L"$J";
    PAttribute JAttribute;
    NTSTATUS Status;

    Check(NtfsVolumeUsnJournalLoad(Volume, &Info) == STATUS_JOURNAL_NOT_ACTIVE, "fresh volume has no journal");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0) == STATUS_JOURNAL_NOT_ACTIVE,
          "validate start without a journal");
    {
        ReadSink Sink;
        UINT64 Next = 0;
        std::memset(&Sink, 0, sizeof(Sink));
        Check(NtfsVolumeUsnJournalRead(Volume, 0, CollectRecord, &Sink, &Next) == STATUS_JOURNAL_NOT_ACTIVE,
              "read without a journal");
    }

    Check(NT_SUCCESS(NtfsQuerySystemTime(&Before)), "query time");
    Status = NtfsVolumeUsnJournalCreate(Volume, 0, 0, &Info);
    Check(NT_SUCCESS(Status), "create journal");
    Check(NT_SUCCESS(NtfsQuerySystemTime(&AfterTime)), "query time after");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 0 && Info.LowestValidUsn == 0, "new journal starts at zero");
    Check(Info.MaximumSize == 1024ULL * 1024, "small-volume maximum size");
    Check(Info.AllocationDelta == 256ULL * 1024, "small-volume allocation delta");
    Check(Info.MaxUsn == 0x7FFFFFFFFFFF0000ULL, "MaxUsn");
    Check(Info.JournalId >= Before && Info.JournalId <= AfterTime, "journal id from current time");
    CheckExtendHasUsnJrnl(true, FILE_PERM_HIDDEN | FILE_PERM_SYSTEM | FILE_PERM_SPARSE);
    CheckJournalEmpty(Info.MaximumSize, Info.AllocationDelta, Info.JournalId);

    Root = OpenFileRecord(L"\\");
    RootReference = NtfsFileRecordGetReference(Root);
    NtfsFileRecordDestroy(Root);
    {
        WCHAR FilePath[] = L"\\a.txt";
        Check(NT_SUCCESS(NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(Volume), FilePath, 6, FALSE, 0, &File)),
              "create a.txt");
    }
    FileReference = NtfsFileRecordGetReference(File);
    Check(FileReference != 0, "file reference");

    BuildRecord(Record, 72, L"a.txt", 5, FileReference, RootReference, USN_TEST_CREATE);
    Status = NtfsVolumeUsnJournalAppend(Volume, File, FileReference, Record, 72, &Usn, &After);
    Check(NT_SUCCESS(Status), "append first record");
    Check(Usn == 0, "first record at USN zero");
    Check(reinterpret_cast<UsnJrnlEntry*>(Record)->EntryOffset == 0, "record Usn field set");
    Check(After.NextUsn == 72 && After.FirstUsn == 0, "journal advanced to 72");
    Check(After.JournalId == Info.JournalId, "append keeps journal id");
    Check(NT_SUCCESS(NtfsFileRecordGetUsn(File, &FileUsn)) && FileUsn == 0,
          "non-close append leaves file USN zero");
    Journal = OpenJournalRecord();
    JAttribute = NtfsFileRecordGetAttribute(Journal, TypeData, JName);
    Check(JAttribute && JAttribute->NonResident.DataSize == 72, "$J data size after first record");
    Check(JAttribute->NonResident.InitalizedDataSize == 72, "$J initialized size after first record");
    Check(JAttribute->NonResident.AllocatedSize == 256ULL * 1024,
          "$J first allocation matches allocation delta");
    Check(JAttribute->NonResident.LastVCN == 63, "$J covers 64 clusters");
    Check(JAttribute->NonResident.CompressedDataSize == 256ULL * 1024, "$J physical allocation size");
    NtfsFileRecordDestroy(Journal);
    CheckJournalFileLayout(Info.MaximumSize, Info.AllocationDelta, Info.JournalId);

    BuildRecord(Record, 72, L"a.txt", 5, FileReference, RootReference, USN_TEST_CREATE | USN_TEST_CLOSE);
    Status = NtfsVolumeUsnJournalAppend(Volume, File, FileReference, Record, 72, &Usn, &After);
    Check(NT_SUCCESS(Status), "append second record");
    Check(Usn == 72, "second record at USN 72");
    Check(After.NextUsn == 144, "journal advanced to 144");
    Check(NT_SUCCESS(NtfsFileRecordGetUsn(File, &FileUsn)) && FileUsn == 72,
          "file USN updated to 72");
    Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 72,
          "read file USN by reference");
    NtfsFileRecordDestroy(File);

    Journal = OpenJournalRecord();
    ReadLength = 144;
    std::memset(Raw, 0, sizeof(Raw));
    Check(NT_SUCCESS(NtfsFileRecordCopyData(Journal, TypeData, JName, Raw, &ReadLength, 0)),
          "read $J records");
    Check(ReadLength == 0, "$J read length");
    Check(reinterpret_cast<UsnJrnlEntry*>(Raw)->EntryOffset == 0 &&
              reinterpret_cast<UsnJrnlEntry*>(Raw)->Reason == USN_TEST_CREATE,
          "first record bytes");
    Check(reinterpret_cast<UsnJrnlEntry*>(Raw + 72)->EntryOffset == 72 &&
              reinterpret_cast<UsnJrnlEntry*>(Raw + 72)->Reason ==
                  (USN_TEST_CREATE | USN_TEST_CLOSE),
          "second record bytes");
    NtfsFileRecordDestroy(Journal);

    {
        NtfsUsnJournalInformation Reconfigured;

        Status = NtfsVolumeUsnJournalCreate(Volume, 4 * 1024 * 1024, 1024 * 1024,
                                            &Reconfigured);
        Check(NT_SUCCESS(Status), "reconfigure active journal");
        Check(Reconfigured.JournalId == Info.JournalId, "reconfigure keeps journal id");
        Check(Reconfigured.FirstUsn == 0 && Reconfigured.NextUsn == 144,
              "reconfigure keeps journal position");
        Check(Reconfigured.MaximumSize == 1024ULL * 1024 &&
                  Reconfigured.AllocationDelta == 256ULL * 1024,
              "small volume keeps its journal sizes");
        CheckJournalFileLayout(Reconfigured.MaximumSize,
                               Reconfigured.AllocationDelta,
                               Reconfigured.JournalId);
    }

    Unmount();
    MountWritable();
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load after remount");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 144 && Info.LowestValidUsn == 0, "remount journal state");
    Check(Info.MaximumSize == 1024ULL * 1024 && Info.AllocationDelta == 256ULL * 1024, "remount sizes");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0) == STATUS_SUCCESS, "validate start zero");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 72) == STATUS_SUCCESS, "validate record start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 144) == STATUS_SUCCESS, "validate end start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 104) == STATUS_INVALID_PARAMETER,
          "validate inside record");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 8) == STATUS_INVALID_PARAMETER,
          "validate inside aligned record");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 1) == STATUS_INVALID_PARAMETER,
          "validate unaligned start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0x8000000000000000ULL) ==
              STATUS_INVALID_PARAMETER,
          "validate high-bit start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0xFFFFFFFFFFFFFFFFULL) ==
              STATUS_INVALID_PARAMETER,
          "validate all-ones start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0x7FFFFFFFFFFFFFFFULL) == STATUS_SUCCESS,
          "validate max signed start past end");
    {
        ReadSink Sink;
        UINT64 Next = 0;

        Check(NtfsVolumeUsnJournalRead(Volume, 0x8000000000000000ULL, CollectRecord, &Sink, &Next) ==
                  STATUS_INVALID_PARAMETER,
              "read high-bit start");
        ReadAll(&Sink, 0, &Next);
        Check(Sink.Count == 2 && Sink.Usns[0] == 0 && Sink.Usns[1] == 72, "remount records");
        Check(Sink.Lengths[0] == 72 && Sink.Lengths[1] == 72, "remount record lengths");
        Check(Next == 144, "remount read next");
        Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 72,
              "file USN persisted across remount");
    }
}

void
TestPageBoundaryAndTrim(void)
{
    NtfsUsnJournalInformation Info;
    NtfsUsnJournalInformation After;
    UCHAR Record[USN_TEST_RECORD_MAX];
    UCHAR Names[2048];
    UINT64 Usn = 0;
    UINT64 Next = 0;
    PNtfsFileRecord Journal;
    WCHAR JName[] = L"$J";
    PAttribute JAttribute;
    ReadSink Sink;
    UCHAR Raw[4096];
    ULONG Length;
    NTSTATUS Status;
    UINT64 OldNext;
    UINT64 OldFirst;
    UINT64 OldJournalId;
    UINT64 MaximumSize;
    UINT64 AllocationDelta;
    ULONG Index;

    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load before page test");
    OldNext = Info.NextUsn;
    OldJournalId = Info.JournalId;
    MaximumSize = Info.MaximumSize;
    AllocationDelta = Info.AllocationDelta;

    for (Index = 0; Index < 2048; Index++)
        Names[Index] = (UCHAR)(0x40 + (Index % 60));
    (void)Names;

    {
        WCHAR Name[2048];
        for (Index = 0; Index < 482; Index++)
            Name[Index] = static_cast<WCHAR>(L'a' + (Index % 26));
        BuildRecord(Record, 1024, Name, 482, 0x1000000000099ULL, 0x5000000000005ULL, USN_TEST_WRITE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 1024, &Usn, &After);
        Check(NT_SUCCESS(Status), "append 1024-byte record");
        Check(Usn == OldNext && After.NextUsn == OldNext + 1024, "1024-byte record placement");

        for (Index = 0; Index < 1970; Index++)
            Name[Index] = static_cast<WCHAR>(L'A' + (Index % 26));
        BuildRecord(Record, 4000, Name, 1970, 0x100000000009aULL, 0x5000000000005ULL, USN_TEST_WRITE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 4000, &Usn, &After);
        Check(NT_SUCCESS(Status), "append 4000-byte record across page");
        Check(Usn == 4096, "record moved to next page boundary");
        Check(After.NextUsn == 8096, "next USN after 4000-byte record");
        Check(reinterpret_cast<UsnJrnlEntry*>(Record)->EntryOffset == 4096, "record USN field patched");
    }

    Journal = OpenJournalRecord();
    JAttribute = NtfsFileRecordGetAttribute(Journal, TypeData, JName);
    Check(JAttribute && JAttribute->NonResident.DataSize == 8096, "$J data size covers page gap");
    Check(JAttribute->NonResident.InitalizedDataSize == 8096, "$J initialized size covers page gap");
    Length = 4096 - (OldNext + 1024);
    std::memset(Raw, 0xCC, sizeof(Raw));
    Check(NT_SUCCESS(NtfsFileRecordCopyData(Journal, TypeData, JName, Raw, &Length, OldNext + 1024)),
          "read page gap");
    for (Index = 0; Index < 4096 - (OldNext + 1024); Index++)
        Check(Raw[Index] == 0, "page gap is zero");
    NtfsFileRecordDestroy(Journal);
    ReadAll(&Sink, 0, &Next);
    Check(Sink.Count == 4, "four records after page-gap append");
    Check(Sink.Usns[2] == OldNext && Sink.Usns[3] == 4096, "page-gap records");
    Check(Sink.Lengths[2] == 1024 && Sink.Lengths[3] == 4000, "page-gap record lengths");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 4096) == STATUS_SUCCESS, "validate page boundary start");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, OldNext + 1024) == STATUS_SUCCESS,
          "validate record end at page gap start");
    std::memset(&Sink, 0, sizeof(Sink));
    Check(NT_SUCCESS(NtfsVolumeUsnJournalRead(Volume, OldNext + 1024, CollectRecord, &Sink, &Next)) &&
              Sink.Count > 0 && Sink.FirstUsn == 4096,
          "read from page gap start starts at next page");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, OldNext + 1032) == STATUS_INVALID_PARAMETER,
          "reject aligned position inside page gap");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 4000) == STATUS_INVALID_PARAMETER,
          "reject trailing page gap position");

    OldNext = After.NextUsn;
    for (Index = 0; Index < 400; Index++)
    {
        WCHAR Name[2048];
        for (ULONG Ch = 0; Ch < 1970; Ch++)
            Name[Ch] = static_cast<WCHAR>(L'a' + (Ch % 26));
        BuildRecord(Record, 4000, Name, 1970, 0x100000000009bULL, 0x5000000000005ULL, USN_TEST_WRITE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 4000, &Usn, &After);
        Check(NT_SUCCESS(Status), "bulk append");
        if (After.FirstUsn != 0)
            break;
    }
    Check(After.FirstUsn > 0, "append bulk triggered trim");
    Check(After.NextUsn - After.FirstUsn < MaximumSize + AllocationDelta,
          "trimmed journal retained range around maximum size");
    Check((After.FirstUsn % AllocationDelta) == 0, "FirstUsn follows allocation delta");
    Check(After.LowestValidUsn == 0, "LowestValidUsn stays zero");
    Check(After.JournalId == OldJournalId, "trim keeps journal id");

    Journal = OpenJournalRecord();
    JAttribute = NtfsFileRecordGetAttribute(Journal, TypeData, JName);
    Check(JAttribute && JAttribute->NonResident.DataSize == After.NextUsn, "$J data size matches NextUsn");
    Check(JAttribute && JAttribute->NonResident.AllocatedSize >= After.NextUsn, "$J allocation covers data");
    Length = 4096;
    std::memset(Raw, 0xCC, sizeof(Raw));
    Check(NT_SUCCESS(NtfsFileRecordCopyData(Journal, TypeData, JName, Raw, &Length, 0)),
          "read trimmed $J prefix");
    for (Index = 0; Index < 4096; Index++)
        Check(Raw[Index] == 0, "trimmed $J prefix is zero");
    Length = 32;
    Check(NT_SUCCESS(NtfsFileRecordCopyData(Journal, TypeData, JName, Raw, &Length,
                                            After.FirstUsn)),
          "read first trimmed record header");
    Check(reinterpret_cast<UsnJrnlEntry*>(Raw)->EntryOffset == After.FirstUsn,
          "trimmed prefix ends at a record");
    NtfsFileRecordDestroy(Journal);
    CheckJournalFileLayout(MaximumSize, AllocationDelta, OldJournalId);

    ReadAll(&Sink, 0, &Next);
    Check(Sink.Count > 0, "read retained records after trim");
    Check(Sink.FirstUsn == After.FirstUsn, "trimmed first record");
    Check(Next == After.NextUsn, "trimmed read next");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, After.FirstUsn) == STATUS_SUCCESS,
          "validate trimmed first USN");
    if (After.FirstUsn >= 8)
    {
        Check(NtfsVolumeUsnJournalValidateStart(Volume, After.FirstUsn - 8) ==
                  STATUS_JOURNAL_ENTRY_DELETED,
              "start before FirstUsn is deleted");
        Check(NtfsVolumeUsnJournalRead(Volume, After.FirstUsn - 8, CollectRecord, &Sink, &Next) ==
                  STATUS_JOURNAL_ENTRY_DELETED,
              "read before FirstUsn is deleted");
    }
    Check(NT_SUCCESS(NtfsVolumeUsnJournalTrim(Volume, &Info)), "explicit trim");
    Check(Info.FirstUsn == After.FirstUsn && Info.NextUsn == After.NextUsn, "trim is idempotent");

    OldFirst = After.FirstUsn;
    OldNext = After.NextUsn;
    Unmount();
    MountWritable();
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load trimmed journal");
    Check(Info.FirstUsn == OldFirst && Info.NextUsn == OldNext, "trim persisted across remount");
    Check(Info.LowestValidUsn == 0, "remount LowestValidUsn");
    ReadAll(&Sink, 0, &Next);
    Check(Sink.Count > 0 && Sink.FirstUsn == OldFirst, "remount trimmed records");
}

void
TestDeleteAndRecreate(void)
{
    NtfsUsnJournalInformation Info;
    NtfsUsnJournalInformation Again;
    UINT64 FileReference;
    UINT64 FileUsn = 999;
    UINT64 OldJournalId;
    ULONG OldJournalNumber = 0, ImageLength;
    USHORT OldJournalSequence = 0, ExpectedSequence = 0;
    PUCHAR Image = NULL;
    PNtfsFileRecord File = NULL;
    UCHAR Record[USN_TEST_RECORD_MAX];
    UINT64 Usn = 0;
    PNtfsFileRecord Journal;
    PVolume InternalVolume = reinterpret_cast<PVolume>(Volume);
    NTSTATUS Status;

    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load before delete");
    OldJournalId = Info.JournalId;
    {
        WCHAR FilePath[] = L"\\b.txt";
        Check(NT_SUCCESS(NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(Volume), FilePath, 6, FALSE, 0, &File)),
              "create b.txt");
    }
    FileReference = NtfsFileRecordGetReference(File);
    BuildRecord(Record, 72, L"b.txt", 5, FileReference, 0x5000000000005ULL, USN_TEST_CREATE);
    Status = NtfsVolumeUsnJournalAppend(Volume, File, FileReference, Record, 72, &Usn, &Info);
    Check(NT_SUCCESS(Status), "append b.txt record");
    Check(Usn > 0, "b.txt record has a nonzero USN");
    Check(NT_SUCCESS(NtfsFileRecordGetUsn(File, &FileUsn)) && FileUsn == 0,
          "non-close append with file keeps b.txt USN zero");
    NtfsFileRecordDestroy(File);
    Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 0,
          "read b.txt USN by reference stays zero");
    {
        UINT64 CloseUsn = 0;
        UINT64 NonCloseUsn = 0;
        UINT64 MissingReference = 0x0001000000009999ULL;

        BuildRecord(Record, 72, L"b.txt", 5, FileReference, 0x5000000000005ULL, USN_TEST_WRITE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, FileReference, Record, 72,
                                            &NonCloseUsn, &Info);
        Check(NT_SUCCESS(Status), "append by reference without close");
        Check(NonCloseUsn > Usn, "non-close by-reference record follows");
        Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 0,
              "non-close by-reference append keeps b.txt USN zero");
        BuildRecord(Record, 72, L"b.txt", 5, FileReference, 0x5000000000005ULL,
                    USN_TEST_CREATE | USN_TEST_CLOSE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, FileReference, Record, 72,
                                            &CloseUsn, &Info);
        Check(NT_SUCCESS(Status), "append by reference");
        Check(CloseUsn > NonCloseUsn, "close record follows the non-close record");
        Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) &&
                  FileUsn == CloseUsn,
              "append by reference persists file USN");
        BuildRecord(Record, 80, L"gone.txt", 8, MissingReference,
                    0x5000000000005ULL, USN_TEST_CLOSE);
        Status = NtfsVolumeUsnJournalAppend(Volume, NULL, MissingReference, Record, 80,
                                            &Usn, &Info);
        Check(NT_SUCCESS(Status), "append for a missing file");
        Check(Usn >= CloseUsn + 72 && (Usn & 7) == 0, "missing file record still appended");
        Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) &&
                  FileUsn == CloseUsn,
              "missing file append leaves other file USN");
        {
            PNtfsFileRecord MismatchFile = NULL;
            UINT64 MismatchUsn = 0;

            Status = NtfsMasterFileTableGetFileRecordByReference(NtfsVolumeGetMft(Volume),
                                                                 FileReference,
                                                                 &MismatchFile);
            Check(NT_SUCCESS(Status) && MismatchFile, "load b.txt record for mismatch");
            BuildRecord(Record, 72, L"b.txt", 5, FileReference, 0x5000000000005ULL,
                        USN_TEST_CREATE | USN_TEST_CLOSE);
            Status = NtfsVolumeUsnJournalAppend(Volume, MismatchFile, MissingReference,
                                                Record, 72, &MismatchUsn, &Info);
            Check(NT_SUCCESS(Status), "append with mismatched file reference");
            Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) &&
                      FileUsn == CloseUsn,
                  "mismatched file leaves persisted USN");
            NtfsFileRecordDestroy(MismatchFile);
        }
    }

    {
        PNtfsFileRecord Before = OpenJournalRecord();

        OldJournalNumber = NtfsFileRecordGetNumber(Before);
        OldJournalSequence = NtfsFileRecordGetHeader(Before)->SequenceNumber;
        NtfsFileRecordDestroy(Before);
        ExpectedSequence = (USHORT)(OldJournalSequence + 1);
        if (ExpectedSequence == 0)
            ExpectedSequence = 1;
        ImageLength = InternalVolume->MFT->FileRecordSize;
        Image = static_cast<PUCHAR>(std::malloc(ImageLength));
        Check(Image != NULL, "allocate raw $UsnJrnl image");
    }

    Check(NT_SUCCESS(NtfsVolumeUsnJournalDelete(Volume)), "delete journal");
    Check(NtfsVolumeUsnJournalLoad(Volume, &Info) == STATUS_JOURNAL_NOT_ACTIVE, "inactive after delete");
    Check(NtfsVolumeUsnJournalValidateStart(Volume, 0) == STATUS_JOURNAL_NOT_ACTIVE,
          "validate start after delete");
    Check(NtfsVolumeUsnJournalDelete(Volume) == STATUS_JOURNAL_NOT_ACTIVE, "second delete reports inactive");
    CheckExtendHasUsnJrnl(false, 0);
    {
        BOOLEAN InUse = TRUE;

        Check(InternalVolume->MFT &&
                  NT_SUCCESS(InternalVolume->MFT->IsFileRecordNumberInUse(OldJournalNumber, &InUse)) && !InUse,
              "$UsnJrnl record bitmap bit cleared by delete");
        if (Image)
        {
            PFileRecordHeader RawHeader;

            std::memset(Image, 0, ImageLength);
            Check(InternalVolume->MFT &&
                      NT_SUCCESS(InternalVolume->MFT->ReadFileRecordImage(OldJournalNumber, Image,
                                                                          ImageLength)),
                  "read preserved freed $UsnJrnl record");
            RawHeader = reinterpret_cast<PFileRecordHeader>(Image);
            Check(RawHeader->Flags == FR_IS_EXTENSION,
                  "$UsnJrnl freed record keeps extension flag and clears in-use");
            Check(RawHeader->SequenceNumber == ExpectedSequence,
                  "$UsnJrnl freed record sequence advanced");
            Check(RawHeader->HardLinkCount == 1, "$UsnJrnl freed record keeps one link");
            Check(ContainsWide(Image, ImageLength, L"$J", 2), "$UsnJrnl freed record keeps $J");
            Check(ContainsWide(Image, ImageLength, L"$Max", 4), "$UsnJrnl freed record keeps $Max");
            Check(ContainsWide(Image, ImageLength, L"$UsnJrnl", 8),
                  "$UsnJrnl freed record keeps its $FILE_NAME");
        }
    }
    Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 0,
          "file USN cleared by delete");
    {
        WCHAR Path[] = L"\\$Extend\\$UsnJrnl";
        PNtfsFileRecord Gone = NULL;
        Status = NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &Gone);
        Check(!NT_SUCCESS(Status) && Gone == NULL, "$UsnJrnl unlinked after delete");
    }

    Unmount();
    MountWritable();
    Check(NtfsVolumeUsnJournalLoad(Volume, &Info) == STATUS_JOURNAL_NOT_ACTIVE,
          "deleted journal stays inactive across remount");
    Check(NT_SUCCESS(NtfsVolumeReadFileUsn(Volume, FileReference, &FileUsn)) && FileUsn == 0,
          "file USN stays cleared across remount");
    Check(NT_SUCCESS(NtfsVolumeUsnJournalCreate(Volume, 0, 0, &Again)), "recreate journal");
    Check(Again.JournalId != OldJournalId, "new journal id after delete");
    Check(Again.FirstUsn == 0 && Again.NextUsn == 0 && Again.LowestValidUsn == 0, "recreated journal empty");
    CheckExtendHasUsnJrnl(true, FILE_PERM_HIDDEN | FILE_PERM_SYSTEM | FILE_PERM_SPARSE);
    CheckJournalEmpty(Again.MaximumSize, Again.AllocationDelta, Again.JournalId);
    Journal = OpenJournalRecord();
    Check(NtfsFileRecordGetNumber(Journal) == OldJournalNumber,
          "recreated $UsnJrnl reuses the preserved record number");
    Check(NtfsFileRecordGetHeader(Journal)->SequenceNumber == ExpectedSequence,
          "recreated $UsnJrnl keeps the advanced sequence");
    Check(NtfsFileRecordGetHeader(Journal)->Flags == (FR_IN_USE | FR_IS_EXTENSION),
          "recreated $UsnJrnl is in use and extension-flagged");
    Check(NtfsFileRecordGetLinkCount(Journal) == 1, "recreated $UsnJrnl has one link");
    {
        WCHAR Path[] = L"\\$Extend\\$UsnJrnl";
        PNtfsFileRecord CheckJournal = NULL;
        Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &CheckJournal)),
              "$UsnJrnl exists after recreate");
        NtfsFileRecordDestroy(CheckJournal);
    }
    NtfsFileRecordDestroy(Journal);
    std::free(Image);
}

void
TestReadOnly(void)
{
    NtfsUsnJournalInformation Info;
    UINT64 Usn = 0;
    UCHAR Record[80];
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;

    Unmount();
    MountReadOnly();
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load journal read-only");
    Check(NtfsVolumeUsnJournalCreate(Volume, 0, 0, &Info) == STATUS_MEDIA_WRITE_PROTECTED,
          "create is refused on a read-only volume");
    BuildRecord(Record, 72, L"ro.txt", 6, 0x10000000000a0ULL, 0x5000000000005ULL, USN_TEST_CREATE);
    Check(NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 72, &Usn, &Info) ==
              STATUS_MEDIA_WRITE_PROTECTED,
          "append is refused on a read-only volume");
    Check(NtfsVolumeUsnJournalDelete(Volume) == STATUS_MEDIA_WRITE_PROTECTED,
          "delete is refused on a read-only volume");
    Check(NtfsVolumeUsnJournalTrim(Volume, &Info) == STATUS_MEDIA_WRITE_PROTECTED,
          "trim is refused on a read-only volume");
    Check(NtfsVolumeUsnJournalResetFileUsns(Volume) == STATUS_MEDIA_WRITE_PROTECTED,
          "reset is refused on a read-only volume");
    Check(NtfsVolumeWriteFileUsn(Volume, 0x1000000000027ULL, 1) == STATUS_MEDIA_WRITE_PROTECTED,
          "write file USN is refused on a read-only volume");
    {
        WCHAR Path[] = L"\\b.txt";
        Status = NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File);
        if (NT_SUCCESS(Status) && File)
        {
            Check(NtfsFileRecordSetUsn(File, 1) == STATUS_MEDIA_WRITE_PROTECTED,
                  "set record USN is refused on a read-only volume");
            NtfsFileRecordDestroy(File);
        }
    }
    Unmount();
    NtfsSetReadOnlyMode(FALSE);
}

void
TestEmptyPreallocation(void)
{
    NtfsUsnJournalInformation Info;
    NtfsUsnJournalInformation After;
    UCHAR Record[80];
    UINT64 Usn = 0;
    WCHAR JName[] = L"$J";
    PNtfsFileRecord Journal;
    NTSTATUS Status;

    MountWritable();
    Check(NT_SUCCESS(NtfsVolumeUsnJournalDelete(Volume)), "delete before preallocation test");
    Check(NT_SUCCESS(NtfsVolumeUsnJournalCreate(Volume, 0, 0, &Info)), "create before preallocation test");
    Journal = OpenJournalRecord();
    Status = reinterpret_cast<PFileRecord>(Journal)->ExtendSparseAllocation(JName, 256ULL * 1024);
    Check(NT_SUCCESS(Status), "preallocate empty $J");
    NtfsFileRecordDestroy(Journal);
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load preallocated empty journal");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 0, "preallocated empty journal state");
    BuildRecord(Record, 80, L"pre.txt", 7, 0x10000000000b0ULL, 0x5000000000005ULL,
                USN_TEST_CREATE | USN_TEST_CLOSE);
    Status = NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 80, &Usn, &After);
    Check(NT_SUCCESS(Status), "append into preallocated $J");
    Check(Usn == 0 && After.NextUsn == 80, "preallocated empty journal appends at zero");
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load after preallocated append");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 80, "preallocated append state");
    Unmount();
    MountWritable();
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load preallocated append after remount");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 80, "preallocated append survives remount");
    {
        ReadSink Sink;
        UINT64 Next = 0;

        ReadAll(&Sink, 0, &Next);
        Check(Sink.Count == 1 && Sink.Usns[0] == 0, "preallocated record read");
    }
    Check(NT_SUCCESS(NtfsVolumeUsnJournalDelete(Volume)), "delete before all-sparse preallocation");
    Check(NT_SUCCESS(NtfsVolumeUsnJournalCreate(Volume, 0, 0, &Info)), "create before all-sparse preallocation");
    Journal = OpenJournalRecord();
    {
        PFileRecord JournalRecord = reinterpret_cast<PFileRecord>(Journal);
        PAttribute JAttribute = JournalRecord->GetAttribute(TypeData, JName);
        PUCHAR Runs;

        Check(JAttribute && JAttribute->IsNonResident, "all-sparse $J attribute");
        JAttribute->NonResident.AllocatedSize = 256ULL * 1024;
        JAttribute->NonResident.DataSize = 0;
        JAttribute->NonResident.InitalizedDataSize = 0;
        JAttribute->NonResident.CompressedDataSize = 0;
        JAttribute->NonResident.LastVCN = 63;
        Runs = reinterpret_cast<PUCHAR>(JAttribute) + JAttribute->NonResident.DataRunsOffset;
        Runs[0] = 0x01;
        Runs[1] = 0x40;
        Runs[2] = 0x00;
        Status = reinterpret_cast<PVolume>(Volume)->MFT->WriteFileRecordToMFT(JournalRecord);
        Check(NT_SUCCESS(Status), "write all-sparse empty $J");
    }
    NtfsFileRecordDestroy(Journal);
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load all-sparse empty journal");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 0, "all-sparse empty journal state");
    BuildRecord(Record, 80, L"pre.txt", 7, 0x10000000000b1ULL, 0x5000000000005ULL,
                USN_TEST_CREATE | USN_TEST_CLOSE);
    Status = NtfsVolumeUsnJournalAppend(Volume, NULL, 0, Record, 80, &Usn, &After);
    Check(NT_SUCCESS(Status), "append into all-sparse $J");
    Check(Usn == 0 && After.NextUsn == 80, "all-sparse empty journal appends at zero");
    Check(NT_SUCCESS(NtfsVolumeUsnJournalLoad(Volume, &Info)), "load after all-sparse append");
    Check(Info.FirstUsn == 0 && Info.NextUsn == 80, "all-sparse append state");
    Unmount();
}

} /* namespace */

int
main()
{
    std::strcpy(ImagePath, "/tmp/ntfslib-usn-XXXXXX");
    FormatVolume(ImagePath);
    MountWritable();
    TestCreateAndAppend();
    TestPageBoundaryAndTrim();
    TestDeleteAndRecreate();
    TestReadOnly();
    TestEmptyPreallocation();
    unlink(ImagePath);
    return 0;
}
