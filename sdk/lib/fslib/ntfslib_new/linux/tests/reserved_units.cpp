/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clusters reserved behind the end of a compressed stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
#include <ntfs_linux.h>

static const ULONGLONG Unit = 0x10000, Cluster = 0x1000;
static const UCHAR Old = 0xA5;

static std::string Base, Image;
static std::string Where;
static unsigned Checks, Failures;
static PNtfsVolume Volume;
static PNtfsFileRecord File;

enum class Fault { None, Fails, PowerCut };
static Fault Mode;
static unsigned Writes, FaultAt;
static ULONGLONG BitmapStart, BitmapEnd;
static bool BitmapFailed;

static bool Check(bool Condition, const std::string &Message)
{
    ++Checks;
    if (!Condition)
    {
        ++Failures;
        std::printf("%s: %s\n", Where.c_str(), Message.c_str());
    }
    return Condition;
}

static void Need(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::printf("%s: %s, the test cannot go on\n", Where.c_str(), Message);
        std::exit(1);
    }
}

static std::string Hex(ULONGLONG Value)
{
    char Text[24];
    std::snprintf(Text, sizeof(Text), "%#llx", (unsigned long long)Value);
    return Text;
}

extern "C" NTSTATUS __real_NtfsWriteVolumeContext(void *, ULONG, ULONGLONG, ULONG, PUCHAR);
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position, ULONG Length, PUCHAR Data)
{
    if (Mode != Fault::None)
    {
        ++Writes;
        if (Mode == Fault::Fails && Writes == FaultAt)
        {
            BitmapFailed = Position >= BitmapStart && Position < BitmapEnd;
            return STATUS_INVALID_DEVICE_STATE;
        }
        /* the disk gets nothing any more, and nobody hears about it */
        if (Mode == Fault::PowerCut && Writes >= FaultAt)
            return STATUS_SUCCESS;
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static void Mount()
{
    ULONG Sector;
    Need(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image.c_str(), &Sector)), "open the image");
    NtfsSetReadOnlyMode(FALSE);
    Need(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount the volume");
}

static void Unmount()
{
    if (File)
        NtfsFileRecordDestroy(File);
    File = nullptr;
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static PNtfsFileRecord Lookup(PCWSTR Path)
{
    std::vector<WCHAR> Query;
    PNtfsFileRecord Record = nullptr;
    do
        Query.push_back(*Path);
    while (*Path++);
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)), "find a file");
    return Record;
}

static void Create(PCWSTR Name, ULONG Length)
{
    PNtfsFileRecord Root = Lookup(L"\\"), Record = nullptr;
    std::vector<WCHAR> Leaf(Name, Name + Length);
    Need(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf.data(), Length, FALSE, 0, TRUE,
                                                         nullptr, 0, &Record)), "create a file");
    NtfsFileRecordDestroy(Record);
    NtfsFileRecordDestroy(Root);
}

static LONGLONG FreeClusters()
{
    LARGE_INTEGER Free;
    Need(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Free)), "count the free clusters");
    return Free.QuadPart;
}

static NTSTATUS Put(PNtfsFileRecord Record, ULONGLONG Offset, std::vector<UCHAR> Bytes)
{
    ULONG Length = (ULONG)Bytes.size();
    LARGE_INTEGER Position;
    Position.QuadPart = (LONGLONG)Offset;
    return NtfsFileRecordWriteFileData(Record, TypeData, nullptr, Bytes.data(), &Length, &Position);
}

/* takes what is left on the volume, down to the last cluster */
static void FillVolume()
{
    PNtfsFileRecord Filler = Lookup(L"\\filler");
    std::vector<UCHAR> Bytes(0x40000, Old);
    ULONGLONG End = 0;
    ULONG Step = 0x40000;
    while (Step >= Cluster && FreeClusters() != 0)
    {
        if (NT_SUCCESS(Put(Filler, End, std::vector<UCHAR>(Step, Old))))
            End += Step;
        else
            Step /= 2;
    }
    NtfsFileRecordDestroy(Filler);
}

static void FindBitmap()
{
    PNtfsFileRecord Record = Lookup(L"\\$Bitmap");
    NtfsRetrievalExtent Extent;
    ULONG Count = 1;
    ULONGLONG Vcn = 0;
    Need(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(Record, TypeData, nullptr, 0, &Vcn, &Extent, &Count)) && Count == 1,
         "find the bitmap in one piece");
    BitmapStart = (ULONGLONG)Extent.Lcn * Cluster;
    BitmapEnd = BitmapStart + Extent.NextVcn * Cluster;
    NtfsFileRecordDestroy(Record);
}

