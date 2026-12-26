/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify that a failed deep directory-index split preserves the existing namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <ntfs_linux.h>
#include <ntfslib_new_internal.h>

#define ENTRY_COUNT 420
#define NAME_LENGTH 200

static PNtfsVolume Volume;
static bool Inject;
static bool Injected;
static ULONG FailOrdinal;
static ULONG CurrentCreateIndex;
static ULONG CreateIndxWrites;
static ULONG InjectedCreateIndex;
static ULONG FirstCreateWithOrdinal[9];
static ULONG CreatesReachingOrdinal[9];
static ULONGLONG InjectedPosition;
static ULONG InjectedLength;
static bool CreationPhase;
static bool SawSplitNode;
static bool InjectAllocation;
static bool AllocationArmed;
static bool AllocationInjected;
static ULONGLONG InjectedAllocationSize;

static ULONG ExpectedOrdinalCreate(ULONG Ordinal);

static void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "split_compensation: %s\n", Message);
        std::exit(1);
    }
}

extern "C" void* __real_NtfsAllocatePoolWithTag(POOL_TYPE, size_t, ULONG);
extern "C" void*
__wrap_NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    if (AllocationArmed && !AllocationInjected && Tag == TAG_BTREE)
    {
        AllocationArmed = false;
        AllocationInjected = true;
        InjectedCreateIndex = CurrentCreateIndex;
        InjectedAllocationSize = Size;
        return nullptr;
    }
    return __real_NtfsAllocatePoolWithTag(PoolType, Size, Tag);
}

extern "C" NTSTATUS __real_NtfsWriteVolumeContext(void*, ULONG, ULONGLONG, ULONG, PUCHAR);
extern "C" NTSTATUS
__wrap_NtfsWriteVolumeContext(void* Context, ULONG Sector, ULONGLONG Position, ULONG Length, PUCHAR Data)
{
    bool CountedIndxWrite = false;

    if (CreationPhase && Length >= 4 && !std::memcmp(Data, "INDX", 4))
    {
        ULONGLONG Vcn = 0;

        if (Length >= 24)
            std::memcpy(&Vcn, Data + 16, sizeof(Vcn));
        if (!SawSplitNode && Vcn != 0)
            SawSplitNode = true;
        if (SawSplitNode && !Injected && !AllocationInjected)
        {
            ++CreateIndxWrites;
            CountedIndxWrite = true;
            if (CreateIndxWrites < sizeof(FirstCreateWithOrdinal) / sizeof(FirstCreateWithOrdinal[0]))
            {
                if (!FirstCreateWithOrdinal[CreateIndxWrites])
                    FirstCreateWithOrdinal[CreateIndxWrites] = CurrentCreateIndex + 1;
            }
            if (Inject && !Injected && CreateIndxWrites == FailOrdinal)
            {
                Injected = true;
                InjectedCreateIndex = CurrentCreateIndex;
                InjectedPosition = Position;
                InjectedLength = Length;
                return STATUS_INVALID_DEVICE_STATE;
            }
        }
    }
    {
        NTSTATUS WriteStatus =
            __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);

        if (NT_SUCCESS(WriteStatus) &&
            CountedIndxWrite &&
            InjectAllocation &&
            !AllocationInjected &&
            CurrentCreateIndex == ExpectedOrdinalCreate(FailOrdinal) &&
            CreateIndxWrites == FailOrdinal - 1)
        {
            AllocationArmed = true;
        }
        return WriteStatus;
    }
}

static std::vector<WCHAR>
Wide(const std::string& Text, bool Terminate)
{
    std::vector<WCHAR> Result;

    Result.reserve(Text.size() + (Terminate ? 1 : 0));
    for (unsigned char Character : Text)
        Result.push_back((WCHAR)Character);
    if (Terminate)
        Result.push_back(0);
    return Result;
}

static std::string
EntryName(ULONG Index)
{
    char Suffix[16];
    std::string Name;

    std::snprintf(Suffix, sizeof(Suffix), "%08u", Index);
    Name.assign(NAME_LENGTH - std::strlen(Suffix), 'a');
    Name += Suffix;
    return Name;
}

static ULONG
ExpectedOrdinalCreate(ULONG Ordinal)
{
    switch (Ordinal)
    {
    case 3:
        return 13;
    case 4:
        return 48;
    case 5:
        return 73;
    case 6:
        return 248;
    case 7:
        return 373;
    default:
        return 0;
    }
}

