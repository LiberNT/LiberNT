/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A write far behind the end of a small sparse file that the volume or the disk refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <ntfs_linux.h>

static const ULONGLONG Cluster = 0x1000, Far = 0x100000000ULL;
static const UCHAR Old[] = { 'o', 'l', 'd', '!' }, New[] = { 'n', 'e', 'w', '!' };
static WCHAR StreamName[] = L"stream";

static std::string Image, Where;
static unsigned Checks, Failures;
static PNtfsVolume Volume;
static PNtfsFileRecord File;
static PWSTR Stream;

enum class Fault { None, Once, FromThere };
static Fault Mode;
static unsigned Writes, FaultAt;

/* what the first failed disk write returns, and what those after it return */
static constexpr NTSTATUS WriteError = STATUS_INSUFFICIENT_RESOURCES;
static constexpr NTSTATUS RestoreError = STATUS_INVALID_DEVICE_STATE;

static void Check(bool Condition, const std::string &Message)
{
    ++Checks;
    if (Condition)
        return;
    ++Failures;
    std::printf("%s: %s\n", Where.c_str(), Message.c_str());
}

static void Need(bool Condition, const char *Message)
{
    if (Condition)
        return;
    std::printf("%s: %s, the test cannot go on\n", Where.c_str(), Message);
    std::exit(1);
}

static std::string Hex(ULONGLONG Value)
{
    char Text[24];
    std::snprintf(Text, sizeof(Text), "%#llx", (unsigned long long)Value);
    return Text;
}

extern "C" NTSTATUS __real_NtfsWriteVolumeContext(void *, ULONG, ULONGLONG, ULONG, PUCHAR);
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position, ULONG Length,
                                                  PUCHAR Data)
{
    if (Mode != Fault::None)
    {
        ++Writes;
        if (Writes == FaultAt)
            return WriteError;
        if (Mode == Fault::FromThere && Writes > FaultAt)
            return RestoreError;
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static void Copy(const std::string &From, const std::string &To)
{
    std::ifstream Source(From, std::ios::binary);
    std::ofstream(To, std::ios::binary | std::ios::trunc) << Source.rdbuf();
}

static PNtfsFileRecord Lookup(PCWSTR Path)
{
    std::vector<WCHAR> Query;
    PNtfsFileRecord Record = nullptr;
    do
        Query.push_back(*Path);
    while (*Path++);
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)),
         "find a file");
    return Record;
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

static void Create(PCWSTR Name, ULONG Length)
{
    PNtfsFileRecord Root = Lookup(L"\\"), Record = nullptr;
    std::vector<WCHAR> Leaf(Name, Name + Length);
    Need(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf.data(), Length, FALSE, 0,
                                                         FALSE, nullptr, 0, &Record)), "create a file");
    NtfsFileRecordDestroy(Record);
    NtfsFileRecordDestroy(Root);
}

static ULONGLONG FreeClusters()
{
    LARGE_INTEGER Free;
    Need(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Free)), "count the free clusters");
    return (ULONGLONG)Free.QuadPart;
}

static NTSTATUS Put(PNtfsFileRecord Record, PWSTR Name, ULONGLONG Offset, const UCHAR *Bytes, ULONG Length)
{
    std::vector<UCHAR> Buffer(Bytes, Bytes + Length);
    LARGE_INTEGER Position;
    Position.QuadPart = (LONGLONG)Offset;
    return NtfsFileRecordWriteFileData(Record, TypeData, Name, Buffer.data(), &Length, &Position);
}

static void FillVolume(ULONGLONG Left)
{
    PNtfsFileRecord Filler = Lookup(L"\\filler");
    std::vector<UCHAR> Bytes(0x40000, 0xA5);
    ULONGLONG End = 0;
    for (ULONG Step = 0x40000; Step >= Cluster && FreeClusters() != 0;)
    {
        if (NT_SUCCESS(Put(Filler, nullptr, End, Bytes.data(), Step)))
            End += Step;
        else
            Step /= 2;
    }
    Need(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Filler, TypeData, nullptr, End - Left * Cluster)),
         "leave some space");
    NtfsFileRecordDestroy(Filler);
    Need(FreeClusters() == Left, "leave the right number of clusters");
}

