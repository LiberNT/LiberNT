/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SYSTEM hive, national language data and boot driver loading
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winload.h"
#include "../lib/hive.h"
#include "drivers.h"

#define OSL_SYSTEM_HIVE     "system32\\config\\SYSTEM"
#define OSL_SYSTEM_HIVE_LOG "system32\\config\\SYSTEM.LOG1"
#define OSL_NLS_NAME_CHARS 32
#define OSL_RECOVERED_BY_LOG 1
#define OSL_NLS_ANSI       0
#define OSL_NLS_OEM        1
#define OSL_NLS_CASE       2
#define OSL_NLS_FILES      3
#define OSL_DEFAULT_DPI    LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT

static RG_HIVE OslHive;
static ULONG OslControlSet = RG_NONE;

static
PVOID
OslLoadFile(
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot,
    _In_ PCSTR RelativePath,
    _In_ TYPE_OF_MEMORY MemoryType,
    _Out_ PULONG Size)
{
    CHAR Path[OSL_PATH_CHARS];
    PVOID File, Memory;

    *Size = 0;

    if (!NT_SUCCESS(RtlStringCbPrintfA(Path, sizeof(Path), "%s%s", SystemRoot, RelativePath)))
        return NULL;

    File = FsReadFileA(Device, Path, Size);
    if (!File)
        return NULL;

    Memory = MmAllocateMemoryWithType(*Size, MemoryType);
    if (Memory)
        RtlCopyMemory(Memory, File, *Size);

    FwFreePages(File, *Size);
    return Memory;
}

static
BOOLEAN
OslRecoverSystemHive(
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot,
    _Inout_ PVOID* Hive,
    _Inout_ PULONG Size)
{
    CHAR Path[OSL_PATH_CHARS];
    PVOID Log, Grown;
    ULONG LogSize, NewSize;
    BOOLEAN Recovered = FALSE;

    if (!NT_SUCCESS(RtlStringCbPrintfA(Path, sizeof(Path), "%s%s", SystemRoot, OSL_SYSTEM_HIVE_LOG)))
        return FALSE;

    Log = FsReadFileA(Device, Path, &LogSize);
    if (!Log)
        return FALSE;

    if (RgMeasureLog(*Hive, *Size, Log, LogSize, &NewSize))
    {
        if (NewSize > *Size)
        {
            Grown = MmAllocateMemoryWithType(NewSize, LoaderRegistryData);
            if (Grown)
            {
                RtlCopyMemory(Grown, *Hive, *Size);
                RtlZeroMemory((PUCHAR)Grown + *Size, NewSize - *Size);
                MmFreeMemory(*Hive);
                *Hive = Grown;
                *Size = NewSize;
            }
        }

        if (NewSize <= *Size)
            Recovered = RgReplayLog(*Hive, *Size, Log, LogSize);
    }

    FwFreePages(Log, LogSize);
    return Recovered;
}

BOOLEAN
OslLoadSystemHive(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot)
{
    BOOLEAN Recovered = FALSE;
    PVOID Hive;
    ULONG Size;

    Hive = OslLoadFile(Device, SystemRoot, OSL_SYSTEM_HIVE, LoaderRegistryData, &Size);
    if (!Hive || Size < RG_BASE_SIZE)
        return FALSE;

    if (((PRG_BASE)Hive)->Sequence1 != ((PRG_BASE)Hive)->Sequence2)
        Recovered = OslRecoverSystemHive(Device, SystemRoot, &Hive, &Size);

    if (!RgOpen(&OslHive, Hive, Size))
    {
        if (Recovered ||
            !OslRecoverSystemHive(Device, SystemRoot, &Hive, &Size) ||
            !RgOpen(&OslHive, Hive, Size))
        {
            return FALSE;
        }

        Recovered = TRUE;
    }

    ((PRG_BASE)Hive)->BootRecover = Recovered ? OSL_RECOVERED_BY_LOG : 0;

    OslControlSet = OslFindControlSet(&OslHive);
    if (OslControlSet == RG_NONE)
        return FALSE;

    LoaderBlock->RegistryBase = PaToVa(Hive);
    LoaderBlock->RegistryLength = Size;
    return TRUE;
}

