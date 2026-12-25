/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Fail each disk write during promotion and reopen both hard links
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <ntfs_linux.h>

static const ULONG Offset = 4096;
static std::vector<UCHAR> Payload(128 * 1024 + 1536, 0x65);
static ULONG FailAt, Writes;
static bool Inject;
static PNtfsVolume Volume;
static WCHAR First[] = L"\\first", Second[] = L"\\dir\\second";

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "write %u of %u: %s\n", FailAt, Writes, Message);
        std::exit(1);
    }
}

enum class ListWrite { None, Initial, Continuation, Index, Bitmap, Root, RootTwice, RestoreRoot };
static ListWrite FailListWrite;

static bool MatchesListWrite(PUCHAR Data, ULONG Length)
{
    if (FailListWrite == ListWrite::Root || FailListWrite == ListWrite::RootTwice ||
        FailListWrite == ListWrite::RestoreRoot)
    {
        FileRecordHeader Header;
        Attribute Entry;
        IndexRootEx Root;
        if (Length < sizeof(Header) || std::memcmp(Data, "FILE", 4) != 0)
            return false;
        std::memcpy(&Header, Data, sizeof(Header));
        if (Header.AttributeOffset > Length || Length - Header.AttributeOffset < sizeof(Entry))
            return false;
        Data += Header.AttributeOffset;
        Length -= Header.AttributeOffset;
        std::memcpy(&Entry, Data, sizeof(Entry));
        if (Entry.AttributeType != TypeIndexRoot || Entry.IsNonResident ||
            Entry.Resident.DataOffset > Length || Length - Entry.Resident.DataOffset < sizeof(Root))
            return false;
        std::memcpy(&Root, Data + Entry.Resident.DataOffset, sizeof(Root));
        return FailListWrite == ListWrite::RestoreRoot ? Root.Header.Flags == 0 : Root.Header.Flags != 0;
    }
    bool FirstEntry = true;
    while (Length >= sizeof(AttributeListEx))
    {
        AttributeListEx Entry;
        std::memcpy(&Entry, Data, sizeof(Entry));
        if ((FirstEntry && Entry.Type != TypeStandardInformation) ||
            Entry.RecordLength < sizeof(Entry) || Entry.RecordLength > Length)
            return false;
        FirstEntry = false;
        if ((Entry.Type == TypeIndexAllocation && FailListWrite == ListWrite::Index) ||
            (Entry.Type == TypeBitmap && FailListWrite == ListWrite::Bitmap))
            return true;
        if (Entry.Type == TypeData &&
            ((FailListWrite == ListWrite::Initial && Entry.FirstVCN == 0) ||
             (FailListWrite == ListWrite::Continuation && Entry.FirstVCN != 0)))
            return true;
        Data += Entry.RecordLength;
        Length -= Entry.RecordLength;
    }
    return false;
}

extern "C" NTFS_WRITE_VOLUME_ROUTINE __real_NtfsWriteVolumeContext;
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position, ULONG Length, PUCHAR Data)
{
    if (FailListWrite != ListWrite::None && MatchesListWrite(Data, Length))
    {
        ListWrite Step = FailListWrite;
        FailListWrite = Step == ListWrite::RootTwice ? ListWrite::RestoreRoot : ListWrite::None;
        return Step == ListWrite::RestoreRoot ? STATUS_DISK_FULL : STATUS_INVALID_DEVICE_STATE;
    }
    if (Inject && ++Writes == FailAt)
        return STATUS_INVALID_DEVICE_STATE;
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static PNtfsFileRecord Lookup(PWSTR Path)
{
    PNtfsFileRecord Record = nullptr;
    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &Record)), "lookup");
    return Record;
}

static void Mount(const char *Image)
{
    ULONG Sector;
    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image, &Sector)), "open backing device");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount volume");
}

static void Unmount()
{
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static LONGLONG FreeClusters()
{
    LARGE_INTEGER Free;
    Check(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Free)), "count free clusters");
    return Free.QuadPart;
}

static NTSTATUS Transfer(void *, struct DataRun *Runs, PUCHAR Prefix, ULONG Length)
{
    PNtfsFileRecord Visible = Lookup(Second);
    PAttribute Attribute = NtfsFileRecordGetAttribute(Visible, TypeData, nullptr);
    Check(Attribute && !Attribute->IsNonResident && Attribute->Resident.DataLength == 4, "early publication");
    NtfsFileRecordDestroy(Visible);
    Check(Length == 4 && !std::memcmp(Prefix, "seed", 4), "resident prefix");
    return NtfsWriteReservedRuns(Volume, Runs, Prefix, Length, Offset, Payload.data(), Payload.size(), __wrap_NtfsWriteVolumeContext);
}

