/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The boot loader's NTFS reader on hostile volumes: no write or read outside its buffers, no hang
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#include <bl.h>
#include "ntfs.h"

#define IMAGE_SIZE       (64 * 1024)
#define CLUSTER          512
#define MFT_CLUSTER      4
#define RECORD_SIZE      1024
#define RECORDS          7
#define INDEX_CLUSTER    40
#define INDEX_BLOCK      4096
#define ATTRS_OFFSET     0x38
#define FILE_NAME_OFFSET 0x42

static UCHAR Image[IMAGE_SIZE];
static int Failures;

#define CHECK(Condition, ...) do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer)
{
    if (Offset > Device->Length || Length > Device->Length - Offset)
        return FALSE;
    memcpy(Buffer, Device->Memory + Device->Offset + Offset, Length);
    return TRUE;
}

PVOID FwAllocate(SIZE_T Size) { return malloc(Size ? Size : 1); }
VOID FwFree(PVOID Memory) { free(Memory); }
PVOID FwAllocatePages(SIZE_T Size) { return malloc(Size ? Size : 1); }
VOID FwFreePages(PVOID Memory, SIZE_T Size) { (void)Size; free(Memory); }

static void Put16(PUCHAR At, unsigned Value) { At[0] = (UCHAR)Value; At[1] = (UCHAR)(Value >> 8); }
static void Put32(PUCHAR At, ULONG Value) { Put16(At, Value & 0xFFFF); Put16(At + 2, Value >> 16); }
static void Put64(PUCHAR At, ULONGLONG Value) { Put32(At, (ULONG)Value); Put32(At + 4, (ULONG)(Value >> 32)); }
static ULONG Align8(ULONG Value) { return (Value + 7) & ~7UL; }
static PUCHAR Record(unsigned Number) { return Image + MFT_CLUSTER * CLUSTER + Number * RECORD_SIZE; }

static void InitRecord(unsigned Number)
{
    PUCHAR R = Record(Number);

    memset(R, 0, RECORD_SIZE);
    memcpy(R, "FILE", 4);
    Put16(R + 4, 0x30);
    Put16(R + 6, RECORD_SIZE / 512 + 1);
    Put16(R + 0x14, ATTRS_OFFSET);
    Put16(R + 0x16, 1);
    Put32(R + 0x1C, RECORD_SIZE);
    Put16(R + 0x30, 1);
    Put32(R + ATTRS_OFFSET, 0xFFFFFFFF);
}

/* Moves the last word of each sector into the update sequence array and stamps the sequence number there */
static void ProtectRecord(unsigned Number)
{
    PUCHAR R = Record(Number);
    unsigned Sector;

    for (Sector = 1; Sector <= RECORD_SIZE / 512; Sector++)
    {
        memcpy(R + 0x30 + Sector * 2, R + Sector * 512 - 2, 2);
        Put16(R + Sector * 512 - 2, 1);
    }
}

/* Appends a resident attribute before the end marker and returns where the next one goes */
static ULONG AddResident(unsigned Number, ULONG At, ULONG Type, const char* Name, const void* Value, ULONG ValueLength)
{
    PUCHAR A = Record(Number) + At;
    ULONG NameLength = (ULONG)strlen(Name), ValueOffset = Align8(0x18 + NameLength * 2), Length = Align8(ValueOffset + ValueLength), i;

    Put32(A, Type);
    Put32(A + 4, Length);
    A[8] = 0;
    A[9] = (UCHAR)NameLength;
    Put16(A + 10, 0x18);
    Put32(A + 0x10, ValueLength);
    Put16(A + 0x14, ValueOffset);
    for (i = 0; i < NameLength; i++)
        Put16(A + 0x18 + i * 2, (UCHAR)Name[i]);
    memcpy(A + ValueOffset, Value, ValueLength);
    Put32(A + Length, 0xFFFFFFFF);
    return At + Length;
}

