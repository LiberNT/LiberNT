/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check boot medium selection after the firmware reads a WIM
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/winload/ramdisk.c"
#include <hostcheck.h>

#define ROOT_BLOCK     20
#define WIM_BLOCK      21
#define README_BLOCK   22
#define FIRMWARE_BYTES 100
#define MEDIUM_BYTES   120
#define README_BYTES   40

const PFN_NUMBER MmArchMaxRamdiskPage = MAXULONG;
PVOID (*FsMemoryReader)(PCSTR Path, PULONG Size);
PCWSTR FsMemoryDriverName;

static UCHAR Disc[(README_BLOCK + 1) * ISO_BLOCK_SIZE], FirmwareFile[FIRMWARE_BYTES];
static ULONG WimReads, Opened, Freed, Copied, Streamed;
static BOOLEAN HaveMedium, HaveFile;
static PVOID Volume;

VOID FwPrint(PCWSTR Format, ...) { }
VOID OslTrace(PCSTR Format, ...) { }
PVOID FwAllocate(SIZE_T Size) { return malloc(Size); }
VOID FwFree(PVOID Memory) { free(Memory); }
PVOID FwAllocatePages(SIZE_T Size) { return malloc(Size); }
VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    if (Memory != FirmwareFile)
    {
        free(Memory);
        return;
    }
    HOST_CHECK(Size == FIRMWARE_BYTES);
    Freed++;
}
PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    HOST_CHECK(Type == LoaderXIPRom && !Volume);
    return Volume = malloc(Size);
}

BOOLEAN FwGetBootMedium(PDK_DEVICE Device)
{
    RtlZeroMemory(Device, sizeof(*Device));
    Device->Length = sizeof(Disc);
    return HaveMedium;
}

PVOID FwReadBootFile(PCWSTR Path, PULONG Size)
{
    HOST_CHECK(!wcscmp(Path, L"\\boot.wim"));
    if (!HaveFile)
        return NULL;
    *Size = FIRMWARE_BYTES;
    return FirmwareFile;
}

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer)
{
    Offset += Device->Offset;
    HOST_CHECK(Offset + Length <= sizeof(Disc));
    WimReads += Offset / ISO_BLOCK_SIZE == WIM_BLOCK;
    RtlCopyMemory(Buffer, Disc + Offset, Length);
    return TRUE;
}

/* The WIM holds no entries; how it is opened shows which file the RAM disk is built from */
void wimcore_init(WimCoreCtx* Wim) { }
void wimcore_close(WimCoreCtx* Wim) { }
int wimcore_open_memory(WimCoreCtx* Wim, const WimCoreAllocator* Allocator, const void* Base, uint64_t Size)
{
    HOST_CHECK(Base == FirmwareFile);
    Opened = (ULONG)Size;
    return 0;
}
int wimcore_open(WimCoreCtx* Wim, const WimCoreAllocator* Allocator, WimCoreReadFn Read, void* Context, uint64_t Size)
{
    UCHAR Magic[8];

    HOST_CHECK(Read(Context, 0, Magic, sizeof(Magic)) == 0 && !memcmp(Magic, "MSWIM", 6));
    Opened = (ULONG)Size;
    return 0;
}
int WimBootOpen(WimCoreCtx* Wim, WIMBOOT_IMAGE* Image) { RtlZeroMemory(Image, sizeof(*Image)); return WIMBOOT_OK; }
int WimBootWalk(WimCoreCtx* Wim, const WIMBOOT_IMAGE* Image, WIMBOOT_VISIT Visit, void* Context) { return WIMBOOT_OK; }
uint32_t WimBootOverlay(uint8_t* Buffer, uint32_t Capacity, const WIMBOOT_IMAGE* Image, const uint16_t* Path,
                        uint64_t PartitionOffset, uint32_t Signature) { return 1; }

NTSTATUS NtfsBlFormatMemory(PVOID Memory, ULONGLONG Bytes, ULONG HiddenSectors, PCWSTR Label) { return STATUS_SUCCESS; }
NTSTATUS NtfsBlMount(PDK_DEVICE Device) { return STATUS_SUCCESS; }
NTSTATUS NtfsBlUnmount(VOID) { return STATUS_SUCCESS; }
NTSTATUS NtfsBlCreateDirectory(PCSTR Path) { return STATUS_SUCCESS; }
NTSTATUS NtfsBlOpenFile(PCSTR Path, PVOID* File, PULONGLONG Size, PBOOLEAN IsDirectory) { return STATUS_SUCCESS; }
VOID NtfsBlCloseFile(PVOID File) { }
NTSTATUS NtfsBlWriteFile(PCSTR Path, const VOID* Data, ULONG Size)
{
    HOST_CHECK(!strcmp(Path, "README") || !strcmp(Path, "boot.wim") || !strcmp(Path, RD_OVERLAY_PATH));
    if (!strcmp(Path, "README"))
    {
        HOST_CHECK(Size == README_BYTES && !memcmp(Data, Disc + README_BLOCK * ISO_BLOCK_SIZE, Size));
        Copied++;
    }
    return STATUS_SUCCESS;
}
NTSTATUS NtfsBlWriteFileAt(PVOID File, ULONGLONG Offset, const VOID* Data, ULONG Size)
{
    HOST_CHECK(Offset == Streamed);
    Streamed += Size;
    return STATUS_SUCCESS;
}

