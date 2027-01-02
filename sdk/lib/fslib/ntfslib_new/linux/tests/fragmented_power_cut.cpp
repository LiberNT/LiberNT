/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files whose run list spans several file records survive a power cut and a failed write at every write
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <ntfs_linux.h>

typedef std::vector<UCHAR> Bytes;

static const ULONG Cluster = 4096, RecordSize = 1024, SectorSize = 512;
static const UCHAR Old = 0xA5;

static std::string ImagePath, Where;
static unsigned Checks, Failures;
static bool Verbose;
static PNtfsVolume Volume;

struct DiskWrite { ULONGLONG Position; Bytes Data; };
static std::vector<DiskWrite> *Recorder;
static unsigned Writes, FailAt;

extern "C" NTSTATUS __real_NtfsWriteVolumeContext(void *, ULONG, ULONGLONG, ULONG, PUCHAR);
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position, ULONG Length, PUCHAR Data)
{
    if (Recorder)
        Recorder->push_back({ Position, Bytes(Data, Data + Length) });
    if (++Writes == FailAt)
        return STATUS_INVALID_DEVICE_STATE;
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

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

static NTSTATUS LastStatus;
static bool Good(NTSTATUS Status) { LastStatus = Status; return NT_SUCCESS(Status); }

static void Need(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::printf("%s: %s, the test cannot go on (last status %#x)\n", Where.c_str(), Message, (unsigned)LastStatus);
        std::exit(1);
    }
}

static std::string Hex(ULONGLONG Value)
{
    char Text[24];
    std::snprintf(Text, sizeof(Text), "%#llx", (unsigned long long)Value);
    return Text;
}

template <typename T> static T Get(const UCHAR *Data)
{
    T Value;
    std::memcpy(&Value, Data, sizeof(Value));
    return Value;
}

/* The volume as it is on the disk, read without the library. */
struct Disk
{
    struct Run { ULONGLONG Vcn, Lcn, Length; bool Sparse; };
    struct Piece { ULONG Type; std::u16string Name; ULONGLONG FirstVcn, LastVcn; ULONG Record; std::vector<Run> Runs; Bytes Value; };

    const Bytes &Image;
    std::vector<ULONGLONG> MftClusters;
    std::vector<std::string> Faults;
    std::vector<USHORT> Owned;
    unsigned Lost = 0, Orphans = 0, Torn = 0;

    explicit Disk(const Bytes &Source) : Image(Source), Owned(Source.size() / Cluster) { Walk(); }

    static std::vector<Run> Decode(const UCHAR *Attribute)
    {
        std::vector<Run> Runs;
        const UCHAR *Cursor = Attribute + Get<USHORT>(Attribute + 0x20), *End = Attribute + Get<ULONG>(Attribute + 4);
        ULONGLONG Vcn = Get<ULONGLONG>(Attribute + 0x10);
        LONGLONG Lcn = 0;
        while (Cursor < End && *Cursor)
        {
            const unsigned Sizes = *Cursor & 15, Places = *Cursor >> 4;
            ULONGLONG Length = 0;
            LONGLONG Step = 0;
            ++Cursor;
            for (unsigned Index = 0; Index < Sizes; ++Index)
                Length |= (ULONGLONG)Cursor[Index] << (8 * Index);
            Cursor += Sizes;
            for (unsigned Index = 0; Index < Places; ++Index)
                Step |= (LONGLONG)((ULONGLONG)Cursor[Index] << (8 * Index));
            if (Places && Places < 8 && (Cursor[Places - 1] & 0x80))
                Step -= (LONGLONG)(1ull << (8 * Places));
            Cursor += Places;
            Lcn += Step;
            Runs.push_back({ Vcn, (ULONGLONG)Lcn, Length, Places == 0 });
            Vcn += Length;
        }
        return Runs;
    }

    bool Record(ULONG Number, Bytes &Data) const
    {
        const ULONGLONG Offset = (ULONGLONG)Number * RecordSize;
        if (Offset / Cluster >= MftClusters.size())
            return false;
        const UCHAR *Source = &Image[MftClusters[Offset / Cluster] * Cluster + Offset % Cluster];
        Data.assign(Source, Source + RecordSize);
        if (std::memcmp(Data.data(), "FILE", 4))
            return false;
        const USHORT Array = Get<USHORT>(&Data[4]);
        for (ULONG Sector = 1; Sector <= RecordSize / SectorSize; ++Sector)
        {
            UCHAR *Tail = &Data[Sector * SectorSize - 2];
            if (std::memcmp(Tail, &Data[Array], 2))
                return false;
            std::memcpy(Tail, &Data[Array + 2 * Sector], 2);
        }
        return true;
    }

    template <typename Visitor> static void Attributes(const Bytes &Data, Visitor Visit)
    {
        ULONG Offset = Get<USHORT>(&Data[0x14]);
        while (Offset + 8 <= RecordSize && Get<ULONG>(&Data[Offset]) != 0xFFFFFFFF)
        {
            const ULONG Length = Get<ULONG>(&Data[Offset + 4]);
            if (Length < 0x18 || Offset + Length > RecordSize)
                return;
            Visit(&Data[Offset]);
            Offset += Length;
        }
    }

    static Piece Describe(const UCHAR *Attribute, ULONG Number)
    {
        Piece Result = { Get<ULONG>(Attribute), {}, 0, 0, Number, {}, {} };
        for (unsigned Index = 0; Index < Attribute[9]; ++Index)
            Result.Name += (char16_t)Get<USHORT>(Attribute + Get<USHORT>(Attribute + 10) + 2 * Index);
        if (Attribute[8])
        {
            Result.FirstVcn = Get<ULONGLONG>(Attribute + 0x10);
            Result.LastVcn = Get<ULONGLONG>(Attribute + 0x18);
            Result.Runs = Decode(Attribute);
        }
        else
        {
            const UCHAR *Value = Attribute + Get<USHORT>(Attribute + 0x14);
            Result.Value.assign(Value, Value + Get<ULONG>(Attribute + 0x10));
        }
        return Result;
    }

    void Fault(const std::string &Text) { Faults.push_back(Text); }

