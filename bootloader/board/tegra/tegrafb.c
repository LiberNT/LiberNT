/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Give a Tegra firmware's Blt-only GOP the display controller's linear scanout, then start the boot manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tegrafb.h"

#define TEGRA_CAR_BASE                  0x60006000
#define TEGRA_CAR_RST_DEVICES_L         0x004
#define TEGRA_CAR_CLK_OUT_ENB_L         0x010
#define TEGRA_CAR_DISP1                 (1u << 27)

#define TEGRA_DC_BASE                   0x54200000
#define TEGRA_DC_WINDOW_HEADER          0x042
#define TEGRA_DC_WINDOW_A_SELECT        (1u << 4)
#define TEGRA_DC_DISP_ACTIVE            0x409
#define TEGRA_DC_WIN_OPTIONS            0x700
#define TEGRA_DC_WIN_BYTE_SWAP          0x701
#define TEGRA_DC_WIN_COLOR_DEPTH        0x703
#define TEGRA_DC_WIN_POSITION           0x704
#define TEGRA_DC_WIN_SIZE               0x705
#define TEGRA_DC_WIN_PRESCALED_SIZE     0x706
#define TEGRA_DC_WIN_DDA_INCREMENT      0x709
#define TEGRA_DC_WIN_LINE_STRIDE        0x70A
#define TEGRA_DC_WINBUF_START_ADDR      0x800
#define TEGRA_DC_WINBUF_ADDR_H_OFFSET   0x806
#define TEGRA_DC_WINBUF_ADDR_V_OFFSET   0x808

#define TEGRAFB_MANAGER_PATH L"\\EFI\\LiberNT\\Boot\\bootmgfw.efi"

static EFI_GUID TegraFbAcpi20Guid = EFI_ACPI_20_TABLE_GUID;
static EFI_GUID TegraFbGopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GUID TegraFbLoadedImageGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_GUID TegraFbDevicePathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;

static EFI_SYSTEM_TABLE* TegraFbSystemTable;
static TEGRA_FB TegraFb;
static EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE TegraFbMode;

static
VOID
TegraFbSay(
    _In_z_ PCSTR Text)
{
    CHAR16 Line[128];
    ULONG Length = 0;

    if (!TegraFbSystemTable)
        return;

    while (*Text && Length < RTL_NUMBER_OF(Line) - 1)
        Line[Length++] = (UCHAR)*Text++;
    Line[Length] = 0;
    TegraFbSystemTable->ConOut->OutputString(TegraFbSystemTable->ConOut, Line);
}

VOID
NTAPI
RtlAssert(
    _In_ PVOID FailedAssertion,
    _In_ PVOID FileName,
    _In_ ULONG LineNumber,
    _In_opt_ PSTR Message)
{
    UNREFERENCED_PARAMETER(LineNumber);
    UNREFERENCED_PARAMETER(Message);

    TegraFbSay("tegrafb: assertion failed: ");
    TegraFbSay(FailedAssertion);
    TegraFbSay(" in ");
    TegraFbSay(FileName);
    TegraFbSay("\r\n");
    for (;;)
    {
        if (TegraFbSystemTable)
            TegraFbSystemTable->BootServices->Stall(1000000);
    }
}

static
ULONG
TegraFbRead(
    _In_ ULONG Address)
{
    return *(volatile ULONG*)(ULONG_PTR)Address;
}

static
VOID
TegraFbWrite(
    _In_ ULONG Address,
    _In_ ULONG Value)
{
    *(volatile ULONG*)(ULONG_PTR)Address = Value;
}

static
ULONG
TegraFbReadDc(
    _In_ ULONG Register)
{
    return TegraFbRead(TEGRA_DC_BASE + Register * sizeof(ULONG));
}

