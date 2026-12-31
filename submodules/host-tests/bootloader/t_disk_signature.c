/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A disk written from an image gets its own signature in the boot stores and the MBR, and entries stay exact
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <assert.h>
#include <setjmp.h>

#include "bootloader/lib/disk.c"
#include "bootloader/lib/fs.c"
#include "bootloader/lib/bcd.c"
#include "bootloader/lib/exfat.c"
#include "bootloader/lib/sha256.c"
#include "bootloader/bootmgr/signature.c"

#define STANDARD    LIBERNT_STANDARD_SIGNATURE
#define OTHER       0x5A17C3E9
#define DISK_SIZE   (10 * 1024 * 1024)
#define BOOT_OFFSET 1048576ULL
#define BOOT_SIZE   (8 * 1024 * 1024)
#define OS_OFFSET   (BOOT_OFFSET + BOOT_SIZE)
#define OS_SIZE     (512 * 1024)
#define FREE_OFFSET (OS_OFFSET + OS_SIZE)
#define STORE_SIZE  (HBLOCK_SIZE + 8192)

enum { ENTRY_OS, ENTRY_RAMDISK, ENTRY_FREE, ENTRY_OTHER, ENTRY_COUNT };

static UCHAR Disks[2][DISK_SIZE] __attribute__((aligned(4096)));
static UCHAR Image[2][DISK_SIZE], Crashed[DISK_SIZE];
static UCHAR StoreData[STORE_SIZE] __attribute__((aligned(4096)));
static ULONG BlockSize, DiskCount, BootDisk, NextCell, FirmwareSignature;
static ULONG Writes, StopAt, FailAt;
static jmp_buf PowerLost;
static PVOID Pages[16];
static UCHAR Seed;
static int Checks, Failures;
BOOLEAN FwDebugEnabled;

#define CHECK(Condition, ...) do { Checks++; if (!(Condition)) { if (Failures++ < 20) { \
    printf("FAIL line %d (block size %u): ", __LINE__, BlockSize); printf(__VA_ARGS__); printf("\n"); } } } while (0)

PVOID NTAPI CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag) { return calloc(1, Size ? Size : 1); }
VOID NTAPI CmpFree(PVOID Memory, ULONG Quota) { free(Memory); }
BOOLEAN CMAPI CmpFileFlush(PHHIVE Hive, ULONG Type, PLARGE_INTEGER Offset, ULONG Length) { return TRUE; }
PVOID FwAllocate(SIZE_T Size) { return malloc(Size); }
VOID FwFree(PVOID Memory) { free(Memory); }
BOOLEAN FwFlushBlocks(PVOID Firmware) { return TRUE; }
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer) { return TRUE; }
BOOLEAN FwRescanDisks(void) { return FALSE; }
VOID FwGetEntropy(PUCHAR Entropy) { memset(Entropy, Seed, FW_ENTROPY_SIZE); }
PVOID FwReadDeviceFile(PVOID Device, PCWSTR Path, PULONG Size) { return NULL; }

PVOID FwAllocatePages(SIZE_T Size)
{
    ULONG i = 0;

    while (Pages[i])
        assert(++i < RTL_NUMBER_OF(Pages));
    return posix_memalign(&Pages[i], 4096, Size) ? Pages[i] = NULL : Pages[i];
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    ULONG i = 0;

    while (Pages[i] != Memory)
        assert(++i < RTL_NUMBER_OF(Pages));
    free(Memory);
    Pages[i] = NULL;
}