static PUCHAR AddRecord(PUCHAR Record, const char* Name, ULONG Block, ULONG Size, UCHAR Flags)
{
    UCHAR Length = (UCHAR)strlen(Name);

    Record[0] = (ISO_RECORD_NAME + Length + 1) & ~1;
    *(PULONG)(Record + ISO_RECORD_EXTENT) = Block;
    *(PULONG)(Record + ISO_RECORD_LENGTH) = Size;
    Record[ISO_RECORD_FLAGS] = Flags;
    Record[ISO_RECORD_NAME_SIZE] = Length;
    memcpy(Record + ISO_RECORD_NAME, Name, Length);
    return Record + Record[0];
}

static VOID MakeDisc(BOOLEAN WithWim)
{
    PUCHAR Descriptor = Disc + ISO_DESCRIPTOR_BLOCK * ISO_BLOCK_SIZE, Record = Disc + ROOT_BLOCK * ISO_BLOCK_SIZE;

    memset(Disc, 0, sizeof(Disc));
    Descriptor[0] = ISO_PRIMARY;
    memcpy(Descriptor + 1, "CD001", 5);
    AddRecord(Descriptor + ISO_ROOT_RECORD, "", ROOT_BLOCK, ISO_BLOCK_SIZE, ISO_FLAG_DIRECTORY);
    if (WithWim)
        Record = AddRecord(Record, "BOOT.WIM;1", WIM_BLOCK, MEDIUM_BYTES, 0);
    AddRecord(Record, "README.;1", README_BLOCK, README_BYTES, 0);
    memcpy(Disc + WIM_BLOCK * ISO_BLOCK_SIZE, RdWimMagic, sizeof(RdWimMagic));
    memset(Disc + README_BLOCK * ISO_BLOCK_SIZE, 'r', README_BYTES);
}

static VOID Check(PCSTR Name, BOOLEAN File, BOOLEAN Medium, BOOLEAN WimOnMedium, BOOLEAN Built, ULONG Size)
{
    BCD_DEVICE Bcd;
    DK_DEVICE Device;

    MakeDisc(WimOnMedium);
    HaveFile = File;
    HaveMedium = Medium;
    WimReads = Opened = Freed = Copied = Streamed = 0;
    RdBase = NULL;
    RtlZeroMemory(&Bcd, sizeof(Bcd));
    Bcd.Type = BcdDeviceBoot;
    Bcd.Ramdisk = TRUE;
    wcscpy(Bcd.RamdiskPath, L"\\boot.wim");
    HOST_CHECK_MSG(OslBuildRamdisk(&Bcd, NULL, 0, 0, &Device) == Built, "%s: %s", Name, Built ? "failed" : "succeeded");
    HOST_CHECK_MSG(Opened == Size && Streamed == Size, "%s: WIM of %u bytes, %u copied, expected %u", Name, Opened, Streamed, Size);
    HOST_CHECK_MSG((WimReads != 0) == (Built && !File), "%s: %u reads of the WIM on the medium", Name, WimReads);
    HOST_CHECK_MSG(Copied == (Built && Medium), "%s: the medium's own file was copied %u times", Name, Copied);
    HOST_CHECK_MSG(Freed == File, "%s: the firmware's file was freed %u times", Name, Freed);
    if (Built)
    {
        HOST_CHECK(Device.Memory == Volume && Device.Offset == RD_VOLUME_START && FsMemoryReader == RdReadNtfsFile);
        HOST_CHECK(!wcscmp(FsMemoryDriverName, L"ntfs"));
    }
    else
    {
        HOST_CHECK(!Volume);
    }
    free(Volume);
    Volume = NULL;
}

int main(void)
{
    memcpy(FirmwareFile, RdWimMagic, sizeof(RdWimMagic));
    Check("firmware WIM and boot medium", TRUE, TRUE, TRUE, TRUE, FIRMWARE_BYTES);
    Check("firmware WIM without a boot medium", TRUE, FALSE, FALSE, TRUE, FIRMWARE_BYTES);
    Check("ISO fallback reads the WIM", FALSE, TRUE, TRUE, TRUE, MEDIUM_BYTES);
    Check("ISO fallback has no WIM", FALSE, TRUE, FALSE, FALSE, 0);
    Check("no firmware file or ISO medium", FALSE, FALSE, FALSE, FALSE, 0);
    return HOST_CHECK_DONE();
}