/* every free cluster holds old data from here on */
static void Prepare(const char *Formatted)
{
    std::ifstream Source(Formatted, std::ios::binary);
    std::ofstream(Image, std::ios::binary | std::ios::trunc) << Source.rdbuf();
    Mount();
    FindBitmap();
    Create(L"filler", 6);
    Create(L"file", 4);
    FillVolume();
    PNtfsFileRecord Filler = Lookup(L"\\filler");
    Need(FreeClusters() == 0, "fill the volume");
    Need(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Filler, TypeData, nullptr, 0)), "empty the filler");
    NtfsFileRecordDestroy(Filler);
    Unmount();
    std::ifstream Prepared(Image, std::ios::binary);
    std::ofstream(Base, std::ios::binary | std::ios::trunc) << Prepared.rdbuf();
}

static void Restore()
{
    std::ifstream Source(Base, std::ios::binary);
    std::ofstream(Image, std::ios::binary | std::ios::trunc) << Source.rdbuf();
}

static std::vector<UCHAR> Content(ULONG Size, bool Random)
{
    std::vector<UCHAR> Bytes(Size);
    ULONG Seed = 7;
    for (ULONG Index = 0; Index < Size; ++Index)
    {
        Seed = Seed * 1103515245 + 12345;
        Bytes[Index] = Random ? (UCHAR)((Seed >> 16) | 1) : (UCHAR)(Index / 512 + 1);
    }
    return Bytes;
}

static PAttribute Data()
{
    PAttribute Attribute = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Need(Attribute != nullptr, "find the data");
    return Attribute;
}

static ULONGLONG Size()
{
    PAttribute Attribute = Data();
    return Attribute->IsNonResident ? Attribute->NonResident.DataSize : Attribute->Resident.DataLength;
}

static ULONGLONG Allocation()
{
    PAttribute Attribute = Data();
    return Attribute->IsNonResident ? NtfsAttributeGetPhysicalAllocationSize(Attribute) : 0;
}

/* the clusters of the runs, their number and that of the volume agree */
static ULONGLONG MappedBytes()
{
    std::vector<NtfsRetrievalExtent> Extents(4096);
    ULONG Count = (ULONG)Extents.size();
    ULONGLONG Vcn = 0, Bytes = 0;
    if (!Data()->IsNonResident)
        return 0;
    Need(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(File, TypeData, nullptr, 0, &Vcn, Extents.data(), &Count)), "read the runs");
    for (ULONG Index = 0; Index < Count; ++Index)
    {
        if (Extents[Index].Lcn >= 0)
            Bytes += (Extents[Index].NextVcn - Vcn) * Cluster;
        Vcn = Extents[Index].NextVcn;
    }
    return Bytes;
}

static void CheckData(const std::vector<UCHAR> &Expected, const char *Step)
{
    std::vector<UCHAR> Actual(Expected.size() + Cluster, 0x77);
    ULONG Length = (ULONG)Actual.size();
    if (!Check(Size() == Expected.size(), std::string(Step) + ": size " + Hex(Size()) + ", not " + Hex(Expected.size())) ||
        Expected.empty())
        return;
    if (!Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Actual.data(), &Length, 0)), std::string(Step) + ": not read"))
        return;
    for (size_t Index = 0; Index < Expected.size(); ++Index)
    {
        if (Actual[Index] != Expected[Index])
        {
            Check(false, std::string(Step) + ": byte " + Hex(Index) + " is " + Hex(Actual[Index]) + ", not " + Hex(Expected[Index]) +
                         (Actual[Index] == Old ? ", old data of the disk" : ""));
            return;
        }
    }
    Check(true, "");
}

static void CheckAllocation(ULONGLONG Expected, const char *Step)
{
    Check(Allocation() == Expected, std::string(Step) + ": allocation " + Hex(Allocation()) + ", not " + Hex(Expected));
    Check(MappedBytes() == Allocation(), std::string(Step) + ": " + Hex(MappedBytes()) + " bytes in the runs");
}