static
BOOLEAN
TegraFbReadWindowA(
    _Out_ PTEGRA_DC_WINDOW Window)
{
    ULONG Header;

    RtlZeroMemory(Window, sizeof(*Window));

    if (!(TegraFbRead(TEGRA_CAR_BASE + TEGRA_CAR_CLK_OUT_ENB_L) & TEGRA_CAR_DISP1) ||
        (TegraFbRead(TEGRA_CAR_BASE + TEGRA_CAR_RST_DEVICES_L) & TEGRA_CAR_DISP1))
    {
        return FALSE;
    }

    Header = TegraFbReadDc(TEGRA_DC_WINDOW_HEADER);
    TegraFbWrite(TEGRA_DC_BASE + TEGRA_DC_WINDOW_HEADER * sizeof(ULONG), TEGRA_DC_WINDOW_A_SELECT);

    Window->DisplayActive = TegraFbReadDc(TEGRA_DC_DISP_ACTIVE);
    Window->Options = TegraFbReadDc(TEGRA_DC_WIN_OPTIONS);
    Window->ByteSwap = TegraFbReadDc(TEGRA_DC_WIN_BYTE_SWAP);
    Window->ColorDepth = TegraFbReadDc(TEGRA_DC_WIN_COLOR_DEPTH);
    Window->Position = TegraFbReadDc(TEGRA_DC_WIN_POSITION);
    Window->Size = TegraFbReadDc(TEGRA_DC_WIN_SIZE);
    Window->PrescaledSize = TegraFbReadDc(TEGRA_DC_WIN_PRESCALED_SIZE);
    Window->DdaIncrement = TegraFbReadDc(TEGRA_DC_WIN_DDA_INCREMENT);
    Window->LineStride = TegraFbReadDc(TEGRA_DC_WIN_LINE_STRIDE);
    Window->StartAddress = TegraFbReadDc(TEGRA_DC_WINBUF_START_ADDR);
    Window->HorizontalOffset = TegraFbReadDc(TEGRA_DC_WINBUF_ADDR_H_OFFSET);
    Window->VerticalOffset = TegraFbReadDc(TEGRA_DC_WINBUF_ADDR_V_OFFSET);

    TegraFbWrite(TEGRA_DC_BASE + TEGRA_DC_WINDOW_HEADER * sizeof(ULONG), Header);
    return TRUE;
}

static
EFI_STATUS
EFIAPI
TegraFbQueryMode(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* This,
    _In_ UINT32 ModeNumber,
    _Out_ UINTN* SizeOfInfo,
    _Out_ EFI_GRAPHICS_OUTPUT_MODE_INFORMATION** Info)
{
    UNREFERENCED_PARAMETER(This);

    if (!SizeOfInfo || !Info || ModeNumber != 0)
        return EFI_INVALID_PARAMETER;

    if (EFI_ERROR(TegraFbSystemTable->BootServices->AllocatePool(EfiBootServicesData, sizeof(TegraFb.Info), (VOID**)Info)))
        return EFI_DEVICE_ERROR;

    RtlCopyMemory(*Info, &TegraFb.Info, sizeof(TegraFb.Info));
    *SizeOfInfo = sizeof(TegraFb.Info);
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
TegraFbSetMode(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* This,
    _In_ UINT32 ModeNumber)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = {0, 0, 0, 0};

    UNREFERENCED_PARAMETER(This);

    if (ModeNumber != 0)
        return EFI_UNSUPPORTED;

    return TegraFbBlt(&TegraFb, &Black, EfiBltVideoFill, 0, 0, 0, 0,
                      TegraFb.Info.HorizontalResolution, TegraFb.Info.VerticalResolution, 0);
}

static
EFI_STATUS
EFIAPI
TegraFbGopBlt(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* This,
    _Inout_opt_ EFI_GRAPHICS_OUTPUT_BLT_PIXEL* BltBuffer,
    _In_ EFI_GRAPHICS_OUTPUT_BLT_OPERATION Operation,
    _In_ UINTN SourceX,
    _In_ UINTN SourceY,
    _In_ UINTN DestinationX,
    _In_ UINTN DestinationY,
    _In_ UINTN Width,
    _In_ UINTN Height,
    _In_ UINTN Delta)
{
    UNREFERENCED_PARAMETER(This);

    return TegraFbBlt(&TegraFb, BltBuffer, Operation, SourceX, SourceY, DestinationX, DestinationY, Width, Height, Delta);
}

static
PVOID
TegraFbFindAcpi(VOID)
{
    UINTN i;

    for (i = 0; i < TegraFbSystemTable->NumberOfTableEntries; i++)
    {
        if (RtlEqualMemory(&TegraFbSystemTable->ConfigurationTable[i].VendorGuid, &TegraFbAcpi20Guid, sizeof(EFI_GUID)))
            return TegraFbSystemTable->ConfigurationTable[i].VendorTable;
    }

    return NULL;
}

