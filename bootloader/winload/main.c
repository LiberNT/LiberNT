/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Operating system loader main routine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winload.h"
#include <libernt/kdboot.h>

#define OSL_STACK_SIZE    0x40000
#define OSL_MAX_ENTRIES   16
#define OSL_KERNEL_MODULE "ntoskrnl.exe"
#define OSL_HAL_MODULE    "hal.dll"
#define OSL_VIDEO_MODULE  "bootvid.dll"
#define OSL_FRAMEBUFFER_VIDEO_FILE "lfbbvid.dll"
#define OSL_RAMDISK_SIZE_OPTION "RDRAMSIZE="
#define OSL_DOWNLOAD_URL_OPTION "HTTPBOOTURL="
#define OSL_DOWNLOAD_ADDRESS_OPTION "HTTPBOOTIP="
#define OSL_SYNC_URL_OPTION "HTTPSYNCURL="
#define OSL_INSTALL_IMAGE_OPTION "INSTALLIMAGE="
#define OSL_INSTALL_HASH_OPTION "INSTALLSHA256="
#define OSL_ADDRESS_CHARS 64
#define OSL_HASH_CHARS    80
#define OSL_DEBUG_PORT_OPTION "DEBUGPORT="
#define OSL_DEBUG_MODULE  "kdcom.dll"
#define OSL_NETWORK_DEBUG_FILE "kdnet.dll"
#define OSL_STARTUP_PREFIX_CHARS (RTL_NUMBER_OF(BM_STARTUP_OPTION) - 1)

PVOID BasicStack;
PVOID UefiServiceStack;

static const PCWSTR OslStorePaths[] =
{
    L"\\EFI\\LiberNT\\Boot\\BCD",
    L"\\EFI\\Microsoft\\Boot\\BCD",
    L"\\Boot\\BCD",
};

static const PCSTR OslNetworkDebugExtensions[] =
{
    "kd_02_10ec.dll",
    "kd_02_1af4.dll",
    "kd_02_8086.dll",
    "kd_8003_1055.dll",
    "kd_8003_1de4.dll",
    "kd_fdt_apple_t8103-dwc3.dll",
    "kd_fdt_spacemit_k1x-emac.dll",
    "kd_usbnet.dll"
};

static BM_ENTRY OslEntries[OSL_MAX_ENTRIES];
static OSL_PARAMETERS OslParameters;
static BM_STARTUP OslStartup;

VOID
OslTrace(
    _In_z_ _Printf_format_string_ PCSTR Format,
    ...)
{
    CHAR Text[OSL_OPTIONS_CHARS];
    va_list Arguments;

    va_start(Arguments, Format);
    RtlStringCbVPrintfA(Text, sizeof(Text) - 1, Format, Arguments);
    va_end(Arguments);

    RtlStringCbCatA(Text, sizeof(Text), "\n");
    FwDebugPrint(Text);
}

VOID
UiMessageBox(
    _In_ PCSTR Format,
    ...)
{
    CHAR Text[OSL_OPTIONS_CHARS];
    va_list Arguments;

    va_start(Arguments, Format);
    RtlStringCbVPrintfA(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);

    FwPrint(L"%hs\r\n", Text);
}

static
VOID
OslParseStartup(
    _In_reads_(Chars) PCWSTR Text,
    _In_ ULONG Chars)
{
    ULONG i;

    OslStartup.Profile = 0;

    for (i = 0; i < Chars && Text[i] >= L'0' && Text[i] <= L'9'; i++)
        OslStartup.Profile = OslStartup.Profile * 10 + (Text[i] - L'0');
}