/* Only the FAT volume and MBR disks exist here */
PNR_VOLUME NrMountVolume(PDK_DEVICE Device) { return NULL; }
VOID NrReleaseVolume(PNR_VOLUME Volume) { }
PNR_STREAM NrOpenPath(PNR_VOLUME Volume, PCSTR Path, PULONGLONG Size) { return NULL; }
BOOLEAN NrReadStream(PNR_STREAM Stream, ULONGLONG Offset, PVOID Buffer, ULONG Length) { return FALSE; }
VOID NrCloseStream(PNR_STREAM Stream) { }
PVOID NrLoadPath(PNR_VOLUME Volume, PCSTR Path, PULONG Size) { return NULL; }
BOOLEAN CdfsMount(PDK_DEVICE Device) { return FALSE; }
BOOLEAN CdfsMountFile(PVOID File, ULONGLONG Size) { return FALSE; }
PVOID CdfsReadFile(PCSTR Path, PULONG Size) { return NULL; }
BOOLEAN GptFindPartition(PDK_DEVICE Disk, const UCHAR* DiskId, const UCHAR* PartitionId, PDK_DEVICE Partition) { return FALSE; }

BOOLEAN FwGetTime(PTIME_FIELDS Time)
{
    TIME_FIELDS Now = {2026, 12, 28, 10, 20, 30, 0, 1};
    *Time = Now;
    return TRUE;
}

BOOLEAN FwGetDisk(ULONG Index, PDK_DEVICE Disk)
{
    if (Index >= DiskCount)
        return FALSE;
    memset(Disk, 0, sizeof(*Disk));
    Disk->Firmware = Disks[Index];
    Disk->Length = DISK_SIZE;
    Disk->BlockSize = BlockSize;
    Disk->DiskIndex = Index;
    return TRUE;
}

BOOLEAN FwReadBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    memcpy(Buffer, (UCHAR*)Firmware + Block * BlockSize, (SIZE_T)Count * BlockSize);
    return TRUE;
}

/* Power can be lost, and a write can fail, between any two blocks */
BOOLEAN FwWriteBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Writes == StopAt)
            longjmp(PowerLost, 1);
        if (Writes++ == FailAt)
            return FALSE;
        memcpy((UCHAR*)Firmware + (Block + i) * BlockSize, (UCHAR*)Buffer + (SIZE_T)i * BlockSize, BlockSize);
    }
    return TRUE;
}

BOOLEAN FwGetBootDiskIndex(PULONG Index) { *Index = BootDisk; return BootDisk != MAXULONG; }

BOOLEAN FwGetBootDevice(PDK_DEVICE Device)
{
    if (BootDisk == MAXULONG || !FwGetDisk(BootDisk, Device))
        return FALSE;
    Device->Offset = BOOT_OFFSET;
    Device->Length = BOOT_SIZE;
    return TRUE;
}

BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt)
{
    memset(Signature, 0, 16);
    memcpy(Signature, &FirmwareSignature, sizeof(FirmwareSignature));
    *Number = 1;
    *IsGpt = FALSE;
    return TRUE;
}

PVOID FwReadBootFile(PCWSTR Path, PULONG Size)
{
    DK_DEVICE Device;
    return FwGetBootDevice(&Device) ? FsReadFile(&Device, Path, Size) : NULL;
}

BOOLEAN FwRewriteBootFile(PCWSTR Path, const VOID* Data, ULONG Size)
{
    DK_DEVICE Device;
    return FwGetBootDevice(&Device) && FsRewriteFile(&Device, Path, Data, Size);
}

static HCELL_INDEX Cell(ULONG Size)
{
    HCELL_INDEX Index = NextCell;
    ULONG Total = (Size + sizeof(HCELL) + 7) & ~7U;

    *(LONG*)(StoreData + HBLOCK_SIZE + Index) = -(LONG)Total;
    NextCell += Total;
    return Index;
}

static PVOID CellData(HCELL_INDEX Index) { return StoreData + HBLOCK_SIZE + Index + sizeof(HCELL); }