    void Claim(ULONG Number, const Piece &Part)
    {
        for (const Run &Current : Part.Runs)
        {
            if (Current.Sparse)
                continue;
            for (ULONGLONG Index = Current.Lcn; Index < Current.Lcn + Current.Length; ++Index)
            {
                if (Index >= Owned.size())
                    return Fault("file " + std::to_string(Number) + " has clusters outside of the volume");
                if (Owned[Index])
                    return Fault("files " + std::to_string(Owned[Index] - 1) + " and " + std::to_string(Number) + " share cluster " + Hex(Index));
                Owned[Index] = (USHORT)(Number + 1);
            }
        }
    }

    Bytes ReadRuns(const std::vector<Run> &Runs, ULONGLONG Length) const
    {
        Bytes Data;
        for (const Run &Current : Runs)
            for (ULONGLONG Index = 0; Index < Current.Length && Data.size() < Length; ++Index)
            {
                if (Current.Lcn + Index >= Owned.size())
                    return Data;
                Data.insert(Data.end(), &Image[(Current.Lcn + Index) * Cluster], &Image[(Current.Lcn + Index) * Cluster] + Cluster);
            }
        Data.resize((size_t)Length);
        return Data;
    }

    /* Windows 11 does not list the names behind an index block that has none, and chkdsk calls it an error */
    void IndexNode(ULONG Number, const UCHAR *Header, size_t Space, const Bytes &Blocks, unsigned Level, unsigned &Leaves, std::set<ULONGLONG> &Seen)
    {
        const std::string Name = "the index of file " + std::to_string(Number);
        const ULONG End = Get<ULONG>(Header + 4);
        unsigned Names = 0;
        for (ULONG Offset = Get<ULONG>(Header); Offset + 0x10 <= End && End <= Space;)
        {
            const UCHAR *Entry = Header + Offset;
            const USHORT Length = Get<USHORT>(Entry + 8), Flags = Get<USHORT>(Entry + 12);
            if (Length < 0x10 || Offset + Length > End)
                break;
            if (Flags & 1)
            {
                const ULONGLONG Block = Get<ULONGLONG>(Entry + Length - 8);
                if (Block * Cluster + Cluster > Blocks.size() || std::memcmp(&Blocks[Block * Cluster], "INDX", 4) || !Seen.insert(Block).second)
                    return Fault(Name + " links to block " + Hex(Block));
                Bytes Child(&Blocks[Block * Cluster], &Blocks[Block * Cluster] + Cluster);
                for (ULONG Sector = 1; Sector <= Cluster / SectorSize; ++Sector)
                    std::memcpy(&Child[Sector * SectorSize - 2], &Child[Get<USHORT>(&Child[4]) + 2 * Sector], 2);
                IndexNode(Number, &Child[0x18], Cluster - 0x18, Blocks, Level + 1, Leaves, Seen);
            }
            else if (!Leaves)
                Leaves = Level;
            else if (Leaves != Level)
                return Fault(Name + " has names of the last level on level " + std::to_string(Level) + " and on " + std::to_string(Leaves));
            if (Flags & 2)
                return Names || Level == 1 ? void() : Fault(Name + " has a block without a name on level " + std::to_string(Level));
            ++Names;
            Offset += Length;
        }
        Fault(Name + " has a broken block");
    }

    /* every attribute of a file, through its attribute list */
    std::vector<Piece> File(ULONG Number, const Bytes &Base, std::set<ULONG> *Used)
    {
        std::vector<Piece> Pieces;
        Bytes List;
        bool Listed = false;
        Attributes(Base, [&](const UCHAR *Attribute)
        {
            if (Get<ULONG>(Attribute) != TypeAttributeList)
                return;
            Listed = true;
            if (Attribute[8])
            {
                Pieces.push_back(Describe(Attribute, Number));
                List = ReadRuns(Pieces.back().Runs, Get<ULONGLONG>(Attribute + 0x30));
            }
            else
            {
                const UCHAR *Data = Attribute + Get<USHORT>(Attribute + 0x14);
                List.assign(Data, Data + Get<ULONG>(Attribute + 0x10));
            }
        });
        if (!Listed)
        {
            Attributes(Base, [&](const UCHAR *Attribute) { Pieces.push_back(Describe(Attribute, Number)); });
            return Pieces;
        }
        const ULONGLONG Reference = Number | (ULONGLONG)Get<USHORT>(&Base[0x10]) << 48;
        for (size_t Offset = 0; Offset < List.size();)
        {
            const USHORT Length = Offset + 0x1A <= List.size() ? Get<USHORT>(&List[Offset + 4]) : 0;
            if (Length < 0x1A || Offset + Length > List.size())
            {
                Fault("file " + std::to_string(Number) + " has a broken attribute list");
                return Pieces;
            }
            const ULONG Type = Get<ULONG>(&List[Offset]);
            const ULONGLONG FirstVcn = Get<ULONGLONG>(&List[Offset + 8]), Owner = Get<ULONGLONG>(&List[Offset + 0x10]);
            const USHORT Id = Get<USHORT>(&List[Offset + 0x18]);
            const ULONG OwnerNumber = (ULONG)Owner;
            Bytes Extension;
            const Bytes *Source = &Base;
            bool Found = false;
            Offset += Length;
            if (OwnerNumber != Number)
            {
                if (!Record(OwnerNumber, Extension) || !(Get<USHORT>(&Extension[0x16]) & 1) || Get<USHORT>(&Extension[0x10]) != Owner >> 48 ||
                    Get<ULONGLONG>(&Extension[0x20]) != Reference)
                {
                    Fault("file " + std::to_string(Number) + " lists record " + std::to_string(OwnerNumber) + ", which is not part of it");
                    continue;
                }
                Source = &Extension;
                if (Used)
                    Used->insert(OwnerNumber);
            }
            Attributes(*Source, [&](const UCHAR *Attribute)
            {
                if (Found || Get<ULONG>(Attribute) != Type || Get<USHORT>(Attribute + 0x0E) != Id)
                    return;
                Piece Part = Describe(Attribute, OwnerNumber);
                if (Part.FirstVcn != FirstVcn)
                    return;
                Found = true;
                Pieces.push_back(Part);
            });
            if (!Found)
                Fault("file " + std::to_string(Number) + " lists an attribute at " + Hex(FirstVcn) + " that record " + std::to_string(OwnerNumber) + " does not have");
        }
        return Pieces;
    }