static void CheckVolume(const char *Step, bool Exact)
{
    NtfsCheckResult Result = {};
    if (!Check(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, nullptr, nullptr, &Result)), std::string(Step) + ": volume not checked"))
        return;
    /* a power cut may leave clusters that nobody owns, never one that is owned and free */
    Check(Result.Errors == 0 || (!Exact && Result.Errors == (Result.LostClusters != 0)),
          std::string(Step) + ": " + std::to_string(Result.Errors) + " errors on the volume, " + std::to_string(Result.LostClusters) + " lost clusters");
}

static NTSTATUS Allocate(ULONGLONG Bytes) { return NtfsFileRecordSetFileAllocationSize(File, TypeData, nullptr, Bytes); }
static NTSTATUS End(ULONGLONG Bytes) { return NtfsFileRecordSetFileDataSize(File, TypeData, nullptr, Bytes); }

static void Reopen()
{
    Unmount();
    Mount();
    File = Lookup(L"\\file");
}

/* a compressed file with this content on a volume full of old data */
static void Start(const std::string &Name, const std::vector<UCHAR> &Bytes)
{
    Where = Name;
    Restore();
    Mount();
    File = Lookup(L"\\file");
    Need(NT_SUCCESS(NtfsFileRecordSetCompression(File, nullptr, TRUE)), "compress the file");
    if (!Bytes.empty())
        Need(NT_SUCCESS(Put(File, 0, Bytes)), "write the file");
}

static ULONGLONG UnitsOf(ULONGLONG Bytes) { return (Bytes + Unit - 1) / Unit; }

static void TestSizes(bool Random)
{
    static const ULONG Sizes[] = { 0, 0x200, 0x5000, 0x10000, 0x28000, 0x40000 };
    static const ULONGLONG Steps[] = { 0x80000, 0x80000, 0x60000, 0x13000, 0x80000, 0x10000, 0 };
    for (ULONG Bytes : Sizes)
    {
        std::vector<UCHAR> Expected = Content(Bytes, Random);
        Start(std::string(Random ? "random, " : "repeated, ") + Hex(Bytes) + " bytes", Expected);
        for (ULONGLONG Step : Steps)
        {
            const std::string Name = "allocation " + Hex(Step);
            const LONGLONG Free = FreeClusters();
            const ULONGLONG Before = Allocation(), DataUnits = UnitsOf(Expected.size());
            if (!Check(NT_SUCCESS(Allocate(Step)), Name + " failed"))
                break;
            if (Step < Expected.size())
                Expected.resize((size_t)Step);
            else if (!Expected.empty())
                Check(Allocation() % Unit == 0 || Allocation() < Unit * 16, Name);
            if (Step >= Expected.size() && UnitsOf(Step) > DataUnits)
            {
                /* the units with data keep what they have, all others are whole */
                const ULONGLONG Reserved = (UnitsOf(Step) - DataUnits) * Unit;
                Check(Allocation() >= Reserved && Allocation() <= Reserved + DataUnits * Unit,
                      Name + ": " + Hex(Allocation()) + " bytes allocated for " + Hex(Reserved) + " reserved ones");
            }
            else if (Step == 0)
            {
                CheckAllocation(0, Name.c_str());
            }
            Check(FreeClusters() - Free == ((LONGLONG)Before - (LONGLONG)Allocation()) / (LONGLONG)Cluster, Name + ": free clusters");
            Check(MappedBytes() == Allocation(), Name + ": " + Hex(MappedBytes()) + " bytes in the runs, not " + Hex(Allocation()));
            CheckData(Expected, Name.c_str());
        }
        CheckVolume("at the end", true);
        Reopen();
        CheckData(Expected, "opened again");
        Unmount();
    }
}

/* the last unit gets as many clusters as were asked for, and a unit that is there already gets no more */
static void TestEmpty()
{
    Start("empty file", {});
    static const ULONGLONG Steps[][2] = { { 1, 0x1000 }, { 0x10000, 0x1000 }, { 0, 0 }, { 0x10000, 0x10000 }, { 0, 0 }, { 0x9000, 0x9000 },
                                         { 0x13000, 0xC000 }, { 0x1F000, 0xC000 }, { 0, 0 }, { 0x13000, 0x13000 }, { 0x80001, 0x74000 }, { 0x80000, 0x73000 },
                                         { 0, 0 }, { 0x8F001, 0x90000 }, { 0, 0 }, { 0x80000, 0x80000 } };
    for (auto &Step : Steps)
    {
        Check(NT_SUCCESS(Allocate(Step[0])), Hex(Step[0]) + " failed");
        CheckAllocation(Step[1], Hex(Step[0]).c_str());
    }
    CheckVolume("at the end", true);
    Unmount();
}