static ULONG AddNonResident(unsigned Number, ULONG At, ULONG Type, const char* Name, ULONG Lcn, ULONG Clusters, ULONGLONG Size)
{
    PUCHAR A = Record(Number) + At;
    ULONG NameLength = (ULONG)strlen(Name), RunOffset = Align8(0x48 + NameLength * 2), Length = Align8(RunOffset + 4), i;

    Put32(A, Type);
    Put32(A + 4, Length);
    A[8] = 1;
    A[9] = (UCHAR)NameLength;
    Put16(A + 10, 0x48);
    Put64(A + 0x18, Clusters - 1);
    Put16(A + 0x20, RunOffset);
    Put64(A + 0x28, (ULONGLONG)Clusters * CLUSTER);
    Put64(A + 0x30, Size);
    Put64(A + 0x38, Size);
    for (i = 0; i < NameLength; i++)
        Put16(A + 0x48 + i * 2, (UCHAR)Name[i]);
    A[RunOffset] = 0x11;
    A[RunOffset + 1] = (UCHAR)Clusters;
    A[RunOffset + 2] = (UCHAR)Lcn;
    A[RunOffset + 3] = 0;
    Put32(A + Length, 0xFFFFFFFF);
    return At + Length;
}

/* An index entry naming one file, then the end entry; returns the bytes written */
static ULONG BuildEntries(PUCHAR Out, const char* Name, ULONG FileRecord)
{
    ULONG NameLength = (ULONG)strlen(Name), Length = Align8(0x10 + FILE_NAME_OFFSET + NameLength * 2), i;

    memset(Out, 0, Length + 0x10);
    Put64(Out, FileRecord | (1ULL << 48));
    Put16(Out + 8, Length);
    Put16(Out + 10, FILE_NAME_OFFSET + NameLength * 2);
    Out[0x10 + FILE_NAME_OFFSET - 2] = (UCHAR)NameLength;
    Out[0x10 + FILE_NAME_OFFSET - 1] = 1;
    for (i = 0; i < NameLength; i++)
        Put16(Out + 0x10 + FILE_NAME_OFFSET + i * 2, (UCHAR)Name[i]);
    Put16(Out + Length + 8, 0x10);
    Put16(Out + Length + 12, 2);
    return Length + 0x10;
}

static ULONG BuildIndexRoot(PUCHAR Out, ULONG BlockSize, UCHAR Flags, const UCHAR* Entries, ULONG EntriesLength)
{
    memset(Out, 0, 0x20);
    Put32(Out, 0x30);
    Put32(Out + 4, 1);
    Put32(Out + 8, BlockSize);
    Out[12] = (UCHAR)(BlockSize / CLUSTER);
    Put32(Out + 0x10, 0x10);
    Put32(Out + 0x14, 0x10 + EntriesLength);
    Put32(Out + 0x18, 0x10 + EntriesLength);
    Out[0x1C] = Flags;
    memcpy(Out + 0x20, Entries, EntriesLength);
    return 0x20 + EntriesLength;
}

/* A volume whose root holds "x" (record 6, "hello"); the root index root is built by the caller */
static void BuildVolume(const UCHAR* Root, ULONG RootLength, BOOLEAN LargeIndex)
{
    NTFS_BOOTSECTOR Boot;
    ULONG At;
    UCHAR Bitmap[8] = {1};

    memset(Image, 0, sizeof(Image));
    memset(&Boot, 0, sizeof(Boot));
    memcpy(Boot.SystemId, "NTFS    ", 8);
    Boot.BytesPerSector = 512;
    Boot.SectorsPerCluster = 1;
    Boot.MftLocation = MFT_CLUSTER;
    Boot.ClustersPerMftRecord = -10;
    Boot.ClustersPerIndexRecord = -9;
    Boot.BootSectorMagic = 0xAA55;
    memcpy(Image, &Boot, sizeof(Boot));

    for (At = 0; At < RECORDS; At++)
        InitRecord(At);
    AddNonResident(0, ATTRS_OFFSET, NTFS_ATTR_TYPE_DATA, "", MFT_CLUSTER, RECORDS * RECORD_SIZE / CLUSTER, RECORDS * RECORD_SIZE);

    At = AddResident(5, ATTRS_OFFSET, NTFS_ATTR_TYPE_INDEX_ROOT, "$I30", Root, RootLength);
    if (LargeIndex)
    {
        At = AddResident(5, At, NTFS_ATTR_TYPE_BITMAP, "$I30", Bitmap, sizeof(Bitmap));
        AddNonResident(5, At, NTFS_ATTR_TYPE_INDEX_ALLOCATION, "$I30", INDEX_CLUSTER, INDEX_BLOCK / CLUSTER, INDEX_BLOCK);
    }

    AddResident(6, ATTRS_OFFSET, NTFS_ATTR_TYPE_DATA, "", "hello", 5);
    for (At = 0; At < RECORDS; At++)
        ProtectRecord(At);
}