static
BOOLEAN
OslNetworkBootParameters(
    _Out_ POSL_PARAMETERS Parameters,
    _In_opt_ PCWSTR Override)
{
    WCHAR LoadOptions[BM_LOAD_OPTIONS_CHARS];

    if (Override)
    {
        if (!NT_SUCCESS(RtlStringCchCopyW(LoadOptions, RTL_NUMBER_OF(LoadOptions), Override)))
            return FALSE;
    }
    else
    {
#ifdef OSL_NETBOOT_URL
#ifdef OSL_NETBOOT_ADDRESS
        if (!NT_SUCCESS(RtlStringCchPrintfW(LoadOptions, RTL_NUMBER_OF(LoadOptions),
                                            L"MININT RDRAMSIZE=%hs HTTPBOOTURL=%hs HTTPBOOTIP=%hs",
                                            OSL_NETBOOT_RAMDISK_EXTRA, OSL_NETBOOT_URL, OSL_NETBOOT_ADDRESS)))
#else
        if (!NT_SUCCESS(RtlStringCchPrintfW(LoadOptions, RTL_NUMBER_OF(LoadOptions),
                                            L"MININT RDRAMSIZE=%hs HTTPBOOTURL=%hs",
                                            OSL_NETBOOT_RAMDISK_EXTRA, OSL_NETBOOT_URL)))
#endif
        {
            return FALSE;
        }
#else
        return FALSE;
#endif
    }

    if (!wcsstr(LoadOptions, L"HTTPBOOTURL="))
        return FALSE;

    RtlZeroMemory(Parameters, sizeof(*Parameters));
    Parameters->OsDevice.Type = BcdDeviceBoot;
    Parameters->OsDevice.Ramdisk = TRUE;
    RtlStringCchCopyW(Parameters->SystemRoot, RTL_NUMBER_OF(Parameters->SystemRoot), L"\\Windows");
    RtlStringCchCopyW(Parameters->KernelFile, RTL_NUMBER_OF(Parameters->KernelFile), L"ntoskrnl.exe");
    RtlStringCchCopyW(Parameters->HalFile, RTL_NUMBER_OF(Parameters->HalFile), L"hal.dll");
    RtlStringCchCopyW(Parameters->LoadOptions, RTL_NUMBER_OF(Parameters->LoadOptions), LoadOptions);
    return TRUE;
}

static
PBM_ENTRY
OslSelectEntry(
    _Out_ PBOOLEAN NetworkBoot)
{
    static WCHAR EditedOptions[BM_LOAD_OPTIONS_CHARS];
    const ULONG PrefixChars = RTL_NUMBER_OF(BM_LOAD_OPTIONS_PREFIX) - 1;
    PCWSTR Override = NULL;
    WCHAR StorePath[OSL_PATH_CHARS] = L"";
    WCHAR Id[BCD_ID_CHARS] = L"";
    PCWSTR Options;
    PVOID Store = NULL;
    ULONG Chars, Size, Count, Default, Start, i;

    *NetworkBoot = FALSE;
    Options = FwGetLoadOptions(&Chars);
    for (i = 0; Options && i < Chars && Options[i] != UNICODE_NULL; i++)
    {
        if (i != 0 && Options[i - 1] != L' ')
            continue;

        for (Start = i; i < Chars && Options[i] != UNICODE_NULL && Options[i] != L' '; i++)
            ;

        if (i - Start >= PrefixChars && _wcsnicmp(&Options[Start], BM_LOAD_OPTIONS_PREFIX, PrefixChars) == 0)
        {
            Start += PrefixChars;
            if (!NT_SUCCESS(RtlStringCchCopyNW(EditedOptions, RTL_NUMBER_OF(EditedOptions),
                                               Options + Start, Chars - Start)))
            {
                FwPrint(L"The boot options are too long.\r\n");
                return NULL;
            }
            Override = EditedOptions;
            break;
        }

        if (Options[Start] == L'{')
            RtlStringCchCopyNW(Id, RTL_NUMBER_OF(Id), &Options[Start], i - Start);
        else if (Options[Start] == L'\\')
            RtlStringCchCopyNW(StorePath, RTL_NUMBER_OF(StorePath), &Options[Start], i - Start);
        else if (i - Start > OSL_STARTUP_PREFIX_CHARS &&
                 _wcsnicmp(&Options[Start], BM_STARTUP_OPTION, OSL_STARTUP_PREFIX_CHARS) == 0)
            OslParseStartup(&Options[Start + OSL_STARTUP_PREFIX_CHARS], i - Start - OSL_STARTUP_PREFIX_CHARS);
        else if (i - Start == RTL_NUMBER_OF(BM_UNDO_UPDATE_OPTION) - 1 &&
                 _wcsnicmp(&Options[Start], BM_UNDO_UPDATE_OPTION, i - Start) == 0)
            OslStartup.UndoUpdate = TRUE;
        else if (i - Start == RTL_NUMBER_OF(BM_LAST_START_FAILED_OPTION) - 1 &&
                 _wcsnicmp(&Options[Start], BM_LAST_START_FAILED_OPTION, i - Start) == 0)
            OslStartup.LastStartFailed = TRUE;
    }

    if (StorePath[0] != UNICODE_NULL)
        Store = BcdReadStoreFile(NULL, StorePath, &Size);

    for (i = 0; i < RTL_NUMBER_OF(OslStorePaths) && !Store; i++)
        Store = BcdReadStoreFile(NULL, OslStorePaths[i], &Size);

    if (!Store || !BcdOpenStore(Store, Size))
    {
        /* Boot manager invocations carry object/store paths and must keep the edited-options checks. */
        if (Id[0] == UNICODE_NULL && StorePath[0] == UNICODE_NULL &&
            OslNetworkBootParameters(&OslParameters, Override))
        {
            *NetworkBoot = TRUE;
            OslTrace("OS loader: using network boot load options");
        }
        else
        {
            FwPrint(L"The Boot Configuration Data store is missing or corrupt.\r\n");
        }
        return NULL;
    }

    if (Id[0] != UNICODE_NULL)
    {
        if (BcdOpenObject(Id, &OslEntries[0].Object) &&
            OslEntries[0].Object.Type == BCD_OBJECT_OSLOADER)
        {
            RtlStringCchCopyW(OslEntries[0].Id, RTL_NUMBER_OF(OslEntries[0].Id), Id);
            OslEntries[0].EditedOptions = Override;
            return &OslEntries[0];
        }

        FwPrint(L"The boot entry %s is not an operating system loader entry.\r\n", Id);
        return NULL;
    }

    Count = BmEnumerateEntries(OslEntries, RTL_NUMBER_OF(OslEntries), &Default);
    if (Count == 0)
    {
        FwPrint(L"The Boot Configuration Data store has no operating system entry.\r\n");
        return NULL;
    }

    OslEntries[Default].EditedOptions = Override;
    return &OslEntries[Default];
}