static HCELL_INDEX Key(HCELL_INDEX Parent, PCSTR Name, ULONG Children)
{
    ULONG Length = (ULONG)strlen(Name);
    HCELL_INDEX Index = Cell(FIELD_OFFSET(CM_KEY_NODE, Name) + Length), List;
    PCM_KEY_NODE Node = CellData(Index), Up;
    PCM_KEY_INDEX Leaf;

    Node->Signature = CM_KEY_NODE_SIGNATURE;
    Node->Flags = KEY_COMP_NAME;
    Node->Parent = Parent;
    Node->SubKeyLists[Stable] = HCELL_NIL;
    Node->SubKeyLists[Volatile] = HCELL_NIL;
    Node->ValueList.List = HCELL_NIL;
    Node->Security = HCELL_NIL;
    Node->Class = HCELL_NIL;
    Node->NameLength = (USHORT)Length;
    memcpy(Node->Name, Name, Length);
    if (Children)
    {
        List = Cell(FIELD_OFFSET(CM_KEY_INDEX, List) + Children * sizeof(HCELL_INDEX));
        ((PCM_KEY_NODE)CellData(Index))->SubKeyLists[Stable] = List;
        ((PCM_KEY_INDEX)CellData(List))->Signature = CM_KEY_INDEX_LEAF;
    }
    if (Parent != HCELL_NIL)
    {
        Up = CellData(Parent);
        Leaf = CellData(Up->SubKeyLists[Stable]);
        Leaf->List[Leaf->Count++] = Index;
        Up->SubKeyCounts[Stable]++;
        if (Up->MaxNameLen < Length * sizeof(WCHAR))
            Up->MaxNameLen = Length * sizeof(WCHAR);
    }
    else
    {
        Node->Flags |= KEY_HIVE_ENTRY | KEY_NO_DELETE;
    }
    return Index;
}

static void Value(HCELL_INDEX Owner, PCSTR Name, ULONG Type, const void* Data, ULONG Length)
{
    ULONG NameLength = (ULONG)strlen(Name);
    HCELL_INDEX List = Cell(sizeof(HCELL_INDEX)), Index = Cell(FIELD_OFFSET(CM_KEY_VALUE, Name) + NameLength);
    PCM_KEY_NODE Node = CellData(Owner);
    PCM_KEY_VALUE Entry = CellData(Index);

    *(HCELL_INDEX*)CellData(List) = Index;
    Node->ValueList.Count = 1;
    Node->ValueList.List = List;
    Node->MaxValueNameLen = NameLength * sizeof(WCHAR);
    Node->MaxValueDataLen = Length;
    Entry->Signature = CM_KEY_VALUE_SIGNATURE;
    Entry->Flags = VALUE_COMP_NAME;
    Entry->NameLength = (USHORT)NameLength;
    Entry->Type = Type;
    memcpy(Entry->Name, Name, NameLength);
    if (Length <= sizeof(ULONG))
    {
        Entry->DataLength = Length | CM_KEY_VALUE_SPECIAL_SIZE;
        memcpy(&Entry->Data, Data, Length);
    }
    else
    {
        Entry->DataLength = Length;
        Entry->Data = Cell(Length);
        memcpy(CellData(Entry->Data), Data, Length);
    }
}

static ULONG DeviceElement(UCHAR* Data, ULONG Entry)
{
    static const ULONGLONG Offsets[] = {OS_OFFSET, OS_OFFSET, FREE_OFFSET, OS_OFFSET};
    static const WCHAR Path[] = L"\\boot.wim";
    ULONG Signature = Entry == ENTRY_OTHER ? OTHER : STANDARD, Size = 0x48, Extra = 0, Word;
    UCHAR* Device;

    memset(Data, 0, 0x100);
    Device = Data + 0x10;
    if (Entry == ENTRY_RAMDISK)
    {
        Extra = 0x28 + 0x0C;
        Word = Extra + Size + sizeof(Path);  memcpy(Device + 8, &Word, 4);
        Word = 3;                            memcpy(Device + 0x10, &Word, 4);
        Word = 1;                            memcpy(Device + 0x28, &Word, 4);
        Word = 0x0C + Size + sizeof(Path);   memcpy(Device + 0x2C, &Word, 4);
        Word = 5;                            memcpy(Device + 0x30, &Word, 4);
        memcpy(Device + Extra + Size, Path, sizeof(Path));
        Device += Extra;
        Extra += sizeof(Path);
    }
    Word = 6;                                memcpy(Device, &Word, 4);
    memcpy(Device + 8, &Size, 4);
    memcpy(Device + 0x10, &Offsets[Entry], 8);
    Word = 1;                                memcpy(Device + 0x24, &Word, 4);
    memcpy(Device + 0x28, &Signature, 4);
    return 0x10 + Size + Extra;
}