static bool
NameMatches(const FileNameEx* Name, ULONG Index)
{
    std::string Expected = EntryName(Index);
    std::vector<WCHAR> WideName = Wide(Expected, false);

    return Name->NameLength == WideName.size() &&
           !std::memcmp(Name->Name, WideName.data(), WideName.size() * sizeof(WCHAR));
}

static void
Mount(const char* Image)
{
    ULONG Sector;

    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image, &Sector)), "open backing device");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount volume");
}

static void
Unmount()
{
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
    Volume = nullptr;
}

static PNtfsFileRecord
TryLookupPath(const std::string& Path)
{
    std::vector<WCHAR> Query = Wide(Path, true);
    PNtfsFileRecord Record = nullptr;

    if (!NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)))
        return nullptr;
    return Record;
}

static PNtfsFileRecord
LookupPath(const std::string& Path)
{
    PNtfsFileRecord Record = TryLookupPath(Path);

    Check(Record != nullptr, "lookup");
    return Record;
}

static NTSTATUS
CreateNamedChild(PNtfsFileRecord Parent, const std::string& Leaf, bool IsDirectory)
{
    std::vector<WCHAR> Name = Wide(Leaf, false);
    PNtfsFileRecord File = nullptr;
    NTSTATUS Status;

    Status = NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Parent, Name.data(),
                                                  (ULONG)Name.size(), IsDirectory, 0, TRUE, nullptr, 0, &File);
    if (File)
        NtfsFileRecordDestroy(File);
    return Status;
}

struct EnumerationState
{
    ULONG Expected;
    bool Seen[ENTRY_COUNT];
    ULONG Matched;
    ULONG Unknown;
};

extern "C" NTSTATUS
VisitOneName(void* Context, ULONGLONG Reference, const FileNameEx* Name)
{
    EnumerationState* State = static_cast<EnumerationState*>(Context);

    UNREFERENCED_PARAMETER(Reference);
    for (ULONG Index = 0; Index < State->Expected; ++Index)
    {
        if (NameMatches(Name, Index))
        {
            if (!State->Seen[Index])
            {
                State->Seen[Index] = true;
                ++State->Matched;
            }
            else
            {
                ++State->Unknown;
            }
            return STATUS_SUCCESS;
        }
    }
    ++State->Unknown;
    return STATUS_SUCCESS;
}

static bool
VerifyNamespace(ULONG Expected, ULONG* MissingLookups, ULONG* MissingEnum, ULONG* UnknownEnum)
{
    EnumerationState State = {};
    PNtfsFileRecord Directory;
    ULONG Missing = 0;

    State.Expected = Expected;
    for (ULONG Index = 0; Index < Expected; ++Index)
    {
        PNtfsFileRecord Record = TryLookupPath("\\dir\\" + EntryName(Index));
        if (Record)
        {
            NtfsFileRecordDestroy(Record);
        }
        else
        {
            std::printf("missing lookup %u\n", Index);
            ++Missing;
        }
    }

    Directory = LookupPath("\\dir");
    Check(NT_SUCCESS(NtfsDirectoryVisitNames(Volume, Directory, VisitOneName, &State)),
          "enumerate directory");
    NtfsFileRecordDestroy(Directory);

    *MissingLookups = Missing;
    *MissingEnum = Expected - State.Matched;
    *UnknownEnum = State.Unknown;
    std::printf("namespace expected %u lookup-missing %u enum-missing %u enum-unknown %u\n",
                Expected, Missing, *MissingEnum, *UnknownEnum);
    return Missing == 0 && State.Matched == Expected && State.Unknown == 0;
}