static
ULONG
OslOpenControlKey(
    _In_ PCWSTR First,
    _In_opt_ PCWSTR Second,
    _In_opt_ PCWSTR Third)
{
    ULONG Key = RgFindKey(&OslHive, OslControlSet, First);

    if (Second)
        Key = RgFindKey(&OslHive, Key, Second);
    if (Third)
        Key = RgFindKey(&OslHive, Key, Third);

    return Key;
}

static
BOOLEAN
OslQueryString(
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_writes_z_(Chars) PWSTR Buffer,
    _In_ ULONG Chars)
{
    RG_VALUE Value;

    if (!RgFindValue(&OslHive, Key, Name, &Value) || Value.Type != REG_SZ)
        return FALSE;

    return NT_SUCCESS(RtlStringCchCopyNW(Buffer, Chars, (PCWSTR)Value.Data, Value.Length / sizeof(WCHAR)));
}

ULONG
OslQueryDpi(VOID)
{
    WCHAR Profile[8];
    RG_VALUE Value;
    ULONG Key;
    ULONG Current = 0;

    Key = OslOpenControlKey(L"Control", L"IDConfigDB", NULL);
    if (RgFindValue(&OslHive, Key, L"CurrentConfig", &Value) &&
        Value.Type == REG_DWORD &&
        Value.Length == sizeof(ULONG))
    {
        Current = LeUlong(Value.Data);
    }

    RtlStringCchPrintfW(Profile, RTL_NUMBER_OF(Profile), L"%04lu", Current);
    Key = OslOpenControlKey(L"Hardware Profiles", Profile, L"Software");
    Key = RgFindKey(&OslHive, Key, L"Fonts");
    if (!RgFindValue(&OslHive, Key, L"LogPixels", &Value) ||
        Value.Type != REG_DWORD ||
        Value.Length != sizeof(ULONG) ||
        LeUlong(Value.Data) < LOADER_PARAMETER_FRAMEBUFFER_DPI_MIN ||
        LeUlong(Value.Data) > LOADER_PARAMETER_FRAMEBUFFER_DPI_MAX)
    {
        return OSL_DEFAULT_DPI;
    }

    return LeUlong(Value.Data);
}

static
BOOLEAN
OslQueryNlsFile(
    _In_ PCWSTR Group,
    _In_ PCWSTR Selector,
    _Out_writes_z_(Chars) PSTR FileName,
    _In_ ULONG Chars)
{
    WCHAR Name[OSL_NLS_NAME_CHARS];
    WCHAR File[OSL_NLS_NAME_CHARS];
    ULONG Key = OslOpenControlKey(L"Control", L"NLS", Group);

    if (!OslQueryString(Key, Selector, Name, RTL_NUMBER_OF(Name)) ||
        !OslQueryString(Key, Name, File, RTL_NUMBER_OF(File)))
    {
        return FALSE;
    }

    return NT_SUCCESS(RtlStringCchPrintfA(FileName, Chars, "system32\\%ws", File));
}