    void Walk()
    {
        const ULONGLONG MftStart = Get<ULONGLONG>(&Image[0x30]) * Cluster;
        Bytes Data;
        MftClusters.push_back(MftStart / Cluster);
        Need(Record(0, Data), "read the record of $MFT");
        MftClusters.clear();
        Attributes(Data, [&](const UCHAR *Attribute)
        {
            if (Get<ULONG>(Attribute) == TypeData && Attribute[8])
                for (const Run &Current : Decode(Attribute))
                    for (ULONGLONG Index = 0; Index < Current.Length; ++Index)
                        MftClusters.push_back(Current.Lcn + Index);
        });
        std::set<ULONG> Used, Extensions;
        std::vector<UCHAR> Bitmap;
        const ULONG Count = (ULONG)(MftClusters.size() * Cluster / RecordSize);
        for (ULONG Number = 0; Number < Count; ++Number)
        {
            if (!Record(Number, Data))
            {
                const ULONGLONG Offset = (ULONGLONG)Number * RecordSize;
                if (!std::memcmp(&Image[MftClusters[Offset / Cluster] * Cluster + Offset % Cluster], "FILE", 4))
                    ++Torn;
                continue;
            }
            if (!(Get<USHORT>(&Data[0x16]) & 1))
                continue;
            if (Get<ULONGLONG>(&Data[0x20]))
            {
                Extensions.insert(Number);
                continue;
            }
            std::map<std::pair<ULONG, std::u16string>, ULONGLONG> Next;
            Bytes Root, Blocks;
            for (const Piece &Part : File(Number, Data, &Used))
            {
                if (Part.Name == u"$I30" && Part.Type == TypeIndexRoot)
                    Root = Part.Value;
                if (Part.Name == u"$I30" && Part.Type == TypeIndexAllocation)
                {
                    const Bytes More = ReadRuns(Part.Runs, (Part.LastVcn + 1 - Part.FirstVcn) * Cluster);
                    Blocks.insert(Blocks.end(), More.begin(), More.end());
                }
                if (Number == 8 && !Part.Name.empty())
                    continue;
                Claim(Number, Part);
                if (Part.Runs.empty())
                    continue;
                ULONGLONG &Expected = Next[{ Part.Type, Part.Name }];
                if (Part.FirstVcn != Expected)
                    Fault("file " + std::to_string(Number) + " has a piece at " + Hex(Part.FirstVcn) + ", expected at " + Hex(Expected));
                Expected = Part.LastVcn + 1;
                if (Number == 6 && Part.Type == TypeData)
                    Bitmap = ReadRuns(Part.Runs, Owned.size() / 8);
            }
            if (Root.size() > 0x20)
            {
                unsigned Leaves = 0;
                std::set<ULONGLONG> Seen;
                IndexNode(Number, &Root[0x10], Root.size() - 0x10, Blocks, 1, Leaves, Seen);
            }
        }
        for (ULONG Number : Extensions)
            Orphans += !Used.count(Number);
        Need(!Bitmap.empty(), "read the bitmap");
        for (size_t Index = 0; Index / 8 < Bitmap.size(); ++Index)
        {
            const bool Taken = Bitmap[Index / 8] >> (Index % 8) & 1;
            if (Owned[Index] && !Taken)
                Fault("cluster " + Hex(Index) + " of file " + std::to_string(Owned[Index] - 1) + " is marked as free");
            Lost += Taken && !Owned[Index];
        }
    }

    std::string Target(ULONGLONG Position) const
    {
        for (size_t Index = 0; Index < MftClusters.size(); ++Index)
            if (Position / Cluster == MftClusters[Index])
                return "record " + std::to_string((Index * Cluster + Position % Cluster) / RecordSize);
        if (Position / Cluster < Owned.size() && Owned[Position / Cluster])
            return "file " + std::to_string(Owned[Position / Cluster] - 1);
        return "free cluster";
    }
};

static Bytes ReadImage()
{
    std::ifstream Source(ImagePath, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(Source), {});
}

static void WriteImage(const Bytes &Data)
{
    std::ofstream(ImagePath, std::ios::binary | std::ios::trunc).write((const char *)Data.data(), (std::streamsize)Data.size());
}

static bool Mount(bool ReadOnly)
{
    ULONG Sector;
    Need(NT_SUCCESS(ReadOnly ? NtfsDiskInitializeLinux(ImagePath.c_str(), &Sector) : NtfsDiskInitializeLinuxWritable(ImagePath.c_str(), &Sector)), "open the image");
    NtfsSetReadOnlyMode(ReadOnly);
    return NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume));
}

static void Unmount()
{
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static PNtfsFileRecord Lookup(const std::u16string &Path)
{
    std::vector<WCHAR> Query(Path.begin(), Path.end());
    PNtfsFileRecord Record = nullptr;
    Query.push_back(0);
    return NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)) ? Record : nullptr;
}

static NTSTATUS Create(const std::u16string &Parent, const std::u16string &Name, bool Directory = false)
{
    PNtfsFileRecord Folder = Lookup(Parent), Record = nullptr;
    std::vector<WCHAR> Leaf(Name.begin(), Name.end());
    Leaf.push_back(0);
    Need(Folder != nullptr, "find a folder");
    const NTSTATUS Status = NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Folder, Leaf.data(), (ULONG)Name.size(), Directory, 0, FALSE, nullptr, 0, &Record);
    if (NT_SUCCESS(Status))
        NtfsFileRecordDestroy(Record);
    NtfsFileRecordDestroy(Folder);
    return Status;
}

static NTSTATUS Delete(const std::u16string &Path)
{
    std::vector<WCHAR> Query(Path.begin(), Path.end());
    return NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Query.data(), (ULONG)Query.size(), FALSE);
}

static WCHAR StreamBuffer[16];
static PWSTR Stream(const std::u16string &Name)
{
    std::memset(StreamBuffer, 0, sizeof(StreamBuffer));
    for (size_t Index = 0; Index < Name.size(); ++Index)
        StreamBuffer[Index] = Name[Index];
    return Name.empty() ? nullptr : StreamBuffer;
}

