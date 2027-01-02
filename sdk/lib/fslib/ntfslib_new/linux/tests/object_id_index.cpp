/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks that removing object identifiers keeps the data of the others in the index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <ntfs_linux.h>

typedef std::vector<UCHAR> Bytes;
typedef std::map<ULONG, ULONGLONG> Entries;

static_assert(sizeof(ObjectIdEx) == 64, "identifier and 48 bytes of extended data");

static PNtfsVolume Volume;
static unsigned Checks, Failures;

static bool Check(bool Condition, const std::string &Text)
{
    ++Checks;
    if (!Condition && ++Failures <= 20)
        std::printf("FAILED: %s\n", Text.c_str());
    return Condition;
}

static void Need(bool Condition, const char *Step)
{
    if (!Condition)
    {
        std::printf("cannot %s\n", Step);
        std::exit(2);
    }
}

template <typename T> static T Get(const UCHAR *Data)
{
    T Value;
    std::memcpy(&Value, Data, sizeof(Value));
    return Value;
}

static PNtfsFileRecord Lookup(const std::u16string &Path)
{
    std::vector<WCHAR> Query(Path.begin(), Path.end());
    PNtfsFileRecord Record = nullptr;

    Query.push_back(0);
    return NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)) ? Record : nullptr;
}

static std::u16string FileName(ULONG Number)
{
    std::u16string Name = u"f";

    for (ULONG Digit = 1000; Digit; Digit /= 10)
        Name += (char16_t)(u'0' + Number / Digit % 10);
    return Name;
}

static ObjectIdEx Identifier(ULONG Number)
{
    ObjectIdEx Id;

    std::memset(&Id, 0, sizeof(Id));
    std::memcpy(&Id.ObjectId, &Number, sizeof(Number));
    std::memcpy((UCHAR *)&Id.ObjectId + 12, "LNTI", 4);
    for (ULONG Index = 16; Index < sizeof(Id); ++Index)
        ((UCHAR *)&Id)[Index] = (UCHAR)(Number + Index);
    std::memcpy((UCHAR *)&Id + 16, &Number, sizeof(Number));
    return Id;
}

static Bytes ReadAttribute(PNtfsFileRecord File, AttributeType Type)
{
    WCHAR Name[] = L"$O";
    PAttribute Attribute = NtfsFileRecordGetAttribute(File, Type, Name);
    ULONG Length;
    Bytes Data;

    if (!Attribute)
        return Data;
    Length = (ULONG)(Attribute->IsNonResident ? Attribute->NonResident.DataSize : Attribute->Resident.DataLength);
    Data.resize(Length);
    Need(NT_SUCCESS(NtfsFileRecordCopyData(File, Type, Name, Data.data(), &Length, 0)), "read the index");
    return Data;
}

static void WalkNode(const UCHAR *Header, size_t Space, const Bytes &Blocks, ULONG Depth, Entries &Found, ULONG &Internal)
{
    const ULONG End = Get<ULONG>(Header + 4);

    if (!Check(Depth < 8 && End <= Space, "an index node is broken"))
        return;
    for (ULONG Offset = Get<ULONG>(Header); Offset + 0x10 <= End;)
    {
        const UCHAR *Entry = Header + Offset;
        const USHORT Length = Get<USHORT>(Entry + 8), Flags = Get<USHORT>(Entry + 12);

        if (!Check(Length >= 0x10 && Offset + Length <= End, "an index entry is broken"))
            return;
        if (Flags & 1)
        {
            const size_t Block = (size_t)Get<ULONGLONG>(Entry + Length - 8) * 4096;

            if (!Check(Block + 4096 <= Blocks.size() && !std::memcmp(&Blocks[Block], "INDX", 4), "a child link is broken"))
                return;
            Bytes Child(&Blocks[Block], &Blocks[Block] + 4096);
            for (ULONG Sector = 1; Sector <= 8; ++Sector)
                std::memcpy(&Child[Sector * 512 - 2], &Child[Get<USHORT>(&Child[4]) + 2 * Sector], 2);
            WalkNode(&Child[0x18], 4096 - 0x18, Blocks, Depth + 1, Found, Internal);
        }
        if (Flags & 2)
            return;
        const USHORT DataOffset = Get<USHORT>(Entry), DataLength = Get<USHORT>(Entry + 2);
        const ULONG Number = Get<ULONG>(Entry + 0x10);
        Internal += Flags & 1;
        if (Check(DataOffset == 0x20 && DataLength == 0x38 && DataOffset + DataLength + (Flags & 1 ? 8 : 0) <= Length,
                  "identifier " + std::to_string(Number) + " has no data in the index"))
        {
            const ObjectIdEx Id = Identifier(Number);

            Found[Number] = Get<ULONGLONG>(Entry + DataOffset);
            Check(!std::memcmp(Entry + DataOffset + 8, (const UCHAR *)&Id + 16, 48),
                  "identifier " + std::to_string(Number) + " has the wrong data in the index");
        }
        Offset += Length;
    }
}