BOOLEAN
OslLoadNlsData(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot)
{
    CHAR Names[OSL_NLS_FILES][OSL_PATH_CHARS];
    CHAR Path[OSL_PATH_CHARS];
    PNLS_DATA_BLOCK Nls = LoaderBlock->NlsData;
    PVOID Files[OSL_NLS_FILES] = {NULL};
    ULONG Sizes[OSL_NLS_FILES] = {0};
    ULONG Offsets[OSL_NLS_FILES];
    PUCHAR Block;
    ULONG Total = 0;
    ULONG i;
    BOOLEAN Loaded = TRUE;

    if (!OslQueryNlsFile(L"CodePage", L"ACP", Names[OSL_NLS_ANSI], sizeof(Names[0])) ||
        !OslQueryNlsFile(L"CodePage", L"OEMCP", Names[OSL_NLS_OEM], sizeof(Names[0])) ||
        !OslQueryNlsFile(L"Language", L"Default", Names[OSL_NLS_CASE], sizeof(Names[0])))
    {
        return FALSE;
    }

    for (i = 0; i < OSL_NLS_FILES; i++)
    {
        if (i == OSL_NLS_OEM && _stricmp(Names[OSL_NLS_OEM], Names[OSL_NLS_ANSI]) == 0)
        {
            Offsets[i] = Offsets[OSL_NLS_ANSI];
            continue;
        }

        RtlStringCbPrintfA(Path, sizeof(Path), "%s%s", SystemRoot, Names[i]);
        Files[i] = FsReadFileA(Device, Path, &Sizes[i]);
        if (!Files[i] || !Sizes[i] || Sizes[i] > MAXULONG - Total - (MM_PAGE_SIZE - 1))
        {
            FwPrint(L"%hs could not be read or has an invalid size.\r\n", Path);
            Loaded = FALSE;
            break;
        }

        Offsets[i] = Total;
        Total += ALIGN_UP_BY(Sizes[i], MM_PAGE_SIZE);
    }

    Block = Loaded ? MmAllocateMemoryWithType(Total, LoaderNlsData) : NULL;

    for (i = 0; i < OSL_NLS_FILES; i++)
    {
        if (!Files[i])
            continue;

        if (Block)
        {
            ULONG Padding = ALIGN_UP_BY(Sizes[i], MM_PAGE_SIZE) - Sizes[i];

            RtlCopyMemory(Block + Offsets[i], Files[i], Sizes[i]);
            RtlZeroMemory(Block + Offsets[i] + Sizes[i], Padding);
        }

        FwFreePages(Files[i], Sizes[i]);
    }

    if (!Block)
        return FALSE;

    Nls->AnsiCodePageData = PaToVa(Block + Offsets[OSL_NLS_ANSI]);
    Nls->OemCodePageData = PaToVa(Block + Offsets[OSL_NLS_OEM]);
    Nls->UnicodeCodePageData = PaToVa(Block + Offsets[OSL_NLS_CASE]);
    return TRUE;
}

static const PCWSTR OslLegacyBootServices[] =
{
    L"Floppy",
    L"Vga",
    L"VgaSave",
    L"Sacdrv",
};

static
VOID
OslDisableLegacyBootServices(VOID)
{
    ULONG Services, Service, Index;
    RG_VALUE Start;

    Services = RgFindKey(&OslHive, OslControlSet, L"Services");
    for (Index = 0; Index < RTL_NUMBER_OF(OslLegacyBootServices); Index++)
    {
        Service = RgFindKey(&OslHive, Services, OslLegacyBootServices[Index]);
        if (RgFindValue(&OslHive, Service, L"Start", &Start) &&
            Start.Type == REG_DWORD &&
            Start.Length == sizeof(ULONG))
        {
            *(PULONG)Start.Data = SERVICE_DISABLED;
        }
    }
}

/* A RAM disk boot takes its image from the boot partition */
static
ULONG
OslGetBootScenarioFlags(
    _In_ PDK_DEVICE Device)
{
    DK_DEVICE BootPartition;
    BOOLEAN Xhci;

    if (Device->Memory)
    {
        if (!DkLocateBootPartition(&BootPartition))
            return 0;
        Device = &BootPartition;
    }

    if (!FwIsUsbDisk(Device, &Xhci))
        return 0;

    return CM_SERVICE_USB_DISK_BOOT_LOAD | (Xhci ? CM_SERVICE_USB3_DISK_BOOT_LOAD : 0);
}