static NTSTATUS Put(PNtfsFileRecord File, const std::u16string &Name, ULONGLONG Offset, Bytes Data)
{
    ULONG Length = (ULONG)Data.size();
    LARGE_INTEGER Position;
    Position.QuadPart = (LONGLONG)Offset;
    const NTSTATUS Status = NtfsFileRecordWriteFileData(File, TypeData, Stream(Name), Data.data(), &Length, &Position);
    return NT_SUCCESS(Status) && Length != Data.size() ? STATUS_END_OF_FILE : Status;
}

static bool Read(PNtfsFileRecord File, const std::u16string &Name, Bytes &Data)
{
    PAttribute Attribute = NtfsFileRecordGetAttribute(File, TypeData, Stream(Name));
    if (!Attribute)
        return false;
    ULONG Length = (ULONG)(Attribute->IsNonResident ? Attribute->NonResident.DataSize : Attribute->Resident.DataLength);
    Data.assign(Length, 0x77);
    return Length == 0 || NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, Stream(Name), Data.data(), &Length, 0));
}

static Bytes Content(ULONG Size, bool Random, ULONG Seed = 7)
{
    Bytes Data(Size);
    for (ULONG Index = 0; Index < Size; ++Index)
    {
        Seed = Seed * 1103515245 + 12345;
        Data[Index] = Random ? (UCHAR)((Seed >> 16) | 1) : (UCHAR)(Index / 512 + 1);
    }
    return Data;
}

static LONGLONG FreeClusters()
{
    LARGE_INTEGER Free;
    Need(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Free)), "count the free clusters");
    return Free.QuadPart;
}

static std::u16string Number(unsigned Value)
{
    std::u16string Name;
    for (unsigned Digit = 1000; Digit; Digit /= 10)
        Name += (char16_t)(u'0' + Value / Digit % 10);
    return Name;
}

/* every second cluster of the volume is free, with old data in it */
static Bytes Prepare(const char *Formatted, unsigned Records)
{
    {
        std::ifstream Source(Formatted, std::ios::binary);
        std::ofstream(ImagePath, std::ios::binary | std::ios::trunc) << Source.rdbuf();
    }
    Need(Mount(false), "mount the volume");
    /* $MFT cannot grow once the free space is in pieces, so it does that now */
    Need(NT_SUCCESS(Create(u"\\", u"names", true)), "create a folder");
    for (unsigned Index = 0; Index < Records; ++Index)
        Need(NT_SUCCESS(Create(u"\\names", Number(Index))), "create a file");
    for (unsigned Index = 0; Index < Records; ++Index)
        Need(NT_SUCCESS(Delete(u"\\names\\" + Number(Index))), "delete a file");
    Need(NT_SUCCESS(Create(u"\\", u"filler")) && NT_SUCCESS(Create(u"\\", u"other")), "create the fillers");
    PNtfsFileRecord Filler = Lookup(u"\\filler"), Other = Lookup(u"\\other");
    ULONGLONG End = 0;
    while (FreeClusters() > 40)
    {
        if (!NT_SUCCESS(NtfsFileRecordSetFileAllocationSize(Filler, TypeData, nullptr, End + Cluster)) ||
            !NT_SUCCESS(NtfsFileRecordSetFileAllocationSize(Other, TypeData, nullptr, End + Cluster)))
            break;
        End += Cluster;
    }
    Need(End > 0x400000, "fill the volume");
    Need(NT_SUCCESS(Put(Filler, u"", 0, Bytes((size_t)End, Old))) && NT_SUCCESS(Put(Other, u"", 0, Bytes((size_t)End, Old))), "write the fillers");
    Need(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Filler, TypeData, nullptr, 0)) &&
         NT_SUCCESS(NtfsFileRecordSetFileAllocationSize(Filler, TypeData, nullptr, 0)), "empty a filler");
    NtfsFileRecordDestroy(Filler);
    NtfsFileRecordDestroy(Other);
    Unmount();
    return ReadImage();
}

static std::string Describe(const std::vector<std::string> &Faults)
{
    return Faults.empty() ? "" : Faults[0] + (Faults.size() > 1 ? " and " + std::to_string(Faults.size() - 1) + " more" : "");
}

struct Case
{
    std::string Name;
    std::u16string Path, Stream;
    std::function<void()> Setup;
    std::function<NTSTATUS()> Operation;
    /* the names that are there before and after, for an operation on a folder */
    std::vector<std::u16string> Kept;
};

/* each byte is the old or the new one, and the size lies between both */
static std::string Compare(const Bytes &Actual, const Bytes &Before, const Bytes &After)
{
    if (Actual.size() < std::min(Before.size(), After.size()) || Actual.size() > std::max(Before.size(), After.size()))
        return "size " + Hex(Actual.size());
    for (size_t Index = 0; Index < Actual.size(); ++Index)
        if (Actual[Index] != (Index < Before.size() ? Before[Index] : 0) && Actual[Index] != (Index < After.size() ? After[Index] : 0))
            return "byte " + Hex(Index) + " is " + Hex(Actual[Index]);
    return "";
}

struct Contents { bool Exists = false, Readable = false; Bytes Data; };

static Contents Look(const Case &Test)
{
    Contents Result;
    PNtfsFileRecord File = Lookup(Test.Path);
    if (!File)
        return Result;
    Result.Exists = !Test.Kept.empty() || NtfsFileRecordGetAttribute(File, TypeData, Stream(Test.Stream)) != nullptr;
    Result.Readable = !Test.Kept.empty() || Read(File, Test.Stream, Result.Data);
    NtfsFileRecordDestroy(File);
    return Result;
}

/* the files that nobody touched, through the library */
static void CheckOthers(const Case &Test)
{
    PNtfsFileRecord Other = Lookup(u"\\other");
    Bytes Data;
    if (Check(Other != nullptr, "the other file is gone"))
    {
        Check(Read(Other, u"", Data) && Data.size() > 0x400000 && Data == Bytes(Data.size(), Old), "the other file has changed");
        NtfsFileRecordDestroy(Other);
    }
    size_t Missing = 0;
    for (const std::u16string &Name : Test.Kept)
    {
        PNtfsFileRecord File = Lookup(Name);
        Missing += !File;
        if (File)
            NtfsFileRecordDestroy(File);
    }
    Check(Missing == 0, std::to_string(Missing) + " of " + std::to_string(Test.Kept.size()) + " files are gone from the folder");
}