static
ULONGLONG
OslGetRamdiskExtraBytes(
    _In_ PCSTR Options)
{
    PCSTR Text = strstr(Options, OSL_RAMDISK_SIZE_OPTION);
    ULONGLONG Size = 0;

    if (!Text)
        return 0;

    for (Text += sizeof(OSL_RAMDISK_SIZE_OPTION) - 1; *Text >= '0' && *Text <= '9'; Text++)
        Size = Size * 10 + (*Text - '0');

    if (*Text == 'G' || *Text == 'g')
        Size <<= 30;
    else if (*Text == 'M' || *Text == 'm')
        Size <<= 20;
    else if (*Text == 'K' || *Text == 'k')
        Size <<= 10;

    return Size;
}

static
BOOLEAN
OslGetOption(
    _In_ PCSTR Options,
    _In_ PCSTR Name,
    _Out_writes_z_(Size) PSTR Value,
    _In_ SIZE_T Size)
{
    PCSTR Text = strstr(Options, Name);
    SIZE_T i;

    if (!Text)
        return FALSE;

    Text += strlen(Name);
    for (i = 0; i < Size - 1 && Text[i] != ANSI_NULL && Text[i] != ' '; i++)
        Value[i] = Text[i];

    Value[i] = ANSI_NULL;
    return i != 0;
}

