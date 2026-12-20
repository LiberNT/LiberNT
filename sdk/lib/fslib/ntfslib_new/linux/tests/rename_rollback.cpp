/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Restore removed index entries when paired namespace edits fail
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <ntfs_linux.h>

static PNtfsVolume Volume;
static bool Inject;
static unsigned IndexWrites;
static unsigned FailAtIndexWrite;
static bool InjectAllocation;
static ULONG AllocationFailureSize;
static unsigned AllocationFailures;

static void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "rename_rollback: %s\n", Message);
        std::exit(1);
    }
}

extern "C" void* __real_NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag);
extern "C" void*
__wrap_NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    if (InjectAllocation &&
        Size == AllocationFailureSize &&
        Tag == (ULONG)'FREC')
    {
        ++AllocationFailures;
        InjectAllocation = false;
        return nullptr;
    }
    return __real_NtfsAllocatePoolWithTag(PoolType, Size, Tag);
}

extern "C" NTFS_WRITE_VOLUME_ROUTINE __real_NtfsWriteVolumeContext;
extern "C" NTSTATUS
__wrap_NtfsWriteVolumeContext(void* Context, ULONG Sector, ULONGLONG Position,
                              ULONG Length, PUCHAR Data)
{
    if (Inject && Length >= 4 && !std::memcmp(Data, "INDX", 4))
    {
        ++IndexWrites;
        if (IndexWrites == FailAtIndexWrite)
        {
            Inject = false;
            return STATUS_INVALID_DEVICE_STATE;
        }
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static std::vector<WCHAR>
Wide(const std::string& Text)
{
    return std::vector<WCHAR>(Text.begin(), Text.end());
}

static std::vector<WCHAR>
WideTerminated(const std::string& Text)
{
    std::vector<WCHAR> Result = Wide(Text);

    Result.push_back(0);
    return Result;
}

static PNtfsFileRecord
TryLookup(const std::string& Path)
{
    std::vector<WCHAR> Query = WideTerminated(Path);
    PNtfsFileRecord Record = nullptr;

    if (!NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)))
        return nullptr;
    return Record;
}

static PNtfsFileRecord
Lookup(const std::string& Path)
{
    PNtfsFileRecord Record = TryLookup(Path);

    Check(Record != nullptr, "lookup");
    return Record;
}

static void
Create(const std::string& Name)
{
    PNtfsFileRecord Parent = Lookup("\\");
    std::vector<WCHAR> Leaf = Wide(Name);
    PNtfsFileRecord File = nullptr;

    Check(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Parent, Leaf.data(),
                                                          (ULONG)Leaf.size(), FALSE, 0, TRUE, nullptr, 0,
                                                          &File)),
          "create file");
    Check(NtfsFileRecordGetHeader(File)->HardLinkCount == 2, "long file has a DOS alias");
    NtfsFileRecordDestroy(File);
    NtfsFileRecordDestroy(Parent);
}

static void
Delete(const std::string& Path)
{
    std::vector<WCHAR> Query = Wide(Path);
    NTSTATUS Status =
        NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Query.data(), (ULONG)Query.size(), FALSE);

    Check(NT_SUCCESS(Status), "delete file");
}

static void
RenameCase()
{
    const std::string OldPath = "\\rename-original-long-name.bin";
    const std::string NewPath = "\\rename-replacement-long-name.bin";
    std::vector<WCHAR> OldQuery = Wide(OldPath);
    std::vector<WCHAR> NewQuery = Wide(NewPath);
    PNtfsFileRecord Record;
    NTSTATUS Status;

    Create(OldPath.c_str() + 1);
    Inject = true;
    IndexWrites = 0;
    FailAtIndexWrite = 3;
    Status = NtfsMasterFileTableRenameFile(NtfsVolumeGetMft(Volume),
                                           OldQuery.data(), (ULONG)OldQuery.size(),
                                           NewQuery.data(), (ULONG)NewQuery.size());
    Check(!Inject && IndexWrites == FailAtIndexWrite, "rename failure injection did not fire");
    if (Status != STATUS_INVALID_DEVICE_STATE)
    {
        std::fprintf(stderr, "rename_rollback: rename status 0x%lx, writes %u\n",
                     (unsigned long)Status, IndexWrites);
        std::exit(1);
    }

    Record = TryLookup(OldPath);
    Check(Record != nullptr, "original name is orphaned after the failed rename");
    NtfsFileRecordDestroy(Record);
    Check(TryLookup(NewPath) == nullptr, "new name survived the failed rename");
    Delete(OldPath);
}

static void
DeleteCase()
{
    const std::string Path = "\\delete-original-long-name.bin";
    std::vector<WCHAR> Query = Wide(Path);
    PNtfsFileRecord Record;
    NTSTATUS Status;

    Create(Path.c_str() + 1);
    Inject = true;
    IndexWrites = 0;
    FailAtIndexWrite = 2;
    Status = NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume),
                                           Query.data(), (ULONG)Query.size(), FALSE);
    Check(!Inject && IndexWrites == FailAtIndexWrite, "delete failure injection did not fire");
    Check(Status == STATUS_INVALID_DEVICE_STATE, "delete returns the injected failure");

    Record = TryLookup(Path);
    Check(Record != nullptr, "original name is orphaned after the failed delete");
    NtfsFileRecordDestroy(Record);
    Delete(Path);
    Check(TryLookup(Path) == nullptr, "cleanup delete did not remove the file");
}

static void
CaseOnlyAllocationCase()
{
    const std::string OldPath = "\\CaseOnly-Long-File-Name-With-Mixed-Case-0001.bin";
    const std::string NewPath = "\\caseonly-long-file-name-with-mixed-case-0001.bin";
    std::vector<WCHAR> OldQuery = Wide(OldPath);
    std::vector<WCHAR> NewQuery = Wide(NewPath);
    PNtfsFileRecord Record;
    NTSTATUS Status;

    Create(OldPath.c_str() + 1);
    InjectAllocation = true;
    AllocationFailures = 0;
    AllocationFailureSize = FIELD_OFFSET(FileNameEx, Name) +
                            (ULONG)(NewPath.size() - 1) * sizeof(WCHAR);
    Status = NtfsMasterFileTableRenameFile(NtfsVolumeGetMft(Volume),
                                           OldQuery.data(), (ULONG)OldQuery.size(),
                                           NewQuery.data(), (ULONG)NewQuery.size());
    Check(!InjectAllocation && AllocationFailures == 1,
          "case-only allocation injection did not fire");
    Check(Status == STATUS_INSUFFICIENT_RESOURCES,
          "case-only rename returns the injected allocation failure");

    Record = TryLookup(OldPath);
    Check(Record != nullptr, "original name is orphaned after the failed case-only rename");
    NtfsFileRecordDestroy(Record);
    Delete(OldPath);
}

int
main(int argc, char** argv)
{
    ULONG Sector;

    Check(argc == 2, "expected a disposable NTFS image");
    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(argv[1], &Sector)), "open backing device");
    NtfsSetReadOnlyMode(FALSE);
    NtfsSetGenerate8dot3Names(TRUE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount volume");

    RenameCase();
    DeleteCase();
    CaseOnlyAllocationCase();

    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
    std::printf("Restored index entries after failed rename and delete sequences.\n");
    return 0;
}
