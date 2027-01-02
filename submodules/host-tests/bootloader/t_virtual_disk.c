/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     An OS on a disk that only the firmware provides is started from memory, any other one from its disk
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "bootloader/winload/main.c"
#include <blefi.h>
#include <hostcheck.h>

#define SECTOR          512
#define DISK_SIGNATURE  0x21658107UL
#define ESP_SECTOR      8UL
#define OS_SECTOR       16UL
#define OS_SECTORS      40UL
#define DISK_SECTORS    64UL
#define HUGE_SECTORS    0x900000UL
#define VOLUME_START    0x100000

typedef struct
{
    EFI_BLOCK_IO_PROTOCOL BlockIo;
    EFI_BLOCK_IO_MEDIA Media;
    UCHAR Path[96];
} TEST_HANDLE;

static const EFI_GUID BlockIoGuid = EFI_BLOCK_IO_PROTOCOL_GUID, PathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;
static const EFI_GUID LoadedImageGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static const EFI_GUID VentoyGuid = {0x37b87ac6, 0xc180, 0x4583, {0xa7, 0x05, 0x41, 0x4d, 0xa8, 0xf7, 0x7e, 0xd2}};
static const EFI_GUID OtherGuid = {0x837dca9e, 0xe874, 0x4d82, {0xb2, 0x9a, 0x23, 0xfe, 0x0e, 0x23, 0xd1, 0xe2}};

/* The machine's own disk, the disk of the image and the boot partition on it */
static TEST_HANDLE Handles[3];
static UCHAR Image[DISK_SECTORS * SECTOR];
static EFI_LOADED_IMAGE_PROTOCOL LoadedImage;
static EFI_BOOT_SERVICES BootServices;
static EFI_SYSTEM_TABLE SystemTable = {.BootServices = &BootServices};
static BM_ENTRY Entry;
static DK_DEVICE Started;
static PVOID Memory;
static ULONG Starts, Resumes, Installs;
static ULONG BadSector;
static BOOLEAN NoMemory;

BOOLEAN FwDebugEnabled, FwDebugScreen, BmGraphicalMenu, OslAcpiPresent;
const BOOLEAN FwUefiFirmware = TRUE;
const PFN_NUMBER MmArchMaxRamdiskPage = MAXULONG;
PCM_FRAMEBUF_DEVICE_DATA FrameBufferData;
PVOID (*FsMemoryReader)(PCSTR Path, PULONG Size);
PCWSTR FsMemoryDriverName;
ULONG_PTR VramAddress;
ULONG VramSize;

VOID FwPrepareNetworkAdapters(VOID) { }
VOID FwDebugPrint(PCSTR Text) { }
VOID UdpLogWrite(PCSTR Text) { }
VOID BootLogWrite(PCSTR Text) { }
VOID UefiSerialPutChar(UCHAR Character) { }
VOID UefiSerialMirror(const CHAR16* Text) { }
BOOLEAN FwArchMemoryUsable(ULONGLONG Address, ULONGLONG Size) { return TRUE; }
VOID AppendBootTimeOptions(PSTR Options, SIZE_T Size, PBM_STARTUP Startup) { }
PCWSTR FwGetLoadOptions(PULONG Chars) { *Chars = 0; return NULL; }
PVOID BcdReadStoreFile(PVOID Device, PCWSTR Path, PULONG Size) { return &Entry; }
BOOLEAN BcdOpenStore(PVOID Base, ULONG Size) { return TRUE; }
ULONG BmEnumerateEntries(PBM_ENTRY Entries, ULONG Max, PULONG Default) { *Entries = Entry; *Default = 0; return 1; }
BOOLEAN OslNarrow(PSTR Narrow, ULONG Size, PCWSTR Wide)
{
    while ((*Narrow++ = (CHAR)*Wide++) != ANSI_NULL)
        ;
    return TRUE;
}
BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt)
{
    *Number = 1;
    *IsGpt = FALSE;
    RtlZeroMemory(Signature, 16);
    memcpy(Signature, Image + 0x1B8, sizeof(ULONG));
    return TRUE;
}
NTSTATUS NTAPI RtlGUIDFromString(PUNICODE_STRING String, GUID* Guid) { return STATUS_INVALID_PARAMETER; }
ULONG OslQueryDpi(VOID) { return 0; }
BOOLEAN FwGetTime(PTIME_FIELDS Time) { return FALSE; }
BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time) { return FALSE; }
VOID PeSetSystemRoot(PCSTR SystemRoot) { }
PCONFIGURATION_COMPONENT_DATA OslBuildConfigurationTree(PLOADER_PARAMETER_BLOCK LoaderBlock) { return NULL; }
VOID OslConvertConfigurationTree(VOID) { }
BOOLEAN FwGetFirmwareResource(ULONG Index, PLOADER_FIRMWARE_RESOURCE Resource) { return FALSE; }
PVOID FwGetSmbiosEntryPoint(VOID) { return NULL; }
PVOID VaToPa(PVOID Va) { return Va; }
PVOID PaToVa(PVOID Pa) { return Pa; }
VOID OslConvertList(PLIST_ENTRY ListHead) { }
PVOID MmHeapAllocate(SIZE_T Size) { return calloc(1, Size); }
PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    if (Type != LoaderXIPRom)
        return calloc(1, Size);
    HOST_CHECK(!Memory);
    return NoMemory ? NULL : (Memory = malloc(Size));
}
PVOID MmAllocateHighMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type) { return MmAllocateMemoryWithType(Size, Type); }
VOID OslResumeFromHibernation(PDK_DEVICE OsDevice) { Resumes++; }
VOID OslInstallImage(PDK_DEVICE OsDevice, PCSTR SystemRoot, PCSTR ImagePath, PCSTR ImageHash, BOOLEAN Undo) { Installs++; }