static void CheckState(const Case &Test, const Contents &Before, const Contents &After, bool Damaged)
{
    if (!Check(Mount(true), "not mounted"))
        return;
    const Contents Now = Look(Test);
    if (!Damaged || Now.Readable)
    {
        if (!Now.Exists)
            Check(!Before.Exists || !After.Exists, "the file is gone");
        else if (Check(Now.Readable, "the file cannot be read"))
        {
            const std::string Wrong = After.Exists ? Compare(Now.Data, Before.Data, After.Data) : Now.Data == Before.Data ? "" : "it is not the old one";
            Check(Wrong.empty(), "the file is neither old nor new: " + Wrong);
        }
    }
    if (!Damaged)
        CheckOthers(Test);
    Unmount();
}

static void Run(const Case &Test, const Bytes &Prepared)
{
    std::vector<DiskWrite> Log;
    Where = Test.Name + ", preparation";
    WriteImage(Prepared);
    Need(Mount(false), "mount the volume");
    Test.Setup();
    Unmount();
    const Bytes Base = ReadImage();
    const Disk First(Base);
    Need(First.Faults.empty(), Describe(First.Faults).c_str());
    Need(First.Orphans == 0, "a record is lost before the operation");
    Need(Mount(false), "mount the volume again");
    const Contents Before = Look(Test);
    Recorder = &Log;
    const NTSTATUS Status = Test.Operation();
    Recorder = nullptr;
    Where = Test.Name + ", without a fault";
    Check(NT_SUCCESS(Status), "the operation failed with " + Hex((ULONG)Status));
    Unmount();
    const Bytes Finished = ReadImage();
    const Disk Last(Finished);
    Check(Last.Faults.empty(), Describe(Last.Faults));
    Check(Last.Orphans == 0 && Last.Lost == First.Lost, std::to_string(Last.Orphans) + " records and " + std::to_string((int)(Last.Lost - First.Lost)) + " clusters are lost");
    Need(Mount(true), "mount the volume again");
    const Contents After = Look(Test);
    Check(!After.Exists || After.Readable, "the file cannot be read");
    CheckOthers(Test);
    Unmount();

    /* the power goes after each write, and in the middle of each one */
    Bytes Image = Base;
    unsigned MostLost = 0, MostOrphans = 0, Series = 0;
    std::string LastTarget;
    for (size_t Index = 0; Index < Log.size(); ++Index)
    {
        const DiskWrite &Next = Log[Index];
        const std::string Target = Disk(Image).Target(Next.Position);
        if (Verbose)
            std::printf("%s: write %zu, %zu bytes to %s\n", Test.Name.c_str(), Index + 1, Next.Data.size(), Target.c_str());
        for (int Half = Next.Data.size() > SectorSize ? 0 : 1; Half < 2; ++Half)
        {
            const size_t Part = Half ? Next.Data.size() : SectorSize;
            std::memcpy(&Image[Next.Position], Next.Data.data(), Part);
            Where = Test.Name + (Half ? ", power gone after write " : ", power gone in write ") + std::to_string(Index + 1) + " (" + Target + ")";
            const Disk State(Image);
            /* the update sequence tells that a block is only half there, but no order of the writes can bring back the old one */
            const bool Damaged = !Half && (State.Torn > First.Torn || !std::memcmp(Next.Data.data(), "INDX", 4));
            if (!Damaged)
                Check(State.Faults.empty(), Describe(State.Faults));
            MostLost = std::max(MostLost, State.Lost - std::min(State.Lost, First.Lost));
            MostOrphans = std::max(MostOrphans, State.Orphans);
            const bool Repeated = Target == LastTarget && Target == "file 6" && ++Series % 16 != 0;
            if (!Repeated)
            {
                WriteImage(Image);
                CheckState(Test, Before, After, Damaged);
            }
            LastTarget = Target;
        }
    }
    Where = Test.Name;
    Check(Image == Finished, "the writes do not make up the finished volume");

    /* each write fails once, and all later ones work */
    unsigned Undone = 0, Done = 0;
    for (unsigned At = 1; At <= Log.size(); ++At)
    {
        const std::string Target = Disk(Base).Target(Log[At - 1].Position);
        if (Target == "file 6" && At > 1 && At < Log.size() && Disk(Base).Target(Log[At - 2].Position) == Target &&
            Disk(Base).Target(Log[At].Position) == Target && At % 16)
            continue;
        Where = Test.Name + ", write " + std::to_string(At) + " failed (" + Target + ")";
        WriteImage(Base);
        Need(Mount(false), "mount the volume again");
        Writes = 0;
        FailAt = At;
        const NTSTATUS Failed = Test.Operation();
        FailAt = 0;
        const Contents Live = Look(Test);
        Check(!Live.Exists || Live.Readable, "the open volume cannot read the file");
        Unmount();
        const Bytes Result = ReadImage();
        const Disk State(Result);
        Check(State.Faults.empty(), Describe(State.Faults));
        CheckState(Test, Before, After, false);
        Undone += !NT_SUCCESS(Failed);
        Done += NT_SUCCESS(Failed);
    }
    std::printf("%s: %zu writes, power cut: at most %u clusters and %u records without an owner; failed write: %u errors, %u done\n",
                Test.Name.c_str(), Log.size(), MostLost, MostOrphans, Undone, Done);
}

static void Fill(int Left)
{
    Need(NT_SUCCESS(Create(u"\\", u"rest")), "create the last file");
    for (ULONG Index = 0; FreeClusters() > Left; ++Index)
    {
        const std::u16string Name = u"rest" + std::u16string(1, (char16_t)(u'a' + Index / 26)) + std::u16string(1, (char16_t)(u'a' + Index % 26));
        PNtfsFileRecord Rest = nullptr;
        Need(Index < 600 && NT_SUCCESS(Create(u"\\", Name)) && (Rest = Lookup(u"\\" + Name)) != nullptr, "create a file that takes the rest");
        for (ULONGLONG Size = Cluster; FreeClusters() > Left && Size <= 200 * Cluster; Size += Cluster)
            if (!NT_SUCCESS(NtfsFileRecordSetFileAllocationSize(Rest, TypeData, nullptr, Size)))
                break;
        NtfsFileRecordDestroy(Rest);
    }
    Need(FreeClusters() == Left, "fill the volume");
}