static void BuildStore(void)
{
    static const PCSTR Ids[] = {"{00000000-0000-0000-0000-000000000000}", "{11111111-0000-0000-0000-000000000000}",
                                "{22222222-0000-0000-0000-000000000000}", "{33333333-0000-0000-0000-000000000000}"};
    PHBASE_BLOCK Base = (PHBASE_BLOCK)StoreData;
    PHBIN Bin = (PHBIN)(StoreData + HBLOCK_SIZE);
    HCELL_INDEX Root, Objects, Object, Elements;
    ULONG Type = BCD_OBJECT_OSLOADER, i, Length;
    UCHAR Data[0x100];

    memset(StoreData, 0, sizeof(StoreData));
    NextCell = sizeof(HBIN);
    Root = Key(HCELL_NIL, "BCD", 1);
    Objects = Key(Root, "Objects", ENTRY_COUNT);
    for (i = 0; i < ENTRY_COUNT; i++)
    {
        Object = Key(Objects, Ids[i], 2);
        Value(Key(Object, "Description", 0), "Type", REG_DWORD, &Type, sizeof(Type));
        Elements = Key(Object, "Elements", 2);
        Length = DeviceElement(Data, i);
        Value(Key(Elements, "11000001", 0), "Element", REG_BINARY, Data, Length);
        Value(Key(Elements, "21000001", 0), "Element", REG_BINARY, Data, Length);
    }
    assert(NextCell < STORE_SIZE - HBLOCK_SIZE);
    *(LONG*)(StoreData + HBLOCK_SIZE + NextCell) = STORE_SIZE - HBLOCK_SIZE - NextCell;

    Bin->Signature = HV_HBIN_SIGNATURE;
    Bin->Size = STORE_SIZE - HBLOCK_SIZE;
    Base->Signature = HV_HBLOCK_SIGNATURE;
    Base->Sequence1 = Base->Sequence2 = 1;
    Base->Major = HSYS_MAJOR;
    Base->Minor = 3;
    Base->Type = HFILE_TYPE_PRIMARY;
    Base->Format = HBASE_FORMAT_MEMORY;
    Base->Cluster = 1;
    Base->RootCell = Root;
    Base->Length = STORE_SIZE - HBLOCK_SIZE;
    Base->CheckSum = HvpHiveHeaderChecksum(Base);
}

static void Restart(void)
{
    ExFatWritable = FALSE;
    ExFatUnmount();
    FsMountedExFat = FALSE;
    memset(DkCacheTags, 0, sizeof(DkCacheTags));
    StopAt = FailAt = MAXULONG;
    Writes = 0;
}

static void SetSignature(ULONG Disk, ULONG Signature) { memcpy(Disks[Disk] + 0x1B8, &Signature, 4); }
static ULONG DiskSignature(ULONG Disk) { return LeUlong(Disks[Disk] + 0x1B8); }

static void Partition(UCHAR* Sector, ULONG Index, UCHAR Type, ULONGLONG Offset, ULONG Size)
{
    ULONG Start = (ULONG)(Offset / BlockSize), Count = Size / BlockSize;

    Sector[0x1BE + 16 * Index + 4] = Type;
    memcpy(Sector + 0x1BE + 16 * Index + 8, &Start, 4);
    memcpy(Sector + 0x1BE + 16 * Index + 12, &Count, 4);
}