static void CheckLink(PWSTR Path, const std::vector<UCHAR>& Expected)
{
    PNtfsFileRecord File = Lookup(Path);
    PAttribute Attribute = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(Attribute && NtfsFileRecordGetHeader(File)->HardLinkCount == 2, "link count or attribute");
    if (Expected.size() == 4)
        Check(!Attribute->IsNonResident && Attribute->Resident.DataLength == 4, "resident EOF after rollback");
    else
        Check(Attribute->IsNonResident && Attribute->NonResident.DataSize == Expected.size() &&
              Attribute->NonResident.InitalizedDataSize == Expected.size(), "published sizes");
    std::vector<UCHAR> Actual(Expected.size());
    ULONG Length = Actual.size();
    Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Actual.data(), &Length, 0)) && Actual == Expected, "stream contents");
    NtfsFileRecordDestroy(File);
}

static void CheckIndex(PWSTR Path, PCWSTR Name, ULONG Characters, ULONG Size)
{
    PNtfsFileRecord Parent = Lookup(Path);
    PNtfsDirectory Directory = NtfsDirectoryCreate(Volume);
    Check(Directory && NT_SUCCESS(NtfsDirectoryLoadDirectory(Directory, Parent)), "load parent");
    NtfsDirectoryEntry Entry;
    BOOLEAN Restart = TRUE;
    for (;;)
    {
        Check(NT_SUCCESS(NtfsDirectoryReadNext(Directory, Restart, &Entry)), "find hardlink in parent");
        if (Entry.NameLength == Characters && !std::memcmp(Entry.Name, Name, Characters * sizeof(WCHAR)))
            break;
        Restart = FALSE;
    }
    Check(Entry.EndOfFile == Size && Entry.AllocationSize == (Size == 4 ? 8 : ((Size + 4095) & ~4095u)), "parent index sizes");
    NtfsDirectoryDestroy(Directory);
    NtfsFileRecordDestroy(Parent);
}

static void CheckFragmentedRollback(const char *Image, ListWrite Failure)
{
    WCHAR Path[] = L"\\rollback.bin";
    Mount(Image);
    PNtfsFileRecord File = Lookup(Path);
    PAttribute Data = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(Data != nullptr, "initial data");
    bool NonResident = Data->IsNonResident;
    ULONGLONG Allocation = NonResident ? Data->NonResident.AllocatedSize : 0;
    FailListWrite = Failure;
    NTSTATUS Status = NtfsFileRecordSetFileAllocationSize(File, TypeData, nullptr, 22 * 1024 * 1024);
    Check(FailListWrite == ListWrite::None && Status == STATUS_INVALID_DEVICE_STATE, "fail selected list write");
    NtfsFileRecordDestroy(File);
    Unmount();

    Mount(Image);
    File = Lookup(Path);
    Data = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(Data && Data->IsNonResident == NonResident, "original data representation after reopening");
    if (NonResident)
        Check(Data->NonResident.AllocatedSize == Allocation, "original allocation after reopening");
    UCHAR Contents[8] = {};
    ULONG Length = sizeof(Contents);
    Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Contents, &Length, 0)) &&
          Length == 4 && !std::memcmp(Contents, "seed", 4), "original file contents after reopening");
    if (Failure == ListWrite::Initial)
    {
        PAttribute List = NtfsFileRecordGetAttribute(File, TypeAttributeList, nullptr);
        Check(List && !List->IsNonResident, "reopen partially promoted list");
    }
    Check(NT_SUCCESS(NtfsFileRecordSetFileAllocationSize(File, TypeData, nullptr, 22 * 1024 * 1024)),
          "retry fragmented allocation");
    NtfsFileRecordDestroy(File);
    Unmount();
}