/* no way to the end of file shows what was on the disk */
static void TestOldData(bool Random)
{
    const std::string Kind = Random ? "random, " : "repeated, ";
    for (ULONG Bytes : { 0u, 0x200u, 0x5000u, 0x10000u, 0x23456u })
    {
        const std::vector<UCHAR> First = Content(Bytes, Random);
        const std::string Name = Kind + Hex(Bytes) + " bytes, ";
        for (ULONGLONG NewEnd : { 0x20000ull, 0x35123ull, 0x80000ull, 0x95000ull })
        {
            if (NewEnd < Bytes)
                continue;
            Start(Name + "end of file at " + Hex(NewEnd), First);
            Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
            Check(NT_SUCCESS(End(NewEnd)), "end not set");
            std::vector<UCHAR> Expected = First;
            Expected.resize((size_t)NewEnd);
            CheckData(Expected, "larger");
            Check(Allocation() <= UnitsOf(NewEnd) * Unit, "allocation " + Hex(Allocation()) + " after the end was set");
            CheckVolume("larger", true);
            Reopen();
            CheckData(Expected, "opened again");
            Unmount();
        }
        for (ULONGLONG Offset : { 0x10000ull, 0x30000ull, 0x45000ull, 0x7F000ull, 0x92100ull })
        {
            if (Offset < Bytes)
                continue;
            Start(Name + "write at " + Hex(Offset), First);
            Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
            const std::vector<UCHAR> More = Content(0x1000, true);
            Check(NT_SUCCESS(Put(File, Offset, More)), "not written");
            std::vector<UCHAR> Expected = First;
            Expected.resize((size_t)Offset);
            Expected.insert(Expected.end(), More.begin(), More.end());
            CheckData(Expected, "written");
            const ULONGLONG Behind = UnitsOf(Offset + 0x1000) < 8 ? (8 - UnitsOf(Offset + 0x1000)) * Unit : 0;
            Check(Allocation() >= Behind + 2 * Cluster && Allocation() <= Behind + (UnitsOf(Bytes) + 2) * Unit,
                  "allocation " + Hex(Allocation()) + " with " + Hex(Behind) + " behind the write");
            CheckVolume("written", true);
            Check(NT_SUCCESS(Allocate(Size())), "not trimmed");
            Check(Allocation() <= (UnitsOf(Bytes) + 2) * Unit, "allocation " + Hex(Allocation()) + " after the trim");
            CheckData(Expected, "trimmed");
            Reopen();
            CheckData(Expected, "opened again");
            CheckVolume("opened again", true);
            Unmount();
        }
    }
}

static void TestInOrder(bool Random)
{
    const std::vector<UCHAR> All = Content(0x80000, Random);
    for (ULONG Step : { 0x1000u, 0x3700u, 0x10000u, 0x24000u })
    {
        Start(std::string(Random ? "random" : "repeated") + ", written " + Hex(Step) + " at a time", {});
        Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
        for (ULONG Offset = 0; Offset < All.size(); Offset += Step)
        {
            const ULONG Last = Offset + Step < All.size() ? Offset + Step : (ULONG)All.size();
            if (!Check(NT_SUCCESS(Put(File, Offset, { All.begin() + Offset, All.begin() + Last })), Hex(Offset) + " not written"))
                break;
            const ULONGLONG Behind = (8 - UnitsOf(Last)) * Unit;
            Check(Allocation() >= Behind && Allocation() <= Behind + UnitsOf(Last) * Unit, "allocation " + Hex(Allocation()) + " at " + Hex(Last));
        }
        CheckData(All, "written");
        CheckAllocation(MappedBytes(), "written");
        CheckVolume("written", true);
        Reopen();
        CheckData(All, "opened again");
        Unmount();
    }
}