static
BOOLEAN
TegraFbTakeOver(VOID)
{
    EFI_BOOT_SERVICES* BootServices = TegraFbSystemTable->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    TEGRA_DC_WINDOW Window;
    EFI_TPL OldTpl;
    PVOID Rsdp;

    if (EFI_ERROR(BootServices->LocateProtocol(&TegraFbGopGuid, NULL, (VOID**)&Gop)) ||
        !Gop->Mode ||
        !Gop->Mode->Info ||
        Gop->Mode->Info->PixelFormat != PixelBltOnly ||
        Gop->Mode->FrameBufferBase != 0)
    {
        return FALSE;
    }

    Rsdp = TegraFbFindAcpi();
    if (!Rsdp || !TegraFbHasNvidiaResources(Rsdp) || !TegraFbReadWindowA(&Window) || !TegraFbDecodeWindow(&Window, &TegraFb))
        return FALSE;

    TegraFb.Pixels = (volatile ULONG*)(ULONG_PTR)TegraFb.Base;
    TegraFbMode.MaxMode = 1;
    TegraFbMode.Mode = 0;
    TegraFbMode.Info = &TegraFb.Info;
    TegraFbMode.SizeOfInfo = sizeof(TegraFb.Info);
    TegraFbMode.FrameBufferBase = TegraFb.Base;
    TegraFbMode.FrameBufferSize = TegraFb.Size;

    OldTpl = BootServices->RaiseTPL(TPL_NOTIFY);
    Gop->QueryMode = TegraFbQueryMode;
    Gop->SetMode = TegraFbSetMode;
    Gop->Blt = TegraFbGopBlt;
    Gop->Mode = &TegraFbMode;
    BootServices->RestoreTPL(OldTpl);

    TegraFbSetMode(Gop, 0);
    return TRUE;
}

static
EFI_DEVICE_PATH_PROTOCOL*
TegraFbManagerPath(
    _In_ EFI_HANDLE Device)
{
    static const WCHAR Path[] = TEGRAFB_MANAGER_PATH;
    EFI_DEVICE_PATH_PROTOCOL *DevicePath, *Node;
    UINTN DeviceSize, NodeSize = sizeof(EFI_DEVICE_PATH_PROTOCOL) + sizeof(Path);
    PUCHAR Buffer;

    if (EFI_ERROR(TegraFbSystemTable->BootServices->HandleProtocol(Device, &TegraFbDevicePathGuid, (VOID**)&DevicePath)))
        return NULL;

    for (Node = DevicePath; !IsDevicePathEnd(Node); Node = NextDevicePathNode(Node))
        ;
    DeviceSize = (PUCHAR)Node - (PUCHAR)DevicePath;

    if (EFI_ERROR(TegraFbSystemTable->BootServices->AllocatePool(EfiLoaderData,
                                                                 DeviceSize + NodeSize + sizeof(EFI_DEVICE_PATH_PROTOCOL),
                                                                 (VOID**)&Buffer)))
    {
        return NULL;
    }

    RtlCopyMemory(Buffer, DevicePath, DeviceSize);
    Node = (EFI_DEVICE_PATH_PROTOCOL*)(Buffer + DeviceSize);
    Node->Type = MEDIA_DEVICE_PATH;
    Node->SubType = MEDIA_FILEPATH_DP;
    Node->Length[0] = (UINT8)NodeSize;
    Node->Length[1] = (UINT8)(NodeSize >> 8);
    RtlCopyMemory(Node + 1, Path, sizeof(Path));
    Node = (EFI_DEVICE_PATH_PROTOCOL*)(Buffer + DeviceSize + NodeSize);
    Node->Type = END_DEVICE_PATH_TYPE;
    Node->SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
    Node->Length[0] = sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Node->Length[1] = 0;
    return (EFI_DEVICE_PATH_PROTOCOL*)Buffer;
}

EFI_STATUS
EFIAPI
TegraFbEntry(
    _In_ EFI_HANDLE ImageHandle,
    _In_ EFI_SYSTEM_TABLE* SystemTable)
{
    EFI_BOOT_SERVICES* BootServices = SystemTable->BootServices;
    EFI_LOADED_IMAGE_PROTOCOL *Self, *Manager;
    EFI_DEVICE_PATH_PROTOCOL* Path;
    EFI_HANDLE Handle = NULL;
    EFI_STATUS Status;

    TegraFbSystemTable = SystemTable;

    if (!TegraFbTakeOver())
        SystemTable->ConOut->OutputString(SystemTable->ConOut, L"tegrafb: no Tegra scanout taken over\r\n");

    Status = BootServices->HandleProtocol(ImageHandle, &TegraFbLoadedImageGuid, (VOID**)&Self);
    if (EFI_ERROR(Status))
        return Status;

    Path = TegraFbManagerPath(Self->DeviceHandle);
    if (!Path)
        return EFI_OUT_OF_RESOURCES;

    Status = BootServices->LoadImage(FALSE, ImageHandle, Path, NULL, 0, &Handle);
    BootServices->FreePool(Path);
    if (EFI_ERROR(Status))
    {
        SystemTable->ConOut->OutputString(SystemTable->ConOut, L"tegrafb: cannot load " TEGRAFB_MANAGER_PATH L"\r\n");
        return Status;
    }

    if (!EFI_ERROR(BootServices->HandleProtocol(Handle, &TegraFbLoadedImageGuid, (VOID**)&Manager)))
    {
        Manager->LoadOptions = Self->LoadOptions;
        Manager->LoadOptionsSize = Self->LoadOptionsSize;
    }

    return BootServices->StartImage(Handle, NULL, NULL);
}