static PVOID ReadFile(PCSTR Path, PULONG Size)
{
    DK_DEVICE Device = { Image, 0, IMAGE_SIZE, CLUSTER };
    PNTFS_VOLUME_INFO Volume = NtfsMount(&Device);

    *Size = 0;
    return Volume ? NtfsReadFile(Volume, Path, Size) : NULL;
}

static void OnAlarm(int Signal)
{
    static const char Message[] = "FAIL: the lookup did not return\n";

    (void)Signal;
    if (write(STDOUT_FILENO, Message, sizeof(Message) - 1) < 0)
        _exit(2);
    _exit(1);
}

int main(int argc, char** argv)
{
    UCHAR Entries[512], Root[512];
    ULONG EntriesLength, RootLength, Size;
    PVOID Data;
    int Case = argc > 1 ? atoi(argv[1]) : 0;

    signal(SIGALRM, OnAlarm);
    alarm(5);

    if (Case == 0 || Case == 1)
    {
        EntriesLength = BuildEntries(Entries, "x", 6);
        RootLength = BuildIndexRoot(Root, CLUSTER, 0, Entries, EntriesLength);
        BuildVolume(Root, RootLength, FALSE);
        Data = ReadFile("\\x", &Size);
        CHECK(Data && Size == 5 && memcmp(Data, "hello", 5) == 0, "a file in a well-formed root index was not read");
        free(Data);
    }

    if (Case == 0 || Case == 2)
    {
        /* The index root names a block size larger than the buffer the volume's index record size gave */
        EntriesLength = BuildEntries(Entries, "x", 6);
        RootLength = BuildIndexRoot(Root, INDEX_BLOCK, NTFS_LARGE_INDEX, Entries + EntriesLength - 0x10, 0x10);
        BuildVolume(Root, RootLength, TRUE);
        Data = ReadFile("\\y", &Size);
        CHECK(!Data, "a lookup through an index block larger than the index record size succeeded");
    }

    if (Case == 0 || Case == 3)
    {
        /* An index entry of length 0 would be revisited forever */
        EntriesLength = BuildEntries(Entries, "x", 6);
        Put16(Entries + 8, 0);
        RootLength = BuildIndexRoot(Root, CLUSTER, 0, Entries, EntriesLength);
        BuildVolume(Root, RootLength, FALSE);
        Data = ReadFile("\\y", &Size);
        CHECK(!Data, "a lookup through an empty index entry succeeded");
    }

    if (Case == 0 || Case == 4)
    {
        /* An index entry at the end of the index root whose name runs past it */
        ULONG EntryAt = CLUSTER - (0x10 + FILE_NAME_OFFSET) - 4;
        PUCHAR Entry = Root + EntryAt;

        memset(Root, 0, CLUSTER);
        BuildIndexRoot(Root, CLUSTER, 0, Entries, 0);
        Put32(Root + 0x10, EntryAt - 0x10);
        Put32(Root + 0x14, CLUSTER - 0x10);
        Put32(Root + 0x18, CLUSTER - 0x10);
        Put64(Entry, 6 | (1ULL << 48));
        Put16(Entry + 8, 0x10 + FILE_NAME_OFFSET + 4);
        Entry[0x10 + FILE_NAME_OFFSET - 2] = 255;
        Put16(Entry + 0x10 + FILE_NAME_OFFSET, 'x');
        Put16(Entry + 0x10 + FILE_NAME_OFFSET + 2, 'x');
        BuildVolume(Root, CLUSTER, FALSE);
        {
            char Long[258];
            Long[0] = '\\';
            memset(Long + 1, 'x', 255);
            Long[256] = 0;
            Data = ReadFile(Long, &Size);
            CHECK(!Data, "an index entry whose name runs past the entry matched");
        }
    }

    if (Case == 0 || Case == 5)
    {
        /* The file's data attribute claims to run 64 KB past its 1 KB record */
        EntriesLength = BuildEntries(Entries, "x", 6);
        RootLength = BuildIndexRoot(Root, CLUSTER, 0, Entries, EntriesLength);
        BuildVolume(Root, RootLength, FALSE);
        Put32(Record(6) + ATTRS_OFFSET + 4, 0x10000);
        Data = ReadFile("\\x", &Size);
        CHECK(!Data, "an attribute longer than its record was used");
    }

    printf("ntfs hostile: %d failure(s)\n", Failures);
    return Failures != 0;
}