/* Windows 11 refuses the write as well and leaves the file and its reservation alone */
static void TestFullVolume()
{
    for (LONGLONG Left : { 0ll, 9ll, 20ll })
    for (ULONG Bytes : { 0u, 0x5000u, 0x10000u })
    {
        const std::vector<UCHAR> First = Content(Bytes, true);
        Start("full volume, " + std::to_string(Left) + " clusters left, " + Hex(Bytes) + " bytes", First);
        Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
        const ULONGLONG Before = Allocation();
        FillVolume();
        if (Left != 0)
        {
            PNtfsFileRecord Filler = Lookup(L"\\filler");
            PAttribute Attribute = NtfsFileRecordGetAttribute(Filler, TypeData, nullptr);
            Need(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Filler, TypeData, nullptr, Attribute->NonResident.DataSize - Left * Cluster)),
                 "shrink the filler");
            NtfsFileRecordDestroy(Filler);
        }
        Need(FreeClusters() == Left, "fill the volume");
        for (ULONGLONG Offset : std::vector<ULONGLONG>{ Bytes, 0x40000 })
        {
            Check(Put(File, Offset, Content(0x70000, true)) == STATUS_DISK_FULL, "a write at " + Hex(Offset) + " was not refused");
            Check(Size() == Bytes, "size " + Hex(Size()) + " after the refusal");
            CheckData(First, "refused");
            Check(Allocation() <= Before && Allocation() >= (8 - UnitsOf(Bytes)) * Unit, "allocation " + Hex(Allocation()) + " after the refusal");
            Check(FreeClusters() - Left == (LONGLONG)((Before - Allocation()) / Cluster), "free clusters after the refusal");
            CheckVolume("refused", true);
        }
        if (Left == 0)
        {
            Check(Put(File, Bytes, Content(0x1000, true)) == STATUS_DISK_FULL, "a page was not refused");
            CheckAllocation(Before, "refused");
        }
        Check(Allocate(0x200000) == STATUS_DISK_FULL, "more was reserved");
        CheckData(First, "no more reserved");
        CheckVolume("full", true);
        Check(NT_SUCCESS(Allocate(Size())), "not trimmed");
        CheckVolume("trimmed", true);
        Unmount();
    }
    Start("more than the volume", Content(0x200, true));
    const LONGLONG Free = FreeClusters();
    Check(Allocate((Free + 1000) * Cluster) == STATUS_DISK_FULL, "not refused");
    Check(Allocate(0x4000000000000ull) == STATUS_DISK_FULL, "far more was not refused");
    Check(!Data()->IsNonResident && FreeClusters() == Free, "the file has changed");
    CheckData(Content(0x200, true), "refused");
    CheckVolume("refused", true);
    Unmount();
}

static void TestCompression(bool Random)
{
    for (ULONG Bytes : { 0u, 0x5000u, 0x23456u })
    {
        const std::vector<UCHAR> First = Content(Bytes, Random);
        Start(std::string(Random ? "random, " : "repeated, ") + Hex(Bytes) + " bytes, other format", First);
        Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
        Check(NT_SUCCESS(NtfsFileRecordSetCompression(File, nullptr, FALSE)), "not decompressed");
        Check(Allocation() <= UnitsOf(Bytes) * Unit + (Bytes ? 0 : Cluster), "decompressed: allocation " + Hex(Allocation()));
        CheckData(First, "decompressed");
        CheckVolume("decompressed", true);
        Check(NT_SUCCESS(Allocate(0x7B000)), "plain, not reserved");
        CheckAllocation(0x7B000, "plain");
        Check(NT_SUCCESS(NtfsFileRecordSetCompression(File, nullptr, TRUE)), "not compressed");
        const ULONGLONG Reserved = (8 - UnitsOf(Bytes)) * Unit;
        Check(Allocation() >= Reserved && Allocation() <= Reserved + UnitsOf(Bytes) * Unit, "compressed: allocation " + Hex(Allocation()));
        CheckData(First, "compressed");
        CheckVolume("compressed", true);
        Reopen();
        CheckData(First, "opened again");
        Unmount();
    }
}

static void TestReservationsTwice()
{
    const std::vector<UCHAR> Bytes = Content(0x28000, true);
    Start("the same size", Bytes);
    Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
    Check(NT_SUCCESS(End(0x28000)), "end not set");
    CheckAllocation(0x29000, "the same end again");
    Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
    Check(NT_SUCCESS(End(0x11000)), "end not set");
    CheckData(Content(0x11000, true), "smaller");
    Check(Allocation() <= 0x20000, "smaller: allocation " + Hex(Allocation()));
    Check(NT_SUCCESS(Allocate(0x80000)), "not reserved");
    Check(NT_SUCCESS(End(0)), "end not set");
    CheckAllocation(0, "empty");
    CheckVolume("empty", true);
    Unmount();
}