static ULONG CheckIndex(const Entries &Expected, const std::string &When)
{
    PNtfsFileRecord File = Lookup(u"\\$Extend\\$ObjId");
    Entries Found;
    ULONG Internal = 0;

    Need(File != nullptr, "open the index");
    const Bytes Root = ReadAttribute(File, TypeIndexRoot), Blocks = ReadAttribute(File, TypeIndexAllocation);
    Need(Root.size() >= 0x20, "read the index root");
    WalkNode(&Root[0x10], Root.size() - 0x10, Blocks, 0, Found, Internal);
    Check(Found == Expected, "the index does not hold the right files " + When);
    NtfsFileRecordDestroy(File);
    return Internal;
}

int main(int Count, char **Arguments)
{
    const ULONG Files = 600;
    const std::string Image = std::string(Count > 2 ? Arguments[2] : ".") + "/volume";
    PNtfsFileRecord Root, File;
    Entries Expected;
    ULONG Sector, Number = 0, MostInternal = 0;

    Need(Count == 3, "run without a volume and a directory");
    {
        std::ifstream Source(Arguments[1], std::ios::binary);
        std::ofstream(Image, std::ios::binary | std::ios::trunc) << Source.rdbuf();
    }
    Need(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image.c_str(), &Sector)), "open the image");
    NtfsSetReadOnlyMode(FALSE);
    Need(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount the volume");
    Root = Lookup(u"\\");
    Need(Root != nullptr, "open the root directory");
    for (ULONG Index = 0; Index < Files; ++Index)
    {
        const std::u16string Name = FileName(Index);
        std::vector<WCHAR> Leaf(Name.begin(), Name.end());
        const ObjectIdEx Id = Identifier(Index);

        Leaf.push_back(0);
        Need(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf.data(), (ULONG)Name.size(), FALSE,
                                                             0, FALSE, nullptr, 0, &File)), "create a file");
        Need(NT_SUCCESS(NtfsFileRecordSetObjectId(File, &Id)), "set an identifier");
        Expected[Index] = NtfsFileRecordGetReference(File);
        NtfsFileRecordDestroy(File);
    }
    MostInternal = CheckIndex(Expected, "after the identifiers were set");
    Check(MostInternal != 0, "the index has one level only");

    for (ULONG Step = 0; Step < Files; ++Step)
    {
        const std::string When = "after " + std::to_string(Step + 1) + " removals";

        Number = (Number + 277) % Files;
        File = Lookup(u"\\" + FileName(Number));
        Need(File != nullptr, "open a file");
        const NTSTATUS Status = NtfsFileRecordDeleteObjectId(File);
        NtfsFileRecordDestroy(File);
        if (!Check(NT_SUCCESS(Status), "identifier " + std::to_string(Number) + " cannot be removed: " + std::to_string((ULONG)Status)))
            break;
        Expected.erase(Number);
        CheckIndex(Expected, When);
        if (Failures)
            break;
    }
    NtfsFileRecordDestroy(Root);
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
    std::printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