static void PutFile(PCSTR Path, const void* Data, UINT Size)
{
    FIL File;
    UINT Written;

    assert(f_open(&File, Path, FA_WRITE | FA_CREATE_NEW) == FR_OK);
    assert(f_write(&File, Data, Size, &Written) == FR_OK && Written == Size);
    assert(f_close(&File) == FR_OK);
}

static void BuildImage(void)
{
    static UCHAR Work[65536];
    MKFS_PARM Format = {FM_ANY | FM_SFD, 1, 0, 0, 0};
    DK_DEVICE Device;
    FRESULT Result;

    DiskCount = 2;
    BootDisk = 0;
    memset(Disks, 0, sizeof(Disks));
    Partition(Disks[0], 0, 0x0C, BOOT_OFFSET, BOOT_SIZE);
    Partition(Disks[0], 1, 0x07, OS_OFFSET, OS_SIZE);
    Disks[0][510] = 0x55;
    Disks[0][511] = 0xAA;
    SetSignature(0, STANDARD);
    memcpy(Disks[1], Disks[0], 512);
    Restart();

    FwGetBootDevice(&Device);
    ExFatVolume = calloc(1, sizeof(*ExFatVolume));
    ExFatVolume->Device = Device;
    ExFatVolume->BytesPerSector = BlockSize;
    ExFatVolume->SectorCount = Device.Length / BlockSize;
    ExFatVolume->CacheBlockSectors = 1;
    memset(ExFatVolume->CacheTags, 0xFF, sizeof(ExFatVolume->CacheTags));
    ExFatWritable = TRUE;
    Result = f_mkfs("0:", &Format, Work, sizeof(Work));
    if (Result != FR_OK) { printf("f_mkfs failed %d\n", Result); exit(1); }
    assert(f_mount(&ExFatVolume->FileSystem, "0:", 1) == FR_OK);
    f_mkdir("0:/EFI"); f_mkdir("0:/EFI/LiberNT"); f_mkdir("0:/EFI/LiberNT/Boot"); f_mkdir("0:/Boot");
    BuildStore();
    PutFile("0:/EFI/LiberNT/Boot/BCD", StoreData, STORE_SIZE);
    PutFile("0:/Boot/BCD", StoreData, STORE_SIZE);
    PutFile("0:/EFI/LiberNT/Boot/disk.sig", "Signature=required\r\n", 20);
    Restart();
    memcpy(Image, Disks, sizeof(Disks));
}

static void Reset(void)
{
    memcpy(Disks, Image, sizeof(Disks));
    Restart();
    DiskCount = 2;
    BootDisk = 0;
    Seed = 1;
    FirmwareSignature = STANDARD;
}

