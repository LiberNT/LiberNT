/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware services used by the common code
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

extern const USHORT FwApplicationSubsystem;
extern const USHORT FwApplicationMachine;
extern const BOOLEAN FwUefiFirmware;

typedef enum _FW_VOLUME_SCAN_STATE
{
    FwVolumeScanConnect,
    FwVolumeScanVolumes,
    FwVolumeScanDone
} FW_VOLUME_SCAN_STATE;

typedef struct _FW_VOLUME_SCAN
{
    FW_VOLUME_SCAN_STATE State;
    PVOID* Handles;
    ULONG HandleCount;
    ULONG Index;
} FW_VOLUME_SCAN, *PFW_VOLUME_SCAN;

PVOID
FwAllocate(
    _In_ SIZE_T Size);

VOID
FwFree(
    _In_ PVOID Memory);

extern BOOLEAN FwDebugScreen;

VOID
FwPrint(
    _In_ PCWSTR Format,
    ...);

PVOID
FwReadBootFile(
    _In_ PCWSTR Path,
    _Out_ PULONG Size);

BOOLEAN
FwWriteBootFile(
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ ULONG Size);

BOOLEAN
FwRewriteBootFile(
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ ULONG Size);

PVOID
FwReadDeviceFile(
    _In_ PVOID Device,
    _In_ PCWSTR Path,
    _Out_ PULONG Size);

BOOLEAN
FwScanFileVolumes(
    _In_opt_ PCWSTR Path,
    _Inout_ PFW_VOLUME_SCAN Scan,
    _Out_ PVOID* Device);

BOOLEAN
FwFileExists(
    _In_ PVOID Device,
    _In_ PCWSTR Path);

BOOLEAN
FwIsVirtualDisk(
    _In_ PVOID Firmware);

BOOLEAN
FwIsUsbVolume(
    _In_ PVOID Device);

BOOLEAN
FwIsUsbDisk(
    _In_ PDK_DEVICE Device,
    _Out_ PBOOLEAN Xhci);

BOOLEAN
FwIsBootVolume(
    _In_ PVOID Device);

BOOLEAN
FwIsSameVolume(
    _In_ PVOID First,
    _In_ PVOID Second);

BOOLEAN
FwGetVolumeLabel(
    _In_ PVOID Device,
    _Out_writes_z_(Chars) PWSTR Label,
    _In_ ULONG Chars);

BOOLEAN
FwGetVolumeDiskNumber(
    _In_ PVOID Device,
    _Out_ PULONG Number);

PCWSTR
FwGetRemovableMediaPath(VOID);

PCWSTR
FwGetSystemManagerPath(
    _In_ BOOLEAN Windows);

PCWSTR
FwGetSystemStorePath(
    _In_ BOOLEAN Windows);

BOOLEAN
FwIsLiberNTManager(
    _In_ PVOID Device,
    _In_ PCWSTR Path);

BOOLEAN
FwStartFirmwareApplication(
    _In_ PVOID Device,
    _In_ PCWSTR Path,
    _In_opt_ PCWSTR LoadOptions);

DECLSPEC_NORETURN
VOID
FwHalt(VOID);

PVOID
FwAllocatePages(
    _In_ SIZE_T Size);

PVOID
FwAllocatePagesBelow(
    _In_ SIZE_T Size,
    _In_ ULONGLONG MaxAddress);

BOOLEAN
FwAllocatePagesAt(
    _In_ PVOID Address,
    _In_ SIZE_T Size);

VOID
FwFreePages(
    _In_ PVOID Memory,
    _In_ SIZE_T Size);

BOOLEAN
FwGetDisk(
    _In_ ULONG Index,
    _Out_ PDK_DEVICE Disk);

BOOLEAN
FwRescanDisks(VOID);

BOOLEAN
FwGetBootDevice(
    _Out_ PDK_DEVICE Device);

BOOLEAN
FwReadBlocks(
    _In_ PVOID Firmware,
    _In_ ULONGLONG Block,
    _In_ ULONG Count,
    _Out_ PVOID Buffer);

BOOLEAN
FwWriteBlocks(
    _In_ PVOID Firmware,
    _In_ ULONGLONG Block,
    _In_ ULONG Count,
    _In_ PVOID Buffer);

BOOLEAN
FwFlushBlocks(
    _In_ PVOID Firmware);