/* the volume has only a few free clusters left, down to none: the operation works or leaves everything as it was */
static void RunFull(const Case &Test, const Bytes &Prepared)
{
    std::string Results;
    for (int Left = 6; Left >= 0; --Left)
    {
        Where = Test.Name + ", " + std::to_string(Left) + " clusters free";
        WriteImage(Prepared);
        Need(Mount(false), "mount the volume");
        Test.Setup();
        Fill(Left);
        Unmount();
        const Bytes Base = ReadImage();
        const Disk First(Base);
        Need(First.Faults.empty(), Describe(First.Faults).c_str());
        Need(Mount(false), "mount the volume again");
        const Contents Before = Look(Test);
        const NTSTATUS Status = Test.Operation();
        Unmount();
        const Bytes Finished = ReadImage();
        const Disk Last(Finished);
        Check(Last.Faults.empty(), Describe(Last.Faults));
        Check(Last.Orphans == First.Orphans && Last.Lost == First.Lost, std::to_string(Last.Orphans - First.Orphans) + " records and " + std::to_string((int)(Last.Lost - First.Lost)) + " clusters are lost");
        Results += " " + Hex((ULONG)Status);
        if (NT_SUCCESS(Status))
        {
            Need(Mount(true), "mount the volume again");
            const Contents Now = Look(Test);
            Check(!Now.Exists || Now.Readable, "the file cannot be read");
            CheckOthers(Test);
            Unmount();
        }
        else
        {
            Check(Status == STATUS_DISK_FULL, "the operation failed with " + Hex((ULONG)Status));
            CheckState(Test, Before, Before, false);
        }
    }
    std::printf("%s, 6 to 0 clusters free:%s\n", Test.Name.c_str(), Results.c_str());
}

/* the records that hold the pieces of a stream, the first one first */
static std::vector<ULONG> Holders(const std::u16string &Path, const std::u16string &Name, ULONG Type)
{
    PNtfsFileRecord File = Lookup(Path);
    Need(File != nullptr, "find the file");
    const ULONG Number = (ULONG)NtfsFileRecordGetNumber(File);
    NtfsFileRecordDestroy(File);
    const Bytes Image = ReadImage();
    Disk State(Image);
    Bytes Base;
    std::vector<ULONG> Result;
    Need(State.Record(Number, Base), "read the record of the file");
    for (const Disk::Piece &Part : State.File(Number, Base, nullptr))
        if (Part.Type == Type && Part.Name == Name)
            Result.push_back(Part.Record);
    if (Verbose)
    {
        std::printf("%s: file %u, pieces in", Where.c_str(), Number);
        for (ULONG Record : Result)
            std::printf(" %u", Record);
        std::printf("\n");
    }
    return Result;
}

enum Kind { Plain, Compressed, Sparse };

static void MakeFile(Kind Format, ULONG Size, unsigned Streams, const std::u16string &Name)
{
    Need(Good(Create(u"\\", u"file")), "create the file");
    PNtfsFileRecord File = Lookup(u"\\file");
    if (!Name.empty())
        Need(Good(NtfsFileRecordCreateNamedDataStream(File, Stream(Name))), "create the stream");
    if (Format == Compressed)
        Need(Good(NtfsFileRecordSetCompression(File, Stream(Name), TRUE)), "compress the file");
    if (Format == Sparse)
        Need(Good(NtfsFileRecordSetSparse(File, TypeData, Stream(Name), TRUE)), "make the file sparse");
    for (unsigned Index = 0; Index < Streams; ++Index)
    {
        const std::u16string Small = u"small" + std::u16string(1, (char16_t)(u'a' + Index));
        Need(Good(NtfsFileRecordCreateNamedDataStream(File, Stream(Small))) && Good(Put(File, Small, 0, Content(80, true, Index))), "create a stream");
    }
    const Bytes All = Content(Size, true);
    for (ULONG Offset = 0; Offset < Size; Offset += 0x10000)
        Need(Good(Put(File, Name, Offset, Bytes(All.begin() + Offset, All.begin() + std::min(Offset + 0x10000, Size)))), "write the file");
    NtfsFileRecordDestroy(File);
}

static NTSTATUS WithFile(const std::function<NTSTATUS(PNtfsFileRecord)> &Action)
{
    PNtfsFileRecord File = Lookup(u"\\file");
    if (!File)
        return STATUS_NOT_FOUND;
    const NTSTATUS Status = Action(File);
    NtfsFileRecordDestroy(File);
    return Status;
}