/* every write of an operation fails once, and the power goes at every write */
static void TestFaults(const char *Name, const std::vector<UCHAR> &First, ULONGLONG Reserve, const std::function<NTSTATUS()> &Operation,
                       const std::vector<UCHAR> &After, ULONGLONG AfterAllocation)
{
    for (Fault Kind : { Fault::Fails, Fault::PowerCut })
    {
        for (unsigned At = 1;; ++At)
        {
            Start(std::string(Name) + (Kind == Fault::Fails ? ", write " : ", power gone at write ") + std::to_string(At), First);
            Need(At < 400, "the writes never end");
            if (Reserve)
                Need(NT_SUCCESS(Allocate(Reserve)), "reserve");
            const ULONGLONG Before = Allocation();
            const ULONGLONG SizeBefore = Size();
            const LONGLONG Free = FreeClusters();
            Writes = 0;
            FaultAt = At;
            BitmapFailed = false;
            Mode = Kind;
            const NTSTATUS Status = Operation();
            const bool Reached = Writes >= At;
            Mode = Fault::None;
            /* clusters that could not be given back stay taken */
            if (Kind == Fault::Fails && !NT_SUCCESS(Status) && Size() == SizeBefore)
            {
                const LONGLONG Given = (LONGLONG)(Before - Allocation()) / (LONGLONG)Cluster;
                Check(FreeClusters() == Free + Given || (BitmapFailed && FreeClusters() < Free + Given), "clusters are lost");
            }
            Reopen();
            /* the undone growth may have used up a part of the reservation */
            const bool IsUndone = Kind == Fault::Fails && BitmapFailed && After.size() > First.size() && Allocation() < Before;
            const bool IsBefore = Size() == First.size() && (Allocation() == Before || IsUndone);
            const bool IsAfter = Size() == After.size() && Allocation() == AfterAllocation;
            /* the last unit is filled with zeros first, and the power may go before the rest */
            const bool IsBetween = Kind == Fault::PowerCut && After.size() > First.size() && Size() == UnitsOf(First.size()) * Unit;
            if (IsBetween)
            {
                std::vector<UCHAR> Filled = First;
                Filled.resize((size_t)Size());
                CheckData(Filled, "filled");
            }
            else if (Check(IsBefore || IsAfter, "size " + Hex(Size()) + ", allocation " + Hex(Allocation()) + " is neither before nor after"))
                CheckData(IsAfter ? After : First, "opened again");
            if (!Reached)
                Check(NT_SUCCESS(Status) && IsAfter, "not done without a fault");
            CheckVolume("opened again", Kind == Fault::Fails && !Reached);
            /* the file is still good for the same operation */
            Check(NT_SUCCESS(Allocate(Size())), "not trimmed");
            Unmount();
            if (!Reached)
                break;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    Image = std::string(argv[2]) + "/volume";
    Base = std::string(argv[2]) + "/base";
    Where = "preparation";
    Prepare(argv[1]);
    TestEmpty();
    TestReservationsTwice();
    for (bool Random : { false, true })
    {
        TestSizes(Random);
        TestOldData(Random);
        TestInOrder(Random);
        TestCompression(Random);
    }
    TestFullVolume();

    const std::vector<UCHAR> Small = Content(0x200, true), Large = Content(0x18000, true), None;
    /* the second unit of the large file takes 9 clusters, a unit without data all 16 */
    std::vector<UCHAR> Written = Large, Grown = Large;
    Written.resize(0x45000);
    Written.insert(Written.end(), Small.begin(), Small.end());
    Grown.resize(0x35123);
    TestFaults("reserve, small file", Small, 0, [] { return Allocate(0x80000); }, Small, 0x71000);
    TestFaults("reserve, empty file", None, 0, [] { return Allocate(0x80000); }, None, 0x80000);
    TestFaults("reserve, large file", Large, 0, [] { return Allocate(0x80000); }, Large, 0x79000);
    TestFaults("reserve more", Large, 0x40000, [] { return Allocate(0x80000); }, Large, 0x79000);
    TestFaults("reserve less", Large, 0x80000, [] { return Allocate(0x40000); }, Large, 0x39000);
    TestFaults("trim", Large, 0x80000, [] { return Allocate(0x18000); }, Large, 0x19000);
    TestFaults("write behind a gap", Large, 0x80000, [&] { return Put(File, 0x45000, Small); }, Written, 0x19000 + 0x1000 + 0x30000);
    TestFaults("larger end of file", Large, 0x80000, [] { return End(0x35123); }, Grown, 0x1A000);
    TestFaults("end of file at 0", Large, 0x80000, [] { return End(0); }, None, 0);
    std::printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