static
BOOLEAN
OslEditedOptionsAllowed(
    _In_ PBM_ENTRY Entry,
    _In_ PCSTR Edited)
{
    static const struct
    {
        PCSTR Name;
        SIZE_T Size;
    } Provisioning[] =
    {
        { OSL_DOWNLOAD_URL_OPTION, OSL_PATH_CHARS },
        { OSL_DOWNLOAD_ADDRESS_OPTION, OSL_ADDRESS_CHARS },
        { OSL_SYNC_URL_OPTION, OSL_PATH_CHARS },
        { OSL_INSTALL_IMAGE_OPTION, OSL_PATH_CHARS },
        { OSL_INSTALL_HASH_OPTION, OSL_HASH_CHARS }
    };
    static OSL_PARAMETERS StoredParameters;
    CHAR Stored[OSL_OPTIONS_CHARS], EditedValue[OSL_PATH_CHARS], StoredValue[OSL_PATH_CHARS];
    BM_ENTRY StoredEntry = *Entry;
    BOOLEAN InEdited, InStored;
    ULONG i;

    StoredEntry.EditedOptions = NULL;
    if (!OslGetParameters(&StoredEntry, &StoredParameters) ||
        !OslNarrow(Stored, sizeof(Stored), StoredParameters.LoadOptions))
    {
        return FALSE;
    }

    for (i = 0; i < RTL_NUMBER_OF(Provisioning); i++)
    {
        ASSERT(Provisioning[i].Size <= sizeof(EditedValue));
        InEdited = OslGetOption(Edited, Provisioning[i].Name, EditedValue, Provisioning[i].Size);
        InStored = OslGetOption(Stored, Provisioning[i].Name, StoredValue, Provisioning[i].Size);
        if (InEdited != InStored || (InEdited && strcmp(EditedValue, StoredValue) != 0))
            return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
OslHasDebugPort(
    _In_ PCSTR Options,
    _In_ PCSTR Port)
{
    SIZE_T Length = strlen(Port);
    PCSTR Text;

    for (Text = strstr(Options, OSL_DEBUG_PORT_OPTION); Text; Text = strstr(Text, OSL_DEBUG_PORT_OPTION))
    {
        Text += RTL_NUMBER_OF(OSL_DEBUG_PORT_OPTION) - 1;
        if (_strnicmp(Text, Port, Length) == 0 && (Text[Length] == ANSI_NULL || Text[Length] == ' '))
            return TRUE;
    }

    return FALSE;
}

static
BOOLEAN
OslDebugRequested(
    _In_ PCSTR Options)
{
    BOOLEAN Requested = FALSE;
    PCSTR Text = Options, End;
    SIZE_T Length;

    while (*Text)
    {
        while (*Text == ' ' || *Text == '/')
            Text++;

        for (End = Text; *End && *End != ' '; End++)
            ;

        Length = End - Text;
        if (Length == 7 && _strnicmp(Text, "NODEBUG", 7) == 0)
            return FALSE;

        if ((Length == 5 && _strnicmp(Text, "DEBUG", 5) == 0) ||
            (Length > 5 && _strnicmp(Text, "DEBUG=", 6) == 0) ||
            (Length >= RTL_NUMBER_OF(OSL_DEBUG_PORT_OPTION) - 1 &&
             _strnicmp(Text, OSL_DEBUG_PORT_OPTION, RTL_NUMBER_OF(OSL_DEBUG_PORT_OPTION) - 1) == 0))
        {
            Requested = TRUE;
        }

        Text = End;
    }

    return Requested;
}

static
BOOLEAN
OslLoadDebugTransport(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR Directory,
    _In_ BOOLEAN Network)
{
    PCSTR FileName = Network ? OSL_NETWORK_DEBUG_FILE : OSL_DEBUG_MODULE;
    PKLDR_DATA_TABLE_ENTRY Entry;
    ULONG i;

    if (!PeLoadModule(&LoaderBlock->LoadOrderListHead,
                      Device,
                      Directory,
                      FileName,
                      OSL_DEBUG_MODULE,
                      LoaderSystemCode,
                      LDRP_DRIVER_DEPENDENT_DLL,
                      &Entry))
    {
        FwPrint(L"%hs could not be loaded.\r\n", FileName);
        return FALSE;
    }

    if (!Network)
        return TRUE;

    for (i = 0; i < RTL_NUMBER_OF(OslNetworkDebugExtensions); i++)
    {
        PeLoadModule(&LoaderBlock->LoadOrderListHead,
                     Device,
                     Directory,
                     OslNetworkDebugExtensions[i],
                     OslNetworkDebugExtensions[i],
                     LoaderSystemCode,
                     LDRP_DRIVER_DEPENDENT_DLL,
                     &Entry);
    }
    return TRUE;
}

static
PKLDR_DATA_TABLE_ENTRY
OslLoadCoreImage(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PDK_DEVICE Device,
    _In_ PCSTR Directory,
    _In_ PCWSTR FileName,
    _In_ PCSTR ModuleName,
    _In_ TYPE_OF_MEMORY MemoryType)
{
    CHAR Path[OSL_PATH_CHARS], FullName[OSL_PATH_CHARS];
    PKLDR_DATA_TABLE_ENTRY Entry;
    PVOID Base;

    if (!NT_SUCCESS(RtlStringCbPrintfA(Path, sizeof(Path), "%s%ws", Directory, FileName)) ||
        !PeGetSystemPath(Path, FullName, sizeof(FullName)))
        return NULL;

    Base = PeLoadImage(Device, Path, MemoryType);
    if (!Base)
    {
        FwPrint(L"%hs could not be loaded.\r\n", Path);
        return NULL;
    }

    if (!PeLdrAllocateDataTableEntry(&LoaderBlock->LoadOrderListHead,
                                     ModuleName,
                                     FullName,
                                     PaToVa(Base),
                                     &Entry))
    {
        return NULL;
    }

    PeInitializeSecurityCookie(Entry);
    return Entry;
}

static
BOOLEAN
OslUsesFrameBufferVideo(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    ASSERT(LoaderBlock != NULL);

    return (FrameBufferData != NULL) || (LoaderBlock->FirmwareInformation.FirmwareTypeEfi != 0);
}

static
VOID
OslMain(VOID)
{
    CHAR SystemRoot[OSL_PATH_CHARS], Directory[OSL_PATH_CHARS], Options[OSL_OPTIONS_CHARS];
    CHAR Url[OSL_PATH_CHARS], Hash[OSL_HASH_CHARS];
#if DBG
    CHAR Address[OSL_ADDRESS_CHARS];
#endif
    PVOID Image = NULL;
    ULONG ImageSize = 0;
    PLOADER_PARAMETER_BLOCK LoaderBlock;
    PKLDR_DATA_TABLE_ENTRY Kernel, Hal, Video;
    PBM_ENTRY Entry;
    KD_BOOT_DEBUGGER Debugger;
    DK_DEVICE OsDevice;
    UNICODE_STRING EntryId;
    SIZE_T Length;
    BOOLEAN NetworkBoot = FALSE;

    OslTrace("OS loader: selecting the boot entry");
    Entry = OslSelectEntry(&NetworkBoot);
    if (!Entry && !NetworkBoot)
        return;

    OslTrace("OS loader: reading the boot entry");

    if (!NetworkBoot && !OslGetParameters(Entry, &OslParameters))
    {
        FwPrint(L"The boot entry has no usable OS device, system root or load options.\r\n");
        return;
    }

    if (!OslNarrow(SystemRoot, sizeof(SystemRoot) - 1, OslParameters.SystemRoot) ||
        !OslNarrow(Options, sizeof(Options), OslParameters.LoadOptions))
    {
        FwPrint(L"The boot entry has no usable OS device, system root or load options.\r\n");
        return;
    }

    if (!NetworkBoot && Entry->EditedOptions && !OslEditedOptionsAllowed(Entry, Options))
    {
        OslTrace("OS loader: refused the edited boot options");
        FwPrint(L"Edited boot options may not change where the system is downloaded, synchronized or installed from.\r\n");
        return;
    }

    AppendBootTimeOptions(Options, sizeof(Options), &OslStartup);
    Debugger = KdBootDebugger(Options);
#ifndef OSL_HAS_LIBERNT_DEBUGGER
    if (Debugger == KdBootLibernt)
    {
        FwPrint(L"This image was built without the LiberNT debugger.\r\n");
        return;
    }
#endif
#ifndef OSL_HAS_WINDBG
    if (Debugger == KdBootWinDbgSerial || Debugger == KdBootWinDbgNet)
    {
        FwPrint(L"This image was built without WinDbg target support.\r\n");
        return;
    }
#endif
    if (Debugger == KdBootInvalid)
    {
        FwPrint(L"Select DEBUGGER=LIBERNT or DEBUGGER=WINDBG with one DEBUGPORT=COMn or NET.\r\n");
        return;
    }
    if (!FwDebugEnabled && OslDebugRequested(Options))
    {
        FwDebugEnable();
        FwDebugAnnounce("LiberNT OS Loader", FALSE);
    }
    FwDebugScreen = OslHasDebugPort(Options, "SCREEN");

    Length = strlen(SystemRoot);
    if (Length == 0 || SystemRoot[Length - 1] != '\\')
        RtlStringCbCatA(SystemRoot, sizeof(SystemRoot), "\\");

    OslTrace("OS loader: system root %s, options %s", SystemRoot, Debugger == KdBootWinDbgNet ? "(KDNET)" : Options);

    FwPrepareNetworkAdapters();

    if (OslParameters.OsDevice.Ramdisk)
    {
#if DBG
        if (OslGetOption(Options, OSL_DOWNLOAD_URL_OPTION, Url, sizeof(Url)))
        {
            Image = FwDownloadFile(Url,
                                   OslGetOption(Options, OSL_DOWNLOAD_ADDRESS_OPTION, Address, sizeof(Address))
                                       ? Address : NULL,
                                   TRUE,
                                   NULL,
                                   NULL,
                                   &ImageSize);
        }
#endif

        if (!OslBuildRamdisk(&OslParameters.OsDevice,
                             Image,
                             ImageSize,
                             OslGetRamdiskExtraBytes(Options),
                             &OsDevice))
        {
            return;
        }
    }
    else if (!DkOpenBcdDevice(&OslParameters.OsDevice, &OsDevice))
    {
        FwPrint(L"The operating system device was not found.\r\n");
        return;
    }
    else if (FwIsVirtualDisk(OsDevice.Firmware))
    {
        OslTrace("OS loader: the system disk exists only in the firmware, loading it into memory");
        if (!OslLoadVirtualDisk(&OsDevice))
            return;
    }
    else
    {
#if DBG
        if (OslGetOption(Options, OSL_SYNC_URL_OPTION, Url, sizeof(Url)))
        {
            OslHttpSync(&OsDevice,
                        Url,
                        OslGetOption(Options, OSL_DOWNLOAD_ADDRESS_OPTION, Address, sizeof(Address))
                            ? Address : NULL);
        }
#endif

        OslResumeFromHibernation(&OsDevice);

        if (OslGetOption(Options, OSL_INSTALL_IMAGE_OPTION, Url, sizeof(Url)))
        {
            OslInstallImage(&OsDevice,
                            SystemRoot,
                            Url,
                            OslGetOption(Options, OSL_INSTALL_HASH_OPTION, Hash, sizeof(Hash)) ? Hash : NULL,
                            OslStartup.UndoUpdate);
        }
    }

    PeSetSystemRoot(SystemRoot);
    RtlStringCbPrintfA(Directory, sizeof(Directory), "%ssystem32\\", SystemRoot);

    LoaderBlock = OslAllocateLoaderBlock();
    if (!LoaderBlock)
    {
        FwPrint(L"Not enough memory for the loader block.\r\n");
        return;
    }

    RtlInitUnicodeString(&EntryId, Entry->Id);
    if (!NT_SUCCESS(RtlGUIDFromString(&EntryId, &LoaderBlock->Extension->BootIdentifier)))
        OslTrace("OS loader: the boot entry %ls has no GUID identifier", Entry->Id);

    LoaderBlock->ConfigurationRoot = OslBuildConfigurationTree(LoaderBlock);

    OslTrace("OS loader: loading the SYSTEM hive");
    if (!OslLoadSystemHive(LoaderBlock, &OsDevice, SystemRoot))
    {
        FwPrint(L"The SYSTEM registry hive is missing or corrupt.\r\n");
        return;
    }

    OslTrace("OS loader: loading %ls and %ls", OslParameters.KernelFile, OslParameters.HalFile);
    Kernel = OslLoadCoreImage(LoaderBlock,
                              &OsDevice,
                              Directory,
                              OslParameters.KernelFile,
                              OSL_KERNEL_MODULE,
                              LoaderSystemCode);
    Hal = Kernel ? OslLoadCoreImage(LoaderBlock,
                                    &OsDevice,
                                    Directory,
                                    OslParameters.HalFile,
                                    OSL_HAL_MODULE,
                                    LoaderHalCode)
                 : NULL;
    if (Hal && (Debugger == KdBootWinDbgSerial || Debugger == KdBootWinDbgNet))
    {
        if (!OslLoadDebugTransport(LoaderBlock, &OsDevice, Directory, Debugger == KdBootWinDbgNet))
            return;
    }
    else if (Hal && OslDebugRequested(Options) && OslHasDebugPort(Options, "NET"))
        OslLoadDebugTransport(LoaderBlock, &OsDevice, Directory, TRUE);

    if (!Hal ||
        (OslUsesFrameBufferVideo(LoaderBlock) &&
         !PeLoadModule(&LoaderBlock->LoadOrderListHead,
                       &OsDevice,
                       Directory,
                       OSL_FRAMEBUFFER_VIDEO_FILE,
                       OSL_VIDEO_MODULE,
                       LoaderBootDriver,
                       LDRP_DRIVER_DEPENDENT_DLL,
                       &Video)) ||
        !PeResolveImports(&LoaderBlock->LoadOrderListHead, &OsDevice, Directory, Kernel) ||
        !PeResolveImports(&LoaderBlock->LoadOrderListHead, &OsDevice, Directory, Hal))
    {
        FwPrint(L"The kernel and the hardware abstraction layer could not be loaded.\r\n");
        return;
    }

    OslLoadHalExtensions(LoaderBlock, &OsDevice, Directory);

    OslTrace("OS loader: loading the NLS files");
    if (!OslLoadNlsData(LoaderBlock, &OsDevice, SystemRoot))
    {
        FwPrint(L"The national language support files could not be loaded.\r\n");
        return;
    }

    OslTrace("OS loader: loading the boot drivers");
    if (!OslLoadBootDrivers(LoaderBlock, &OsDevice, SystemRoot))
    {
        FwPrint(L"The boot driver list could not be built.\r\n");
        return;
    }

    OslLoadDriverDatabase(LoaderBlock, &OsDevice, SystemRoot);

    if (!OslFinalizeLoaderBlock(LoaderBlock, &OsDevice, SystemRoot, Options))
    {
        FwPrint(L"The operating system partition has no partition number.\r\n");
        return;
    }

    OslTrace("OS loader: preparing the kernel address space");
    if (!OslArchPrepareHandoff(LoaderBlock))
    {
        FwPrint(L"The kernel address space could not be prepared.\r\n");
        return;
    }

    OslTrace("OS loader: handing over, boot device %s, hal device %s",
             LoaderBlock->ArcBootDeviceName ? (PCSTR)VaToPa(LoaderBlock->ArcBootDeviceName) : "(none)",
             LoaderBlock->ArcHalDeviceName ? (PCSTR)VaToPa(LoaderBlock->ArcHalDeviceName) : "(none)");
    OslTrace("OS loader: nt path %s, options %s",
             LoaderBlock->NtBootPathName ? (PCSTR)VaToPa(LoaderBlock->NtBootPathName) : "(none)",
             Debugger == KdBootWinDbgNet ? "(KDNET)" :
             LoaderBlock->LoadOptions ? (PCSTR)VaToPa(LoaderBlock->LoadOptions) : "(none)");
    OslTrace("OS loader: entry %p, loader block %p, arc disks %p, registry %lu bytes at %p",
             Kernel->EntryPoint,
             PaToVa(LoaderBlock),
             LoaderBlock->ArcDiskInformation,
             LoaderBlock->RegistryLength,
             LoaderBlock->RegistryBase);

    OslArchStartKernel(Kernel->EntryPoint, PaToVa(LoaderBlock));
}

VOID
ExecuteLoaderCleanly(
    PVOID PreviousStack)
{
    UefiServiceStack = PreviousStack;
    OslMain();
}

VOID
BlMain(VOID)
{
    PUCHAR Stack;

    FwDebugAnnounce("LiberNT OS Loader", FALSE);
    OslTrace("OS loader: describing the platform");
    OslArchInitialize();

    OslTrace("OS loader: reading the memory map");
    if (!MmInitializeMemoryManager())
    {
        FwPrint(L"The memory map could not be read.\r\n");
        return;
    }
    OslArchReserveFirmwareMemory(NULL);

    BlHeapAllocator = MmHeapAllocate;

    OslTrace("OS loader: allocating the loader stack");
    Stack = MmAllocateMemoryWithType(OSL_STACK_SIZE, LoaderOsloaderStack);
    if (!Stack)
    {
        FwPrint(L"Not enough memory for the loader stack.\r\n");
        return;
    }

    BasicStack = Stack + OSL_STACK_SIZE;
    OslTrace("OS loader: switching to the loader stack at %p", BasicStack);
    OslArchSwitchStack();
}