static std::vector<Case> FileCases()
{
    std::vector<Case> Cases;
    static const char *const Kinds[] = { "plain", "compressed", "sparse" };
    static const ULONG Size = 0x150000;
    for (Kind Format : { Plain, Compressed, Sparse })
    for (int Place = 0; Place < 2; ++Place)
    {
        /* a compressed stream cannot have its runs in more than one record beside other streams */
        if (Format == Compressed && Place)
            continue;
        const std::u16string Name = Place ? u"stream" : u"";
        const std::string Prefix = std::string(Kinds[Format]) + (Place ? " stream" : " file");
        const auto Setup = [=]
        {
            MakeFile(Format, Size, Place ? 9 : 0, Name);
            const std::vector<ULONG> Records = Holders(u"\\file", Name, TypeData);
            Need(Records.size() > 1, "spread the runs over several records");
            Need(!Place || Records[0] != Holders(u"\\file", u"smalla", TypeData)[0], "put the first piece into a record of its own");
        };
        const auto Add = [&](const char *What, const std::function<NTSTATUS(PNtfsFileRecord)> &Action)
        {
            Cases.push_back({ Prefix + ", " + What, u"\\file", Name, Setup, [=] { return WithFile(Action); }, {} });
        };
        Add("longer", [=](PNtfsFileRecord File) { return Put(File, Name, Size, Content(0x18000, true, 3)); });
        Add("end of file moved up", [=](PNtfsFileRecord File) { return NtfsFileRecordSetFileDataSize(File, TypeData, Stream(Name), Size + 0x14000); });
        Add("cut", [=](PNtfsFileRecord File) { return NtfsFileRecordSetFileDataSize(File, TypeData, Stream(Name), 0xA3000); });
        Add("cut to one record", [=](PNtfsFileRecord File) { return NtfsFileRecordSetFileDataSize(File, TypeData, Stream(Name), 0x5000); });
        Add("cut to nothing", [=](PNtfsFileRecord File) { return NtfsFileRecordSetFileDataSize(File, TypeData, Stream(Name), 0); });
        if (Format == Plain)
            Add("more space", [=](PNtfsFileRecord File) { return NtfsFileRecordSetFileAllocationSize(File, TypeData, Stream(Name), Size + 0x20000); });
        if (Format == Compressed)
            Add("written over", [=](PNtfsFileRecord File) { return Put(File, Name, 0x20000, Content(0x20000, false)); });
        if (Place)
            Add("stream deleted", [=](PNtfsFileRecord File) { return NtfsFileRecordDeleteNamedDataStream(File, Stream(Name)); });
        else
            Cases.push_back({ Prefix + ", deleted", u"\\file", Name, Setup, [] { return Delete(u"\\file"); }, {} });
    }
    /* the write that needs a second record for the first time */
    Cases.push_back({ "plain file, first list", u"\\file", u"", [] { MakeFile(Plain, 0x50000, 0, u""); Need(Holders(u"\\file", u"", TypeData).size() == 1, "keep the runs in one record"); },
                      [] { return WithFile([](PNtfsFileRecord File) { return Put(File, u"", 0x50000, Content(0xA0000, true, 3)); }); }, {} });
    Cases.push_back({ "plain file, new stream", u"\\file", u"", [] { MakeFile(Plain, Size, 0, u""); },
                      [] { return WithFile([](PNtfsFileRecord File) { return NtfsFileRecordCreateNamedDataStream(File, Stream(u"added")); }); }, {} });
    return Cases;
}

static std::u16string Entry(unsigned Index)
{
    return u"\\folder\\" + Number(Index) + std::u16string(196, u'n');
}

/* a folder with an index in several records, right before a file that makes the index larger */
static std::vector<Case> FolderCases(const Bytes &Prepared, Bytes &Folder)
{
    std::vector<std::u16string> Names;
    Where = "folder, preparation";
    WriteImage(Prepared);
    Need(Mount(false), "mount the volume");
    Need(Good(Create(u"\\", u"folder", true)), "create the folder");
    Bytes Previous;
    for (unsigned Index = 0;; ++Index)
    {
        Need(Index < 3000, "the index stays in one record");
        const bool Look = Index % 32 == 0;
        if (Look && Holders(u"\\folder", u"$I30", TypeIndexAllocation).size() > 2)
            break;
        Need(Good(Create(u"\\folder", Entry(Index).substr(8))), "create a file in the folder");
        Names.push_back(Entry(Index));
    }
    std::printf("folder: %zu files\n", Names.size());
    Unmount();
    Folder = ReadImage();
    std::vector<Case> Cases;
    const unsigned Count = (unsigned)Names.size();
    Cases.push_back({ "folder, 12 files more", u"\\folder", u"", [] {}, [=]
    {
        NTSTATUS Status = STATUS_SUCCESS;
        for (unsigned Index = 0; Index < 12 && NT_SUCCESS(Status); ++Index)
            Status = Create(u"\\folder", Entry(Count + Index).substr(8));
        return Status;
    }, Names });
    std::vector<std::u16string> Rest(Names.begin(), Names.end() - 12);
    Cases.push_back({ "folder, 12 files deleted", u"\\folder", u"", [] {}, [=]
    {
        NTSTATUS Status = STATUS_SUCCESS;
        for (unsigned Index = 0; Index < 12 && NT_SUCCESS(Status); ++Index)
            Status = Delete(Entry(Count - 1 - Index));
        return Status;
    }, Rest });
    std::vector<std::u16string> Scattered, Others;
    for (unsigned Index = 0; Index < Count; ++Index)
        (Index % 61 == 17 ? Scattered : Others).push_back(Names[Index]);
    Cases.push_back({ "folder, scattered files deleted", u"\\folder", u"", [] {}, [=]
    {
        NTSTATUS Status = STATUS_SUCCESS;
        for (size_t Index = 0; Index < Scattered.size() && NT_SUCCESS(Status); ++Index)
            Status = Delete(Scattered[Index]);
        return Status;
    }, Others });
    return Cases;
}

/* a folder whose index has three levels, with long and short names, that loses most of them */
static std::vector<Case> ShrinkingFolderCases(bool NoSpace)
{
    std::vector<Case> Cases;
    static const unsigned Count = 96;
    const auto Name = [](unsigned Index) { return Number(Index) + std::u16string(Index % 5 == 2 ? 20 : 170 + Index * 37 % 80, u'n'); };
    const auto Add = [&](unsigned Left, const char *What, const std::function<unsigned(unsigned)> &Order)
    {
        std::vector<std::u16string> Kept;
        for (unsigned Index = Count - Left; Index < Count; ++Index)
            Kept.push_back(u"\\folder\\" + Name(Order(Index)));
        Cases.push_back({ "shrinking folder, " + std::to_string(Left) + " left, " + What + (NoSpace ? ", no space" : ""), u"\\folder", u"", [=]
        {
            Need(Good(Create(u"\\", u"folder", true)), "create the folder");
            for (unsigned Index = 0; Index < Count; ++Index)
                Need(Good(Create(u"\\folder", Name(Index * 35 % Count))), "create a file in the folder");
            for (unsigned Index = 0; Index < Count - Left - 24; ++Index)
                Need(Good(Delete(u"\\folder\\" + Name(Order(Index)))), "delete a file of the folder");
            if (NoSpace)
                Fill(0);
        }, [=]
        {
            NTSTATUS Status = STATUS_SUCCESS;
            for (unsigned Index = Count - Left - 24; Index < Count - Left && NT_SUCCESS(Status); ++Index)
                Status = Delete(u"\\folder\\" + Name(Order(Index)));
            return Status;
        }, Kept });
    };
    for (unsigned Left : { 72, 36, 12, 1 })
    {
        Add(Left, "first names", [](unsigned Index) { return Index; });
        Add(Left, "last names", [](unsigned Index) { return Count - 1 - Index; });
        Add(Left, "scattered names", [](unsigned Index) { return Index * 61 % Count; });
        Add(Left, "every second name first", [](unsigned Index) { return Index < Count / 2 ? 2 * Index + 1 : 2 * Index - Count; });
    }
    return Cases;
}