static void CheckIndexRollback(const char *Image, ListWrite Step)
{
    WCHAR Path[513] = {};
    WCHAR Name[] = L"$I30";
    PNtfsFileRecord File = nullptr;
    NtfsCheckResult Result = {};

    for (ULONG Index = 0; Index < 512; ++Index)
        Path[Index] = Index == 0 ? L'\\' : L'0';
    Path[256] = 0;
    Mount(Image);
    PNtfsFileRecord Parent = Lookup(Path);
    FailListWrite = Step;
    NTSTATUS Status = NtfsMasterFileTableCreateFileInDirectory(
        NtfsVolumeGetMft(Volume), Parent, Path + 257, 255, FALSE, 0, FALSE, nullptr, 0, &File);
    if (Step == ListWrite::RootTwice)
    {
        WCHAR Other[] = L"other";
        Check(FailListWrite == ListWrite::None && Status == STATUS_DISK_FULL && !File,
              "report the failed restoration of the old root");
        Check(NtfsFileRecordCheckDurableState(Parent) == STATUS_FILE_CORRUPT_ERROR,
              "reject the directory with an unconfirmed root");
        Check(NtfsMasterFileTableCreateFileInDirectory(
                  NtfsVolumeGetMft(Volume), Parent, Other, 5, FALSE, 0, FALSE, nullptr, 0, &File) ==
                  STATUS_FILE_CORRUPT_ERROR && !File, "reject writes through the same directory");
        NtfsFileRecordDestroy(Parent);
        Unmount();
        Mount(Image);
        Parent = Lookup(Path);
        Check(NtfsFileRecordGetAttribute(Parent, TypeIndexAllocation, Name) &&
              NtfsFileRecordGetAttribute(Parent, TypeBitmap, Name), "retain the referenced extension");
        NtfsFileRecordDestroy(Parent);
        Unmount();
        std::printf("Failed $INDEX_ROOT restoration blocked writes and retained the extension.\n");
        return;
    }
    Check(FailListWrite == ListWrite::None && Status == STATUS_INVALID_DEVICE_STATE && !File,
          "fail publishing the directory index");
    Check(NT_SUCCESS(NtfsFileRecordCheckDurableState(Parent)), "directory usable after confirmed rollback");
    NtfsFileRecordDestroy(Parent);
    Unmount();

    Mount(Image);
    Check(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, nullptr, nullptr, &Result)), "check failed promotion");
    std::printf("Rollback %s lost=%llu errors=%llu\n",
                Step == ListWrite::Index ? "$INDEX_ALLOCATION" :
                Step == ListWrite::Bitmap ? "$BITMAP" : "$INDEX_ROOT",
                (unsigned long long)Result.LostClusters, (unsigned long long)Result.Errors);
    Check(!Result.LostClusters && !Result.Errors, "index allocation after rollback");
    Parent = Lookup(Path);
    Check(NtfsFileRecordGetAttribute(Parent, TypeIndexRoot, Name) &&
          !NtfsFileRecordGetAttribute(Parent, TypeIndexAllocation, Name) &&
          !NtfsFileRecordGetAttribute(Parent, TypeBitmap, Name), "resident index after rollback");
    NtfsFileRecordDestroy(Parent);
    Path[256] = L'\\';
    Unmount();

    Mount(Image);
    Check(NT_SUCCESS(NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(Volume), Path, 512, FALSE, 0, &File)),
          "retry index promotion");
    NtfsFileRecordDestroy(File);
    Unmount();

    Mount(Image);
    NtfsFileRecordDestroy(Lookup(Path));
    Check(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, nullptr, nullptr, &Result)) &&
          !Result.LostClusters && !Result.Errors, "index allocation after retry");
    Unmount();
}

int main(int argc, char **argv)
{
    if (argc == 3 && !std::strcmp(argv[1], "--index"))
    {
        CheckIndexRollback(argv[2], ListWrite::Index);
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--bitmap"))
    {
        CheckIndexRollback(argv[2], ListWrite::Bitmap);
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--root"))
    {
        CheckIndexRollback(argv[2], ListWrite::Root);
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--restore-root"))
    {
        CheckIndexRollback(argv[2], ListWrite::RootTwice);
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--fragmented"))
    {
        CheckFragmentedRollback(argv[2], ListWrite::Continuation);
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--fragmented-initial"))
    {
        CheckFragmentedRollback(argv[2], ListWrite::Initial);
        return 0;
    }
    Check(argc == 2, "expected a disposable NTFS image");
    WCHAR Root[] = L"\\", Dir[] = L"\\dir";
    for (ULONG Failure = 1; ; ++Failure)
    {
        Mount(argv[1]);
        LONGLONG Before = FreeClusters();
        PNtfsFileRecord File = Lookup(First);
        BOOLEAN Handled = FALSE;
        Writes = 0;
        FailAt = Failure;
        Inject = true;
        NTSTATUS Status = NtfsFileRecordWriteResident(File, Payload.data(), Payload.size(), Offset, Transfer, nullptr, &Handled);
        bool Injected = Writes >= Failure;
        Check(Handled && (Injected ? !NT_SUCCESS(Status) : NT_SUCCESS(Status)), "promotion status");
        Inject = false;
        NtfsFileRecordDestroy(File);
        Unmount();
        Mount(argv[1]);
        std::vector<UCHAR> Expected{'s','e','e','d'};
        if (!Injected)
        {
            Expected.resize(Offset);
            Expected.insert(Expected.end(), Payload.begin(), Payload.end());
        }
        CheckLink(First, Expected);
        CheckLink(Second, Expected);
        CheckIndex(Root, L"first", 5, Expected.size());
        CheckIndex(Dir, L"second", 6, Expected.size());
        LONGLONG Consumed = (static_cast<LONGLONG>(Expected.size()) + 4095) / 4096;
        Check(FreeClusters() == Before - (Injected ? 0 : Consumed), "allocation bitmap");
        Unmount();
        if (!Injected)
        {
            std::printf("Verified %u single-write failures and a successful retry.\n", Failure - 1);
            return 0;
        }
    }
}