/* Every entry of both stores, and the state file when State is given */
static void Expect(PCSTR Name, ULONG Signature, PCSTR State)
{
    static const ULONG Elements[] = {0x11000001, 0x21000001};
    static const PCWSTR Ids[] = {L"{00000000-0000-0000-0000-000000000000}", L"{11111111-0000-0000-0000-000000000000}",
                                 L"{22222222-0000-0000-0000-000000000000}", L"{33333333-0000-0000-0000-000000000000}"};
    static const PCWSTR Stores[] = {L"\\EFI\\LiberNT\\Boot\\BCD", L"\\Boot\\BCD"};
    CHAR Text[BM_SIGNATURE_DIGITS + 1];
    ULONG Size, i, j, k, Wanted;
    BCD_OBJECT Object;
    BCD_DEVICE Device;
    DK_DEVICE Found;
    PVOID Store;

    Restart();
    CHECK(DiskSignature(0) == Signature, "%s: disk signature %08x, expected %08x", Name, DiskSignature(0), Signature);
    CHECK(!memcmp(Disks[1], Image[1], DISK_SIZE), "%s: the second disk was changed", Name);
    for (i = 0; i < RTL_NUMBER_OF(Stores); i++)
    {
        Store = BcdReadStoreFile(NULL, Stores[i], &Size);
        CHECK(Store && Size == STORE_SIZE && BcdOpenStore(Store, Size), "%s: store %u does not open", Name, i);
        if (!Store)
            continue;
        CHECK(((PHBASE_BLOCK)Store)->Sequence1 == ((PHBASE_BLOCK)Store)->Sequence2, "%s: store %u is torn", Name, i);
        for (j = 0; j < ENTRY_COUNT; j++)
        {
            for (k = 0; k < 2; k++)
            {
                Wanted = j == ENTRY_OTHER ? OTHER : j == ENTRY_FREE ? STANDARD : Signature;
                CHECK(BcdOpenObject(Ids[j], &Object) && BcdGetDevice(&Object, Elements[k], &Device),
                      "%s: store %u entry %u is lost", Name, i, j);
                CHECK(Device.Signature == Wanted, "%s: store %u entry %u names %08x, expected %08x",
                      Name, i, j, Device.Signature, Wanted);
                if (j == ENTRY_OS)
                    CHECK(DkOpenBcdDevice(&Device, &Found) && Found.DiskIndex == 0 && Found.PartitionNumber == 2,
                          "%s: store %u does not start the system", Name, i);
            }
        }
        FwFreePages(Store, Size);
    }
    if (State)
        CHECK(BmReadSignatureState(Text) && !strcmp(Text, State), "%s: state %s, expected %s", Name, Text, State);
}

static ULONG Run(ULONG Stop, ULONG Fail)
{
    ULONG i;

    Restart();
    StopAt = Stop;
    FailAt = Fail;
    if (!setjmp(PowerLost))
    {
        BmMakeBootDiskUnique();
        return Writes;
    }

    Restart();
    DkCache = DkBounce = NULL;
    for (i = 0; i < RTL_NUMBER_OF(Pages); i++)
    {
        if (Pages[i])
            FwFreePages(Pages[i], 0);
    }
    return Stop;
}

static BOOLEAN Open(ULONG Signature, PDK_DEVICE Device)
{
    BCD_DEVICE Entry = {BcdDeviceMbrPartition};

    memset(DkCacheTags, 0, sizeof(DkCacheTags));
    Entry.PartitionOffset = OS_OFFSET;
    Entry.Signature = Signature;
    return DkOpenBcdDevice(&Entry, Device);
}

static void TestExactEntries(void)
{
    DK_DEVICE Device;

    Reset();
    SetSignature(0, OTHER);
    CHECK(Open(STANDARD, &Device) && Device.DiskIndex == 1, "an explicit entry for the second disk starts the boot disk");
    CHECK(Open(OTHER, &Device) && Device.DiskIndex == 0, "the boot disk is not found by its own signature");

    SetSignature(1, 0x22222222);
    BootDisk = 1;
    CHECK(!Open(STANDARD, &Device), "an entry for an absent disk starts the boot disk");
    CHECK(Open(OTHER, &Device) && Device.DiskIndex == 0, "a disk other than the boot disk is not found");

    Reset();
    SetSignature(0, OTHER);
    CHECK(DkLocateBootPartition(&Device) && Device.DiskIndex == 0, "the boot partition is lost under the old UEFI signature");
    FirmwareSignature = 0x33333333;
    CHECK(!DkLocateBootPartition(&Device), "an unrelated UEFI signature names the boot disk");
}