BOOLEAN OslGetParameters(PBM_ENTRY BootEntry, POSL_PARAMETERS Parameters)
{
    RtlZeroMemory(Parameters, sizeof(*Parameters));
    Parameters->OsDevice.Type = BcdDeviceMbrPartition;
    Parameters->OsDevice.Signature = DISK_SIGNATURE;
    Parameters->OsDevice.PartitionOffset = OS_SECTOR * SECTOR;
    wcscpy(Parameters->SystemRoot, L"\\Windows");
    wcscpy(Parameters->LoadOptions, L"INSTALLIMAGE=\\update.wim");
    return TRUE;
}

/* The last step of the real OslMain the test needs: the device everything else is read from */
BOOLEAN OslLoadSystemHive(PLOADER_PARAMETER_BLOCK LoaderBlock, PDK_DEVICE Device, PCSTR SystemRoot)
{
    Starts++;
    Started = *Device;
    return FALSE;
}

static EFI_STATUS EFIAPI ReadBlocks(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId, EFI_LBA Lba, UINTN Size, VOID *Buffer)
{
    if (This == &Handles[0].BlockIo)
    {
        RtlZeroMemory(Buffer, Size);
        return EFI_SUCCESS;
    }
    if (BadSector != 0 && Lba <= BadSector && Lba + Size / SECTOR > BadSector)
        return EFI_DEVICE_ERROR;
    if (Lba >= DISK_SECTORS || Size / SECTOR > DISK_SECTORS - Lba)
        return EFI_INVALID_PARAMETER;
    RtlCopyMemory(Buffer, Image + Lba * SECTOR, Size);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI HandleProtocol(EFI_HANDLE Handle, EFI_GUID *Protocol, VOID **Interface)
{
    TEST_HANDLE* Object = Handle;

    if (!memcmp(Protocol, &LoadedImageGuid, sizeof(*Protocol)) && Handle == &LoadedImage)
        *Interface = &LoadedImage;
    else if (!memcmp(Protocol, &BlockIoGuid, sizeof(*Protocol)) && Handle != &LoadedImage)
        *Interface = &Object->BlockIo;
    else if (!memcmp(Protocol, &PathGuid, sizeof(*Protocol)) && Handle != &LoadedImage)
        *Interface = Object->Path;
    else
        return EFI_UNSUPPORTED;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI LocateHandleBuffer(EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Protocol, VOID *Key, UINTN *Count,
                                            EFI_HANDLE **Buffer)
{
    ULONG i;

    *Count = ARRAYSIZE(Handles);
    *Buffer = malloc(sizeof(EFI_HANDLE) * ARRAYSIZE(Handles));
    for (i = 0; i < ARRAYSIZE(Handles); i++)
        (*Buffer)[i] = &Handles[i];
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI AllocatePool(EFI_MEMORY_TYPE Type, UINTN Size, VOID **Buffer)
{
    *Buffer = malloc(Size);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FreePool(VOID *Buffer) { free(Buffer); return EFI_SUCCESS; }

static EFI_STATUS EFIAPI AllocatePages(EFI_ALLOCATE_TYPE Type, EFI_MEMORY_TYPE Memory, UINTN Pages,
                                       EFI_PHYSICAL_ADDRESS *Address)
{
    *Address = (ULONG_PTR)malloc(Pages * EFI_PAGE_SIZE);
    return EFI_SUCCESS;
}

static PUCHAR AddNode(PUCHAR Node, UCHAR Type, UCHAR SubType, const VOID* Data, UCHAR Size)
{
    Node[0] = Type;
    Node[1] = SubType;
    Node[2] = Size + sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Node[3] = 0;
    if (Size != 0)
        memcpy(Node + sizeof(EFI_DEVICE_PATH_PROTOCOL), Data, Size);
    return Node + Node[2];
}

static VOID AddHandle(ULONG Index, const EFI_GUID* Vendor, ULONGLONG Sectors)
{
    static const UCHAR Pci[2] = {0, 1}, Usb[2] = {3, 0};
    TEST_HANDLE* Handle = &Handles[Index];
    HARDDRIVE_DEVICE_PATH Partition = {.PartitionNumber = 1, .PartitionStart = ESP_SECTOR, .PartitionSize = 8,
                                       .MBRType = MBR_TYPE_PCAT, .SignatureType = SIGNATURE_TYPE_MBR};
    PUCHAR Node = Handle->Path;

    RtlZeroMemory(Handle, sizeof(*Handle));
    Handle->BlockIo.Media = &Handle->Media;
    Handle->BlockIo.ReadBlocks = ReadBlocks;
    Handle->Media.MediaPresent = TRUE;
    Handle->Media.BlockSize = SECTOR;
    Handle->Media.LastBlock = Sectors - 1;
    Handle->Media.LogicalPartition = Index == 2;
    if (Vendor)
    {
        Node = AddNode(Node, HARDWARE_DEVICE_PATH, HW_VENDOR_DP, Vendor, sizeof(*Vendor));
    }
    else
    {
        Node = AddNode(Node, HARDWARE_DEVICE_PATH, HW_PCI_DP, Pci, sizeof(Pci));
        Node = AddNode(Node, MESSAGING_DEVICE_PATH, Index == 0 ? MSG_SASEX_DP : MSG_USB_DP, Usb, sizeof(Usb));
    }
    if (Index == 2)
    {
        memcpy(Partition.Signature, Image + 0x1B8, sizeof(ULONG));
        Node = AddNode(Node, MEDIA_DEVICE_PATH, MEDIA_HARDDRIVE_DP, (PUCHAR)&Partition + sizeof(EFI_DEVICE_PATH_PROTOCOL),
                       sizeof(Partition) - sizeof(EFI_DEVICE_PATH_PROTOCOL));
    }
    AddNode(Node, END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, NULL, 0);
}

static VOID AddPartition(ULONG Index, UCHAR Type, ULONG Start, ULONG Sectors)
{
    PUCHAR Slot = Image + 0x1BE + Index * 16;

    Slot[4] = Type;
    memcpy(Slot + 8, &Start, sizeof(Start));
    memcpy(Slot + 12, &Sectors, sizeof(Sectors));
}

static VOID Start(const EFI_GUID* Vendor, ULONG OsSectors)
{
    ULONG Signature = DISK_SIGNATURE, i;

    for (i = 0; i < sizeof(Image); i++)
        Image[i] = (UCHAR)(i * 31 + i / SECTOR);
    RtlZeroMemory(Image, SECTOR);
    memcpy(Image + 0x1B8, &Signature, sizeof(Signature));
    AddPartition(0, 0xEF, ESP_SECTOR, 8);
    AddPartition(1, 0x07, OS_SECTOR, OsSectors);
    Image[0x1FE] = 0x55;
    Image[0x1FF] = 0xAA;

    AddHandle(0, NULL, DISK_SECTORS);
    AddHandle(1, Vendor, OS_SECTOR + (ULONGLONG)OsSectors);
    AddHandle(2, Vendor, 8);
    OslMain();
}

static VOID CheckNames(PCSTR Name, PCSTR Boot, PCSTR Hal)
{
    PLOADER_PARAMETER_BLOCK LoaderBlock = OslAllocateLoaderBlock();

    HOST_CHECK(OslFinalizeLoaderBlock(LoaderBlock, &Started, "\\Windows\\", ""));
    HOST_CHECK_MSG(!strcmp(LoaderBlock->ArcBootDeviceName, Boot), "%s: boot device %s", Name, LoaderBlock->ArcBootDeviceName);
    HOST_CHECK_MSG(!strcmp(LoaderBlock->ArcHalDeviceName, Hal), "%s: HAL device %s", Name, LoaderBlock->ArcHalDeviceName);
}

static VOID CheckFromDisk(PCSTR Name, const EFI_GUID* Vendor)
{
    Start(Vendor, OS_SECTORS);
    HOST_CHECK_MSG(Starts == 1 && !Started.Memory && !Memory, "%s: %u starts, memory %p", Name, Starts, Started.Memory);
    HOST_CHECK_MSG(Resumes == 1 && Installs == 1, "%s: %u resumes, %u installs", Name, Resumes, Installs);
    CheckNames(Name, "multi(0)disk(0)rdisk(1)partition(2)", "multi(0)disk(0)rdisk(1)partition(1)");
}

static VOID CheckFromMemory(VOID)
{
    PCSTR Name = "virtual disk";
    PUCHAR Table;
    ULONG First, Count, Signature;

    Start(&VentoyGuid, OS_SECTORS);
    HOST_CHECK_MSG(Starts == 1 && Started.Memory && Started.Memory == Memory, "%s: %u starts, memory %p", Name, Starts, Started.Memory);
    HOST_CHECK_MSG(Resumes == 0 && Installs == 0, "%s: %u resumes, %u installs", Name, Resumes, Installs);
    CheckNames(Name, "ramdisk(0)", "ramdisk(0)");
    if (!Started.Memory)
        return;

    HOST_CHECK(Started.Offset == VOLUME_START && Started.Length == OS_SECTORS * SECTOR && Started.BlockSize == SECTOR);
    HOST_CHECK(!memcmp(Started.Memory + VOLUME_START, Image + OS_SECTOR * SECTOR, OS_SECTORS * SECTOR));
    HOST_CHECK(!FsMemoryReader);

    Table = Started.Memory + 0x1BE;
    memcpy(&Signature, Started.Memory + 0x1B8, sizeof(Signature));
    memcpy(&First, Table + 8, sizeof(First));
    memcpy(&Count, Table + 12, sizeof(Count));
    HOST_CHECK(Signature == DISK_SIGNATURE && Started.Memory[0x1FE] == 0x55 && Started.Memory[0x1FF] == 0xAA);
    HOST_CHECK(Table[4] == 0x07 && First == VOLUME_START / SECTOR && Count == OS_SECTORS);
    HOST_CHECK(Table[16 + 4] == 0 && Table[32 + 4] == 0 && Table[48 + 4] == 0);
}

static VOID CheckRefused(PCSTR Name, ULONG OsSectors)
{
    Start(&VentoyGuid, OsSectors);
    HOST_CHECK_MSG(Starts == 0, "%s: started from a disk that is gone once the kernel runs", Name);
}

int main(int argc, char **argv)
{
    PCSTR Case = argc > 1 ? argv[1] : "";

    GlobalSystemTable = &SystemTable;
    GlobalImageHandle = &LoadedImage;
    LoadedImage.DeviceHandle = &Handles[2];
    BootServices.HandleProtocol = HandleProtocol;
    BootServices.LocateHandleBuffer = LocateHandleBuffer;
    BootServices.AllocatePool = AllocatePool;
    BootServices.FreePool = FreePool;
    BootServices.AllocatePages = AllocatePages;

    NoMemory = !strcmp(Case, "nomemory");
    if (!strcmp(Case, "badsector"))
        BadSector = OS_SECTOR + OS_SECTORS - 1;

    if (!strcmp(Case, "usb"))
        CheckFromDisk("USB disk", NULL);
    else if (!strcmp(Case, "vendor"))
        CheckFromDisk("disk of another vendor path", &OtherGuid);
    else if (!strcmp(Case, "virtual"))
        CheckFromMemory();
    else if (NoMemory || BadSector != 0)
        CheckRefused(Case, OS_SECTORS);
    else if (!strcmp(Case, "huge"))
        CheckRefused(Case, HUGE_SECTORS);
    else
        return 2;
    return HOST_CHECK_DONE();
}