int
main(int argc, char** argv)
{
    PNtfsFileRecord Root;
    PNtfsFileRecord Directory;
    NTSTATUS VictimStatus = STATUS_SUCCESS;
    ULONG Completed = 0;
    ULONG MissingLookups = 0;
    ULONG MissingEnum = 0;
    ULONG UnknownEnum = 0;
    bool Complete;
    bool Control;

    Check(argc >= 3, "expected an image and a mode");
    Inject = !std::strcmp(argv[2], "inject");
    InjectAllocation = !std::strcmp(argv[2], "alloc");
    Control = !std::strcmp(argv[2], "control");
    Check((Inject ? 1 : 0) + (InjectAllocation ? 1 : 0) + (Control ? 1 : 0) == 1,
          "expected control, inject or alloc mode");
    FailOrdinal = argc >= 4 ? (ULONG)std::strtoul(argv[3], nullptr, 10) : 5;
    if (InjectAllocation)
    {
        Check(FailOrdinal == 5 || FailOrdinal == 7,
              "expected an allocation-injection ordinal of 5 or 7");
    }
    else
    {
        Check(FailOrdinal >= 3 && FailOrdinal <= 7,
              "expected an injection ordinal from 3 through 7");
    }

    Mount(argv[1]);
    Root = LookupPath("\\");
    Check(NT_SUCCESS(CreateNamedChild(Root, "dir", true)), "create test directory");
    NtfsFileRecordDestroy(Root);
    Directory = LookupPath("\\dir");
    std::memset(FirstCreateWithOrdinal, 0, sizeof(FirstCreateWithOrdinal));
    std::memset(CreatesReachingOrdinal, 0, sizeof(CreatesReachingOrdinal));
    CreationPhase = true;

    for (ULONG Index = 0; Index < ENTRY_COUNT; ++Index)
    {
        NTSTATUS Status;

        CurrentCreateIndex = Index;
        CreateIndxWrites = 0;
        Status = CreateNamedChild(Directory, EntryName(Index), false);
        for (ULONG Ordinal = 1;
             Ordinal <= CreateIndxWrites &&
             Ordinal < sizeof(CreatesReachingOrdinal) / sizeof(CreatesReachingOrdinal[0]);
             ++Ordinal)
        {
            ++CreatesReachingOrdinal[Ordinal];
        }
        if (!NT_SUCCESS(Status))
        {
            VictimStatus = Status;
            std::printf("create %u status 0x%lx indx-writes %u write-injected %u alloc-injected %u\n",
                        Index, (unsigned long)Status, CreateIndxWrites,
                        Injected ? 1u : 0u, AllocationInjected ? 1u : 0u);
            Check((Inject || InjectAllocation) &&
                  (Injected || AllocationInjected) &&
                  InjectedCreateIndex == Index,
                  "a create failed before the injected failure");
            break;
        }
        Check(!Injected && !AllocationInjected,
              "the injected failure did not fail its create");
        Completed = Index + 1;
    }
    CreationPhase = false;
    NtfsFileRecordDestroy(Directory);
    Unmount();

    Mount(argv[1]);
    Complete = VerifyNamespace(Completed, &MissingLookups, &MissingEnum, &UnknownEnum);
    Unmount();

    for (ULONG Ordinal = 3; Ordinal <= 7; ++Ordinal)
    {
        if (FirstCreateWithOrdinal[Ordinal])
        {
            std::printf("ordinal %u first-create %u reaching %u\n",
                        Ordinal, FirstCreateWithOrdinal[Ordinal] - 1, CreatesReachingOrdinal[Ordinal]);
        }
    }
    if (Control)
    {
        for (ULONG Ordinal = 3; Ordinal <= 7; ++Ordinal)
        {
            Check(FirstCreateWithOrdinal[Ordinal] == ExpectedOrdinalCreate(Ordinal) + 1,
                  "the fixture did not reach the expected deep-split shape");
        }
        Check(Complete, "control namespace incomplete");
        std::printf("split-compensation control complete entries %u\n", Completed);
        return 0;
    }

    if (Inject)
    {
        Check(Injected, "the requested write ordinal was never reached");
        Check(InjectedCreateIndex == ExpectedOrdinalCreate(FailOrdinal),
              "the injected write did not reach the expected deep-split shape");
        Check(VictimStatus == STATUS_INVALID_DEVICE_STATE,
              "the injected write status did not reach the caller");
        std::printf("injected ordinal %u create %u status 0x%lx position %llu length %u pre-existing %u\n",
                    FailOrdinal, InjectedCreateIndex, (unsigned long)VictimStatus,
                    (unsigned long long)InjectedPosition, InjectedLength, Completed);
        Check(Complete, "a failed deep split orphaned existing namespace entries");
        std::printf("split-compensation inject ordinal %u complete\n", FailOrdinal);
        return 0;
    }

    Check(AllocationInjected, "the root allocation was never reached");
    Check(InjectedCreateIndex == ExpectedOrdinalCreate(FailOrdinal),
          "the injected allocation did not reach the expected deep-split shape");
    Check(VictimStatus == STATUS_INSUFFICIENT_RESOURCES,
          "the injected allocation status did not reach the caller");
    std::printf("injected allocation ordinal %u create %u status 0x%lx size %llu pre-existing %u\n",
                FailOrdinal, InjectedCreateIndex, (unsigned long)VictimStatus,
                (unsigned long long)InjectedAllocationSize, Completed);
    Check(Complete, "a failed deep split orphaned existing namespace entries");
    std::printf("split-compensation alloc ordinal %u complete\n", FailOrdinal);
    return 0;
}