/* a folder with two index blocks and one short name between them in the root, which has no room for a long one, on a volume without a free cluster */
static std::vector<Case> SmallFolderCases()
{
    std::vector<Case> Cases;
    static const std::u16string Folder = u"folder" + std::u16string(40, u'n');
    const auto Add = [&](const char *What, unsigned Count, const std::map<unsigned, unsigned> &Lengths, const std::vector<unsigned> &First, unsigned Last)
    {
        const auto Name = [=](unsigned Index) { return Number(Index) + std::u16string(Lengths.count(Index) ? Lengths.at(Index) : 215, u'n'); };
        std::vector<std::u16string> Kept;
        for (unsigned Index = 0; Index < Count; ++Index)
            if (std::find(First.begin(), First.end(), Index) == First.end() && Index != Last)
                Kept.push_back(u"\\" + Folder + u"\\" + Name(Index));
        Cases.push_back({ std::string("small folder, ") + What + ", no space", u"\\" + Folder, u"", [=]
        {
            Need(Good(Create(u"\\", Folder, true)), "create the folder");
            for (unsigned Index = 0; Index < Count; ++Index)
                Need(Good(Create(u"\\" + Folder, Name(Index))), "create a file in the folder");
            for (unsigned Index : First)
                Need(Good(Delete(u"\\" + Folder + u"\\" + Name(Index))), "delete a file of the folder");
            Fill(0);
        }, [=]
        {
            return Delete(u"\\" + Folder + u"\\" + Name(Last));
        }, Kept });
    };
    /* the ninth name splits the first block at name 4 */
    Add("the name in the root goes and a later one takes its place", 9, { { 4, 4 }, { 1, 99 }, { 6, 95 } }, {}, 4);
    Add("the name in the root goes and an earlier one takes its place", 9, { { 4, 4 }, { 1, 95 }, { 6, 99 } }, {}, 4);
    Add("the name in the root goes and no other one fits there", 9, { { 4, 4 } }, {}, 4);
    Add("the first block loses its last name", 9, { { 4, 4 } }, { 0, 1, 2 }, 3);
    Add("the first block loses its last name and the second one is full", 12, { { 4, 4 }, { 7, 95 } }, { 0, 1, 2 }, 3);
    Add("the first block loses its last name and no other one fits in the root", 12, { { 4, 4 } }, { 0, 1, 2 }, 3);
    Add("the second block loses its last name", 9, { { 4, 4 } }, { 8, 7, 6 }, 5);
    return Cases;
}

/* the first index block of a folder that has its attributes in several records, with more and less room in the first one */
static std::vector<Case> NewFolderCases()
{
    std::vector<Case> Cases;
    const auto Long = [](unsigned Index) { return Number(Index) + std::u16string(90, u'n'); };
    for (unsigned Streams = 0; Streams <= 16; Streams += 2)
    {
        const std::vector<std::u16string> Names = { u"\\folder\\first", u"\\folder\\second" };
        Cases.push_back({ "new folder, " + std::to_string(Streams) + " streams", u"\\folder", u"", [=]
        {
            Need(Good(Create(u"\\", u"folder", true)), "create the folder");
            Need(Good(Create(u"\\folder", u"first")) && Good(Create(u"\\folder", u"second")), "create the first files");
            for (unsigned Index = 0; Index < Streams; ++Index)
            {
                PNtfsFileRecord File = Lookup(u"\\folder");
                Need(File && Good(NtfsFileRecordCreateNamedDataStream(File, Stream(std::u16string(u"s") + (char16_t)(u'a' + Index)))), "add a stream to the folder");
                NtfsFileRecordDestroy(File);
            }
            Need(Holders(u"\\folder", u"$I30", TypeIndexAllocation).empty(), "keep the index in the record");
        }, [=]
        {
            NTSTATUS Status = STATUS_SUCCESS;
            for (unsigned Index = 0; Index < 6 && NT_SUCCESS(Status); ++Index)
                Status = Create(u"\\folder", Long(Index));
            return Status;
        }, Names });
    }
    return Cases;
}

int main(int argc, char **argv)
{
    if (argc < 4)
        return 2;
    ImagePath = std::string(argv[2]) + "/volume";
    std::string Group = argv[3];
    const std::string Only = argc > 4 ? argv[4] : "";
    const bool Full = Group.compare(0, 5, "full ") == 0;
    if (Full)
        Group.erase(0, 5);
    Verbose = std::getenv("VERBOSE") != nullptr;
    Where = "preparation";
    Bytes Prepared = Prepare(argv[1], Group == "folder" ? 3000 : 0);
    std::vector<Case> Cases;
    if (Group == "folder")
    {
        Bytes Folder;
        Cases = FolderCases(Prepared, Folder);
        Prepared = Folder;
    }
    else if (Group == "new folder")
    {
        Cases = NewFolderCases();
    }
    else if (Group == "small folder no space")
    {
        Cases = SmallFolderCases();
    }
    else if (Group.compare(0, 16, "shrinking folder") == 0)
    {
        const bool NoSpace = Group.size() > 9 && Group.compare(Group.size() - 9, 9, " no space") == 0;
        for (const Case &Test : ShrinkingFolderCases(NoSpace))
            if (Group.size() == 16 || Test.Name.find(Group.substr(16, Group.find(" left") - 11)) != std::string::npos)
                Cases.push_back(Test);
    }
    else
    {
        for (const Case &Test : FileCases())
            if (Test.Name.compare(0, Group.size(), Group) == 0)
                Cases.push_back(Test);
    }
    Need(!Cases.empty(), "find the cases");
    for (const Case &Test : Cases)
        if (Only.empty() || Test.Name.find(Only) != std::string::npos)
            (Full ? RunFull : Run)(Test, Prepared);
    std::printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