static ULONGLONG Size()
{
    PAttribute Data = NtfsFileRecordGetAttribute(File, TypeData, Stream);
    Need(Data != nullptr, "find the data");
    return Data->IsNonResident ? Data->NonResident.DataSize : Data->Resident.DataLength;
}

static bool Resident()
{
    PAttribute Data = NtfsFileRecordGetAttribute(File, TypeData, Stream);
    Need(Data != nullptr, "find the data");
    return !Data->IsNonResident;
}

static bool Holds(ULONGLONG Offset, const UCHAR *Bytes, ULONG Length)
{
    std::vector<UCHAR> Buffer(Length, 0xCC);
    ULONG Remaining = Length;
    if (Length == 0)
        return true;
    return NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, Stream, Buffer.data(), &Remaining, Offset)) &&
           !std::memcmp(Buffer.data(), Bytes, Length);
}

static void CheckContents(ULONG OldLength, bool Written, const char *When)
{
    static const UCHAR Zero[16] = {};
    ULONGLONG Expected = Written ? Far + sizeof(New) : OldLength;

    Check(Size() == Expected, std::string(When) + ": the size is " + Hex(Size()) + ", not " + Hex(Expected));
    Check(Holds(0, Old, OldLength), std::string(When) + ": the old bytes changed");
    if (!Written || Size() != Expected)
        return;
    Check(Holds(OldLength, Zero, sizeof(Zero)) && Holds(Far - sizeof(Zero), Zero, sizeof(Zero)),
          std::string(When) + ": the gap does not read as zeros");
    Check(Holds(Far, New, sizeof(New)), std::string(When) + ": the new bytes are missing");
}

static void CheckVolume()
{
    NtfsCheckResult Result = {};
    Check(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, nullptr, nullptr, &Result)) && !Result.Errors &&
          !Result.LostClusters, "the volume has " + std::to_string((unsigned long long)Result.Errors) + " errors and " +
          std::to_string((unsigned long long)Result.LostClusters) + " lost clusters");
}

static void Prepare(const std::string &Formatted, const std::string &Base, ULONG OldLength, ULONGLONG Left)
{
    PNtfsFileRecord Record;

    Image = Base;
    Copy(Formatted, Image);
    Mount();
    Create(L"filler", 6);
    Create(L"file", 4);
    Record = Lookup(L"\\file");
    if (Stream)
        Need(NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(Record, Stream)), "create the stream");
    Need(NT_SUCCESS(NtfsFileRecordSetSparse(Record, TypeData, Stream, TRUE)), "make the file sparse");
    if (OldLength)
        Need(NT_SUCCESS(Put(Record, Stream, 0, Old, OldLength)), "write the old bytes");
    NtfsFileRecordDestroy(Record);
    FillVolume(Left);
    Unmount();
}

static NTSTATUS WriteFar()
{
    File = Lookup(L"\\file");
    return Put(File, Stream, Far, New, sizeof(New));
}

/* Left clusters are free before the write, Kept are still free when it has failed or succeeded */
static void TestSpace(const std::string &Base, ULONG OldLength, ULONGLONG Left, NTSTATUS Expected, ULONGLONG Kept)
{
    NTSTATUS Status;

    Image = Base + ".run";
    Copy(Base, Image);
    Mount();
    Status = WriteFar();
    Check(Status == Expected, "the write returned " + Hex((ULONG)Status));
    Check(NT_SUCCESS(NtfsFileRecordCheckDurableState(File)), "the file is refused afterwards");
    CheckContents(OldLength, NT_SUCCESS(Expected), "after the write");
    Check(Resident() == !NT_SUCCESS(Expected), "the data moved, or did not move, out of the file record");
    Check(FreeClusters() == Kept, std::to_string((unsigned long long)FreeClusters()) + " clusters are free, not " +
          std::to_string((unsigned long long)Kept));
    Unmount();

    Mount();
    File = Lookup(L"\\file");
    CheckContents(OldLength, NT_SUCCESS(Expected), "after a remount");
    Check(Resident() == !NT_SUCCESS(Expected), "the data is somewhere else after a remount");
    Check(FreeClusters() == Kept, "other clusters are free after a remount");
    CheckVolume();
    Check(NT_SUCCESS(NtfsFileRecordSetFileDataSize(File, TypeData, Stream, 0)) && FreeClusters() == Left,
          "emptying the file does not give its clusters back");
    Unmount();
}