BOOLEAN
OslLoadBootDrivers(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot)
{
    CHAR Directory[OSL_PATH_CHARS], RelativePath[OSL_PATH_CHARS];
    PLIST_ENTRY Head = &LoaderBlock->BootDriverListHead;
    PLIST_ENTRY Link, Next;
    PBOOT_DRIVER_LIST_ENTRY Driver;
    PKLDR_DATA_TABLE_ENTRY Module;
    PSTR FileName;
    ULONG BootFlags;

    OslDisableLegacyBootServices();

    BootFlags = OslGetBootScenarioFlags(Device);
    OslTrace("OS loader: boot scenario flags 0x%lx", BootFlags);
    if (!OslListBootDrivers(&OslHive, OslControlSet, BootFlags, FsGetDriverName(Device), Head))
        return FALSE;

    for (Link = Head->Flink; Link != Head; Link = Next)
    {
        Next = Link->Flink;
        Driver = CONTAINING_RECORD(Link, BOOT_DRIVER_LIST_ENTRY, Link);

        if (!NT_SUCCESS(RtlStringCbPrintfA(RelativePath, sizeof(RelativePath), "%wZ", &Driver->FilePath)))
        {
            RemoveEntryList(Link);
            continue;
        }

        FileName = strrchr(RelativePath, '\\');
        FileName = FileName ? FileName + 1 : RelativePath;

        if (!NT_SUCCESS(RtlStringCbPrintfA(Directory, sizeof(Directory), "%s%s", SystemRoot, RelativePath)))
        {
            RemoveEntryList(Link);
            continue;
        }
        Directory[strlen(SystemRoot) + (FileName - RelativePath)] = ANSI_NULL;

        if (!PeLoadModule(&LoaderBlock->LoadOrderListHead,
                          Device,
                          Directory,
                          FileName,
                          FileName,
                          LoaderBootDriver,
                          0,
                          &Module))
        {
            FwPrint(L"The boot driver %wZ could not be loaded.\r\n", &Driver->FilePath);
            RemoveEntryList(Link);
            continue;
        }

        Driver->LdrEntry = PaToVa(Module);
        Driver->RegistryPath.Buffer = PaToVa(Driver->RegistryPath.Buffer);
        Driver->FilePath.Buffer = PaToVa(Driver->FilePath.Buffer);
    }

    return TRUE;
}

VOID
OslLoadHalExtensions(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR Directory)
{
    PLIST_ENTRY Head = &LoaderBlock->Extension->HalExtensionModuleList;
    PHAL_EXTENSION_MODULE_ENTRY Entry;
    PKLDR_DATA_TABLE_ENTRY Module;
    PVOID Initialize;
    CHAR FileName[OSL_PATH_CHARS];
    PCWSTR Name, End;
    RG_VALUE Value;
    ULONG Index;

    /* FIXME: Windows registers its HAL extensions in a way it does not document; this list is LiberNT's. */
    if (!RgFindValue(&OslHive, OslOpenControlKey(L"Control", L"HAL", NULL), L"Extensions", &Value) ||
        Value.Type != REG_MULTI_SZ)
    {
        return;
    }

    Name = (PCWSTR)Value.Data;
    End = Name + Value.Length / sizeof(WCHAR);
    for (; Name < End && *Name != UNICODE_NULL; Name += Index + 1)
    {
        for (Index = 0; Name + Index < End && Name[Index] != UNICODE_NULL; Index++);
        if (Name + Index == End)
            return;
        if (!NT_SUCCESS(RtlStringCbPrintfA(FileName, sizeof(FileName), "%ws", Name)))
            continue;

        if (!PeLoadModule(&LoaderBlock->LoadOrderListHead,
                          Device,
                          Directory,
                          FileName,
                          FileName,
                          LoaderHalCode,
                          0,
                          &Module) ||
            !PeResolveImports(&LoaderBlock->LoadOrderListHead, Device, Directory, Module))
        {
            FwPrint(L"The HAL extension %hs could not be loaded.\r\n", FileName);
            continue;
        }

        Initialize = PeGetExport(&LoaderBlock->LoadOrderListHead, Module, "HalExtensionInitialize");
        if (!Initialize)
        {
            FwPrint(L"The HAL extension %hs exports no HalExtensionInitialize.\r\n", FileName);
            continue;
        }

        Entry = MmHeapAllocate(sizeof(*Entry));
        if (!Entry)
            return;
        Entry->LdrEntry = PaToVa(Module);
        Entry->InitializeRoutine = Initialize;
        Entry->Phase1InitializeRoutine = PeGetExport(&LoaderBlock->LoadOrderListHead, Module, "HalExtensionPhase1Initialize");
        InsertTailList(Head, &Entry->Link);
    }
}

VOID
OslLoadDriverDatabase(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR SystemRoot)
{
    PVOID Database;
    ULONG Size;

    Database = OslLoadFile(Device, SystemRoot, "AppPatch\\drvmain.sdb", LoaderRegistryData, &Size);
    if (!Database)
        return;

    LoaderBlock->Extension->DrvDBImage = PaToVa(Database);
    LoaderBlock->Extension->DrvDBSize = Size;
}