static void TestChange(void)
{
    ULONG First, Again;

    Reset();
    Expect("before", STANDARD, "required");
    Reset();
    CHECK(Run(MAXULONG, MAXULONG) != 0, "nothing was written");
    First = DiskSignature(0);
    CHECK(First != 0 && First != STANDARD, "the image signature is not replaced");
    Expect("changed", First, "complete");

    Seed = 2;
    CHECK(Run(MAXULONG, MAXULONG) == 0, "the second start writes again");
    Expect("second start", First, "complete");

    /* The signature the entropy gives belongs to the other disk */
    Reset();
    SetSignature(1, First);
    memcpy(Image[1], Disks[1], 512);
    Run(MAXULONG, MAXULONG);
    Again = DiskSignature(0);
    CHECK(Again != First && Again != STANDARD, "the new signature belongs to another disk");
    Expect("in use", Again, "complete");
    SetSignature(1, STANDARD);
    memcpy(Image[1], Disks[1], 512);
}

static void TestUntouched(void)
{
    static UCHAR Before[DISK_SIZE];
    static const char* const Names[] = {"no state file", "own signature", "GPT", "no MBR", "no boot disk"};
    PUCHAR State;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        Reset();
        for (State = Disks[0] + BOOT_OFFSET; memcmp(State, "Signature=required", 18); State++)
            ;
        switch (i)
        {
            case 0: State[0] = 'X'; break;
            case 1: SetSignature(0, OTHER); break;
            case 2: Disks[0][0x1BE + 4] = 0xEE; break;
            case 3: Disks[0][511] = 0; break;
            case 4: BootDisk = MAXULONG; break;
        }
        memcpy(Before, Disks[0], DISK_SIZE);
        Run(MAXULONG, MAXULONG);
        if (i == 1)
        {
            CHECK(!memcmp(State, "Signature=complete", 18), "%s: the state is not completed", Names[i]);
            CHECK(DiskSignature(0) == OTHER, "%s: the signature is replaced", Names[i]);
        }
        else
        {
            CHECK(Writes == 0 && !memcmp(Before, Disks[0], DISK_SIZE), "%s: the disk is written", Names[i]);
        }
    }
}

static void TestInterrupted(void)
{
    ULONG Total, Rest, Stop, Again, Step;

    Reset();
    Total = Run(MAXULONG, MAXULONG);
    for (Stop = 0; Stop < Total; Stop++)
    {
        Reset();
        Run(Stop, MAXULONG);
        memcpy(Crashed, Disks[0], DISK_SIZE);
        Seed = 2;
        Rest = Run(MAXULONG, MAXULONG);
        CHECK(DiskSignature(0) != STANDARD, "power lost at write %u: the change is not finished", Stop);
        Expect("power lost", DiskSignature(0), "complete");

        /* Power is lost once more while the change is finished */
        Step = Rest / 4 + 1;
        for (Again = 0; Again < Rest; Again += Step)
        {
            memcpy(Disks[0], Crashed, DISK_SIZE);
            Run(Again, MAXULONG);
            Run(MAXULONG, MAXULONG);
            CHECK(DiskSignature(0) != STANDARD, "power lost at writes %u and %u: the change is not finished", Stop, Again);
            Expect("power lost twice", DiskSignature(0), "complete");
        }
    }
    printf("block size %u: power lost at each of %u writes\n", BlockSize, Total);
}

static void TestWriteErrors(void)
{
    ULONG Total, Fail;

    Reset();
    Total = Run(MAXULONG, MAXULONG);
    for (Fail = 0; Fail < Total; Fail++)
    {
        Reset();
        Run(MAXULONG, Fail);
        Expect("write error", DiskSignature(0), NULL);
        Run(MAXULONG, MAXULONG);
        CHECK(DiskSignature(0) != STANDARD, "write %u failed: the next start does not finish the change", Fail);
        Expect("start after a write error", DiskSignature(0), "complete");
    }
}

int main(void)
{
    static const ULONG BlockSizes[] = {512, 4096};
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(BlockSizes); i++)
    {
        BlockSize = BlockSizes[i];
        BuildImage();
        TestExactEntries();
        TestChange();
        TestUntouched();
        TestInterrupted();
        TestWriteErrors();
    }

    printf("disk signature: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