/* a write to the disk fails, once or together with all that follow */
static void TestDiskFaults(const std::string &Base, ULONG OldLength, bool Fits, unsigned &Restored, unsigned &Refused)
{
    std::string Outer = Where;

    Image = Base + ".run";
    for (Fault Kind : { Fault::Once, Fault::FromThere })
    {
        for (unsigned Step = 1; ; ++Step)
        {
            NTSTATUS Status, State;
            bool Reached;

            Where = Outer + (Kind == Fault::Once ? ", disk write " : ", disk writes from ") + std::to_string(Step);
            Copy(Base, Image);
            Mount();
            Writes = 0;
            FaultAt = Step;
            Mode = Kind;
            Status = WriteFar();
            Mode = Fault::None;
            Reached = Writes >= Step;
            State = NtfsFileRecordCheckDurableState(File);
            if (NT_SUCCESS(Status))
                Check(Fits && NT_SUCCESS(State), "the write reports success");
            else if (!NT_SUCCESS(State))
            {
                ++Refused;
                Check(Status == RestoreError,
                      "the failed restore is not reported: " + Hex((ULONG)Status));
                Check(Put(File, Stream, 0, New, sizeof(New)) == STATUS_FILE_CORRUPT_ERROR,
                      "a file in an unknown state takes another write");
            }
            else
            {
                ++Restored;
                Check(Kind != Fault::Once || Status == (Fits ? WriteError : STATUS_DISK_FULL),
                      "the failed write is not reported: " + Hex((ULONG)Status));
                CheckContents(OldLength, false, "after the failure");
            }
            Unmount();

            Mount();
            File = Lookup(L"\\file");
            if (NT_SUCCESS(State))
                CheckContents(OldLength, NT_SUCCESS(Status), "after a remount");
            else
                Check(Holds(0, Old, OldLength), "the old bytes changed after a remount");
            Unmount();
            if (!Reached)
                break;
        }
    }
    Where = Outer;
}

int main(int argc, char **argv)
{
    static const struct
    {
        ULONG OldLength;
        ULONGLONG Left;
        NTSTATUS Status;
        ULONGLONG Kept;
    } Cases[] =
    {
        { sizeof(Old), 0, STATUS_DISK_FULL, 0 },
        { sizeof(Old), 1, STATUS_DISK_FULL, 1 },
        { sizeof(Old), 2, STATUS_SUCCESS, 0 },
        { sizeof(Old), 3, STATUS_SUCCESS, 1 },
        { 0, 0, STATUS_DISK_FULL, 0 },
        { 0, 1, STATUS_SUCCESS, 0 },
        { 0, 2, STATUS_SUCCESS, 1 },
    };
    unsigned Restored = 0, Refused = 0;

    if (argc != 3)
        return 2;
    for (PWSTR Name : { (PWSTR)nullptr, StreamName })
    {
        Stream = Name;
        for (const auto &Case : Cases)
        {
            std::string Base = std::string(argv[2]) + "/base";
            Where = std::string(Stream ? "stream" : "file") + " of " + std::to_string(Case.OldLength) + " bytes, " +
                    std::to_string((unsigned long long)Case.Left) + " clusters free";
            Prepare(argv[1], Base, Case.OldLength, Case.Left);
            TestSpace(Base, Case.OldLength, Case.Left, Case.Status, Case.Kept);
            TestDiskFaults(Base, Case.OldLength, NT_SUCCESS(Case.Status), Restored, Refused);
        }
    }
    Where = "all";
    Check(Restored != 0 && Refused != 0, "no fault led to both outcomes");
    std::printf("%u checks, %u failures (%u restored, %u refused)\n", Checks, Failures, Restored, Refused);
    return Failures != 0;
}