BOOLEAN
FwBufferAligned(
    _In_ PVOID Firmware,
    _In_ PVOID Buffer);

BOOLEAN
FwGetBootMedium(
    _Out_ PDK_DEVICE Device);

#define FW_DOWNLOAD_START_BYTES 1024

/* Sees the start of a download, at least FW_DOWNLOAD_START_BYTES of it or all of it; FALSE drops the rest */
typedef
BOOLEAN
(*PFW_DOWNLOAD_WANTED)(
    _Inout_opt_ PVOID Context,
    _In_reads_bytes_(Size) PUCHAR Start,
    _In_ ULONG Size);

PVOID
FwDownloadFile(
    _In_ PCSTR Url,
    _In_opt_ PCSTR Address,
    _In_ BOOLEAN Wait,
    _In_opt_ PFW_DOWNLOAD_WANTED Wanted,
    _In_opt_ PVOID Context,
    _Out_ PULONG Size);

struct _FW_MEMORY_DESCRIPTOR*
FwGetMemoryMap(
    _Out_ PULONG Count);

VOID
FwExitBootServices(VOID);

VOID
FwSetVirtualAddressMap(VOID);

struct _EFI_FIRMWARE_INFORMATION;
struct _VIRTUAL_EFI_RUNTIME_SERVICES;

BOOLEAN
FwPrepareRuntimeServices(
    _Inout_ struct _EFI_FIRMWARE_INFORMATION* Information,
    _Inout_ struct _VIRTUAL_EFI_RUNTIME_SERVICES* Services);

extern BOOLEAN FwDebugEnabled;
extern BOOLEAN FwBootmarkScreen;
extern BOOLEAN FwBootMenuScreen;

VOID
FwDebugEnable(VOID);

VOID
FwDebugPrint(
    _In_ PCSTR Text);

VOID
FwBootmarkPrint(
    _In_z_ _Printf_format_string_ PCSTR Format,
    ...);

VOID
FwBootmarkReset(VOID);

VOID
FwDebugAnnounce(
    _In_ PCSTR Application,
    _In_ BOOLEAN NewLog);

BOOLEAN
FwArchDebugPutChar(
    _In_ UCHAR Character);

BOOLEAN
FwArchHasDirectSerial(VOID);

BOOLEAN
FwArchMemoryUsable(
    _In_ ULONGLONG Address,
    _In_ SIZE_T Size);

extern VOID (*FwLateDebugPutChar)(UCHAR Character);

PVOID
FwGetAcpiRootPointer(VOID);

PVOID
FwGetSmbiosEntryPoint(VOID);

/* Gives an address to the network cards the firmware left without one, for whichever driver the system has */
VOID
FwPrepareNetworkAdapters(VOID);

struct _LOADER_FIRMWARE_RESOURCE;

BOOLEAN
FwGetFirmwareResource(
    _In_ ULONG Index,
    _Out_ struct _LOADER_FIRMWARE_RESOURCE* Resource);

struct _CM_FRAMEBUF_DEVICE_DATA;

BOOLEAN
FwGetFrameBuffer(
    _Out_ struct _CM_FRAMEBUF_DEVICE_DATA* Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size);

BOOLEAN
FwGetTime(
    _Out_ PTIME_FIELDS Time);

PCWSTR
FwGetLoadOptions(
    _Out_ PULONG Chars);

BOOLEAN
FwGetBootDiskIndex(
    _Out_ PULONG Index);

BOOLEAN
FwGetBootPartition(
    _Out_ PULONG PartitionNumber,
    _Out_writes_bytes_(16) PUCHAR Signature,
    _Out_ PBOOLEAN IsGpt);

BOOLEAN
FwStartImage(
    _In_z_ PCWSTR Path,
    _In_reads_bytes_(Size) PVOID Image,
    _In_ ULONG Size,
    _In_ PCWSTR LoadOptions,
    _Out_ PBOOLEAN Cancelled);

BOOLEAN
FwGetLoaderImage(
    _Out_ PVOID* Base,
    _Out_ PSIZE_T Size);

BOOLEAN
FwGetImageDirectory(
    _Out_writes_z_(Chars) PWSTR Directory,
    _In_ ULONG Chars);

BOOLEAN
FwGetEdid(
    _Out_writes_bytes_(Size) PUCHAR Edid,
    _In_ ULONG Size);

VOID
StallExecutionProcessor(
    ULONG Microseconds);
