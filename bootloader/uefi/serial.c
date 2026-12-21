/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Debug output through the firmware serial port
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <blefi.h>

#define UEFI_SERIAL_MAX_PORTS  16
#define UEFI_SERIAL_PNP_ID     EISA_PNP_ID(0x0501)
#define UEFI_SERIAL_LINE_CHARS 128
#define UEFI_SERIAL_DEBUG_BAUD 115200
#define UEFI_SERIAL_CHUNK_CHARS 128

static EFI_GUID UefiSerialIoGuid = EFI_SERIAL_IO_PROTOCOL_GUID;
static EFI_GUID UefiGraphicsOutputGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GUID UefiDevicePathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;
static EFI_GUID UefiTextOutputGuid = EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL_GUID;
static EFI_SERIAL_IO_PROTOCOL* UefiSerialPorts[UEFI_SERIAL_MAX_PORTS];
static EFI_HANDLE UefiSerialHandles[UEFI_SERIAL_MAX_PORTS];
static BOOLEAN UefiSerialPortIsCom1[UEFI_SERIAL_MAX_PORTS];
static ULONG UefiSerialCount;
static BOOLEAN UefiSerialProbed;
static BOOLEAN UefiSerialFirmwareDisabled;
static BOOLEAN UefiSerialUseConsole;
static BOOLEAN UefiSerialConsoleWritten;
static BOOLEAN UefiSerialConsoleProbed;
static BOOLEAN UefiSerialConsole;

/* Phantom firmware UARTs can make a SerialIo write poll for seconds per character */
#ifdef UEFI_MIRROR_FIRMWARE_SERIAL
static BOOLEAN UefiSerialFirmwareWrites = TRUE;
#else
static BOOLEAN UefiSerialFirmwareWrites;
#endif

VOID
UefiSerialEnableFirmwareWrites(VOID)
{
    UefiSerialFirmwareWrites = TRUE;
}

VOID (*FwLateDebugPutChar)(UCHAR Character);

static
BOOLEAN
UefiSerialSamePort(
    _In_ EFI_HANDLE First,
    _In_ EFI_HANDLE Second)
{
    EFI_DEVICE_PATH_PROTOCOL *A, *B;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(First, &UefiDevicePathGuid, (VOID**)&A)) ||
        EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(Second, &UefiDevicePathGuid, (VOID**)&B)))
    {
        return FALSE;
    }

    for (;;)
    {
        while (!IsDevicePathEndType(A) && DevicePathNodeLength(A) >= sizeof(EFI_DEVICE_PATH_PROTOCOL) &&
               DevicePathType(A) == MESSAGING_DEVICE_PATH && DevicePathSubType(A) == MSG_UART_DP)
        {
            A = NextDevicePathNode(A);
        }
        while (!IsDevicePathEndType(B) && DevicePathNodeLength(B) >= sizeof(EFI_DEVICE_PATH_PROTOCOL) &&
               DevicePathType(B) == MESSAGING_DEVICE_PATH && DevicePathSubType(B) == MSG_UART_DP)
        {
            B = NextDevicePathNode(B);
        }

        if (IsDevicePathEndType(A) || IsDevicePathEndType(B))
            return IsDevicePathEndType(A) && IsDevicePathEndType(B);

        if (DevicePathNodeLength(A) != DevicePathNodeLength(B) ||
            DevicePathNodeLength(A) < sizeof(EFI_DEVICE_PATH_PROTOCOL) ||
            memcmp(A, B, DevicePathNodeLength(A)) != 0)
        {
            return FALSE;
        }

        A = NextDevicePathNode(A);
        B = NextDevicePathNode(B);
    }
}

static
BOOLEAN
UefiSerialIsCom1(
    _In_ EFI_HANDLE Handle)
{
    EFI_DEVICE_PATH_PROTOCOL* Path;
    ACPI_EXTENDED_HID_DEVICE_PATH Extended;
    ACPI_HID_DEVICE_PATH Acpi;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(Handle, &UefiDevicePathGuid, (VOID**)&Path)))
        return FALSE;

    for (; Path && !IsDevicePathEndType(Path); Path = NextDevicePathNode(Path))
    {
        if (DevicePathNodeLength(Path) < sizeof(EFI_DEVICE_PATH_PROTOCOL))
            return FALSE;

        if (DevicePathType(Path) == ACPI_DEVICE_PATH && DevicePathSubType(Path) == ACPI_DP &&
            DevicePathNodeLength(Path) >= sizeof(Acpi))
        {
            RtlCopyMemory(&Acpi, Path, sizeof(Acpi));
            if (Acpi.HID == UEFI_SERIAL_PNP_ID && Acpi.UID == 0)
                return TRUE;
        }
        else if (DevicePathType(Path) == ACPI_DEVICE_PATH && DevicePathSubType(Path) == ACPI_EXTENDED_DP &&
                 DevicePathNodeLength(Path) > sizeof(Extended))
        {
            RtlCopyMemory(&Extended, Path, sizeof(Extended));
            if ((Extended.HID == UEFI_SERIAL_PNP_ID || Extended.CID == UEFI_SERIAL_PNP_ID) && Extended.UID == 0)
                return TRUE;
        }
    }

    return FALSE;
}

static
BOOLEAN
UefiSerialFirmwareIsUBoot(VOID)
{
    return GlobalSystemTable->FirmwareVendor &&
           _wcsnicmp(GlobalSystemTable->FirmwareVendor, L"Das U-Boot", 10) == 0;
}

static
VOID
UefiSerialProbe(VOID)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_HANDLE* Handles;
    VOID* GraphicsOutput;
    UINTN Count, i;
    ULONG j;
    BOOLEAN Direct;

    UefiSerialProbed = TRUE;
    UefiSerialCount = 0;

    /* Leave slow firmware ports alone unless required or explicitly selected. */
    Direct = FwArchHasDirectSerial();
#ifndef UEFI_DIRECT_COM1
    if (!Direct)
        UefiSerialEnableFirmwareWrites();
#endif

    if (!EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &UefiSerialIoGuid, NULL, &Count, &Handles)))
    {
        for (i = 0; i < Count && UefiSerialCount < (FwDebugEnabled ? UEFI_SERIAL_MAX_PORTS : 1); i++)
        {
            for (j = 0; j < UefiSerialCount && !UefiSerialSamePort(UefiSerialHandles[j], Handles[i]); j++)
            {
            }

            if (j == UefiSerialCount &&
                !EFI_ERROR(BootServices->HandleProtocol(Handles[i],
                                                        &UefiSerialIoGuid,
                                                        (VOID**)&UefiSerialPorts[UefiSerialCount])) &&
                UefiSerialPorts[UefiSerialCount])
            {
                UefiSerialPortIsCom1[UefiSerialCount] = UefiSerialIsCom1(Handles[i]);
                UefiSerialHandles[UefiSerialCount++] = Handles[i];
            }
        }
        BootServices->FreePool(Handles);
    }

    for (i = 0; FwDebugEnabled && UefiSerialFirmwareWrites && i < UefiSerialCount; i++)
    {
        /* Do not reconfigure the UART owned by the direct writer. */
        if (Direct && UefiSerialPortIsCom1[i])
            continue;

        if (UefiSerialPorts[i]->Mode && UefiSerialPorts[i]->Mode->BaudRate == 0)
        {
            UefiSerialPorts[i]->SetAttributes(UefiSerialPorts[i], UEFI_SERIAL_DEBUG_BAUD, 0, 0, NoParity, 8, OneStopBit);
            UefiSerialPorts[i]->SetControl(UefiSerialPorts[i],
                                           EFI_SERIAL_DATA_TERMINAL_READY | EFI_SERIAL_REQUEST_TO_SEND);
        }
    }

    if (UefiSerialCount)
        return;

    /* U-Boot's console is the board's serial line and panel, so the log goes there too */
    UefiSerialUseConsole = GlobalSystemTable->ConOut &&
                           (UefiSerialFirmwareIsUBoot() ||
                            EFI_ERROR(BootServices->LocateProtocol(&UefiGraphicsOutputGuid,
                                                                   NULL,
                                                                   &GraphicsOutput)));
}

static
VOID
UefiSerialWriteBytes(
    _In_ ULONG Port,
    _In_reads_bytes_(Length) PCSTR Bytes,
    _In_ UINTN Length)
{
    UINTN Size = Length;

    ASSERT(Port < UefiSerialCount);
    ASSERT(Length != 0);
    UefiSerialPorts[Port]->Write(UefiSerialPorts[Port], &Size, (VOID*)Bytes);
}

static
VOID
UefiSerialWritePort(
    _In_ ULONG Port,
    _In_ PCSTR Text)
{
    CHAR Chunk[UEFI_SERIAL_CHUNK_CHARS];
    UINTN Length = 0;

    if (!UefiSerialFirmwareWrites)
        return;

    for (; *Text; Text++)
    {
        if (Length >= sizeof(Chunk) - 1)
        {
            UefiSerialWriteBytes(Port, Chunk, Length);
            Length = 0;
        }
        if (*Text == '\n')
            Chunk[Length++] = '\r';
        Chunk[Length++] = *Text;
        ASSERT(Length <= sizeof(Chunk));
    }

    if (Length)
        UefiSerialWriteBytes(Port, Chunk, Length);
}

VOID
UefiSerialPutChar(
    _In_ UCHAR Character)
{
    CHAR16 Text[2] = {Character, 0};
    UINTN Size;
    ULONG i;
    BOOLEAN DirectWritten;

    if (BootServicesExitedFlag)
    {
        if (!FwArchDebugPutChar(Character) && FwLateDebugPutChar)
            FwLateDebugPutChar(Character);
        return;
    }

    if (!UefiSerialProbed)
        UefiSerialProbe();

    DirectWritten = FwArchDebugPutChar(Character);

    if (UefiSerialFirmwareWrites)
    {
        for (i = 0; i < UefiSerialCount; i++)
        {
            if (DirectWritten && UefiSerialPortIsCom1[i])
                continue;

            Size = 1;
            UefiSerialPorts[i]->Write(UefiSerialPorts[i], &Size, &Character);
        }
    }

    if (DirectWritten || (UefiSerialFirmwareWrites && UefiSerialCount))
        return;

    if (UefiSerialUseConsole)
    {
        GlobalSystemTable->ConOut->OutputString(GlobalSystemTable->ConOut, Text);
        UefiSerialConsoleWritten = TRUE;
    }
    else if (FwLateDebugPutChar)
        FwLateDebugPutChar(Character);
}

static
BOOLEAN
UefiSerialIsConsole(VOID)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_DEVICE_PATH_PROTOCOL* Node;
    EFI_HANDLE* Handles;
    UINTN Count, i;

    if (UefiSerialConsoleProbed)
        return UefiSerialConsole;

    UefiSerialConsoleProbed = TRUE;
    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &UefiTextOutputGuid, NULL, &Count, &Handles)))
        return FALSE;

    for (i = 0; i < Count && !UefiSerialConsole; i++)
    {
        if (EFI_ERROR(BootServices->HandleProtocol(Handles[i], &UefiDevicePathGuid, (VOID**)&Node)))
            continue;

        for (; !IsDevicePathEndType(Node); Node = NextDevicePathNode(Node))
        {
            if (DevicePathType(Node) == MESSAGING_DEVICE_PATH && DevicePathSubType(Node) == MSG_UART_DP)
            {
                UefiSerialConsole = TRUE;
                break;
            }
        }
    }

    BootServices->FreePool(Handles);
    return UefiSerialConsole;
}

VOID
UefiSerialMirror(
    _In_z_ PCWSTR Text)
{
    CHAR Chunk[UEFI_SERIAL_CHUNK_CHARS];
    UCHAR Character;
    UINTN Length = 0;
    ULONG i;
    BOOLEAN DirectWritten = FALSE;

    if (BootServicesExitedFlag || UefiSerialIsConsole())
        return;

    if (!UefiSerialProbed)
        UefiSerialProbe();

    for (; *Text != UNICODE_NULL; Text++)
    {
        Character = *Text <= 0x7F ? (UCHAR)*Text : '?';
        if (FwArchDebugPutChar(Character))
            DirectWritten = TRUE;

        if (!UefiSerialFirmwareWrites)
            continue;

        Chunk[Length++] = (CHAR)Character;
        if (Length == sizeof(Chunk))
        {
            for (i = 0; i < UefiSerialCount; i++)
            {
                if (DirectWritten && UefiSerialPortIsCom1[i])
                    continue;

                UefiSerialWriteBytes(i, Chunk, Length);
            }
            Length = 0;
        }
    }

    if (UefiSerialFirmwareWrites && Length)
    {
        for (i = 0; i < UefiSerialCount; i++)
        {
            if (DirectWritten && UefiSerialPortIsCom1[i])
                continue;

            UefiSerialWriteBytes(i, Chunk, Length);
        }
    }
}

VOID
UefiSerialDisableFirmware(VOID)
{
    UefiSerialFirmwareDisabled = TRUE;
    UefiSerialProbed = TRUE;
    UefiSerialCount = 0;
    UefiSerialUseConsole = FALSE;
}

VOID
FwDebugPrint(
    _In_ PCSTR Text)
{
    PCSTR Next;
    ULONG Port;

    if (!FwDebugEnabled)
        return;

    if (!UefiSerialProbed && !BootServicesExitedFlag)
        UefiSerialProbe();

    UefiSerialConsoleWritten = FALSE;
    if (!BootServicesExitedFlag && UefiSerialCount && UefiSerialFirmwareWrites)
    {
        BOOLEAN DirectWritten = FALSE;

        for (Next = Text; *Next; Next++)
        {
            if (*Next == '\n' && FwArchDebugPutChar('\r'))
                DirectWritten = TRUE;
            if (FwArchDebugPutChar(*Next))
                DirectWritten = TRUE;
        }

        for (Port = 0; Port < UefiSerialCount; Port++)
        {
            if (DirectWritten && UefiSerialPortIsCom1[Port])
                continue;

            UefiSerialWritePort(Port, Text);
        }
    }
    else
    {
        for (Next = Text; *Next; Next++)
        {
            if (*Next == '\n')
                UefiSerialPutChar('\r');
            UefiSerialPutChar(*Next);
        }
    }
    UdpLogWrite(Text);
    BootLogWrite(Text);

    if (FwDebugScreen && !UefiSerialConsoleWritten && !BootServicesExitedFlag && GlobalSystemTable &&
        GlobalSystemTable->ConOut)
    {
        CHAR16 Wide[128];
        ULONG Count = 0;

        for (Next = Text; *Next; Next++)
        {
            if (*Next == '\n')
                Wide[Count++] = L'\r';
            Wide[Count++] = (UCHAR)*Next;
            if (Count >= RTL_NUMBER_OF(Wide) - 2)
            {
                Wide[Count] = UNICODE_NULL;
                GlobalSystemTable->ConOut->OutputString(GlobalSystemTable->ConOut, Wide);
                Count = 0;
            }
        }
        Wide[Count] = UNICODE_NULL;
        if (Count)
            GlobalSystemTable->ConOut->OutputString(GlobalSystemTable->ConOut, Wide);
    }
}

static
VOID
UefiSerialDescribe(
    _In_ ULONG Port,
    _Out_writes_z_(Chars) PSTR Name,
    _In_ ULONG Chars)
{
    EFI_DEVICE_PATH_PROTOCOL* Path;
    ACPI_EXTENDED_HID_DEVICE_PATH Extended;
    ACPI_HID_DEVICE_PATH Acpi;
    PCI_DEVICE_PATH Pci;
    PCSTR HidText;
    SIZE_T Length;

    Name[0] = ANSI_NULL;
    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(UefiSerialHandles[Port],
                                                                  &UefiDevicePathGuid,
                                                                  (VOID**)&Path)))
    {
        RtlStringCchCopyA(Name, Chars, "no device path");
        return;
    }

    for (; Path && !IsDevicePathEndType(Path); Path = NextDevicePathNode(Path))
    {
        if (DevicePathNodeLength(Path) < sizeof(EFI_DEVICE_PATH_PROTOCOL))
            return;

        Length = strlen(Name);
        if (DevicePathType(Path) == ACPI_DEVICE_PATH && DevicePathSubType(Path) == ACPI_DP &&
            DevicePathNodeLength(Path) >= sizeof(Acpi))
        {
            RtlCopyMemory(&Acpi, Path, sizeof(Acpi));
            if (Acpi.HID == UEFI_SERIAL_PNP_ID)
                RtlStringCchPrintfA(Name + Length, Chars - Length, "%sCOM%lu", Length ? " " : "", Acpi.UID + 1);
            else if ((Acpi.HID & PNP_EISA_ID_MASK) == PNP_EISA_ID_CONST)
                RtlStringCchPrintfA(Name + Length, Chars - Length, "%sPNP%04lX(%lu)", Length ? " " : "",
                                    EISA_ID_TO_NUM(Acpi.HID), Acpi.UID);
            else
                RtlStringCchPrintfA(Name + Length, Chars - Length, "%sACPI(%08lX,%lu)", Length ? " " : "",
                                    Acpi.HID, Acpi.UID);
        }
        else if (DevicePathType(Path) == ACPI_DEVICE_PATH && DevicePathSubType(Path) == ACPI_EXTENDED_DP &&
                 DevicePathNodeLength(Path) > sizeof(Extended))
        {
            RtlCopyMemory(&Extended, Path, sizeof(Extended));
            HidText = (PCSTR)Path + sizeof(Extended);
            if (Extended.HID == UEFI_SERIAL_PNP_ID || Extended.CID == UEFI_SERIAL_PNP_ID ||
                strncmp(HidText, "PNP0501", DevicePathNodeLength(Path) - sizeof(Extended)) == 0)
            {
                RtlStringCchPrintfA(Name + Length, Chars - Length, "%sCOM%lu", Length ? " " : "", Extended.UID + 1);
            }
            else
            {
                RtlStringCchPrintfA(Name + Length, Chars - Length, "%sACPI(%08lX,%lu,%08lX)", Length ? " " : "",
                                    Extended.HID, Extended.UID, Extended.CID);
            }
        }
        else if (DevicePathType(Path) == HARDWARE_DEVICE_PATH && DevicePathSubType(Path) == HW_PCI_DP &&
                 DevicePathNodeLength(Path) >= sizeof(Pci))
        {
            RtlCopyMemory(&Pci, Path, sizeof(Pci));
            RtlStringCchPrintfA(Name + Length, Chars - Length, "%sPCI(%u.%u)", Length ? " " : "",
                                Pci.Device, Pci.Function);
        }
        else if (DevicePathType(Path) != MESSAGING_DEVICE_PATH || DevicePathSubType(Path) != MSG_UART_DP)
        {
            RtlStringCchPrintfA(Name + Length, Chars - Length, "%s%u/%u", Length ? " " : "",
                                DevicePathType(Path), DevicePathSubType(Path));
        }
    }
}

VOID
FwDebugEnable(VOID)
{
    if (FwDebugEnabled)
        return;

    FwDebugEnabled = TRUE;
    if (!UefiSerialFirmwareDisabled)
        UefiSerialProbed = FALSE;
}

VOID
FwDebugAnnounce(
    _In_ PCSTR Application,
    _In_ BOOLEAN NewLog)
{
    CHAR Line[UEFI_SERIAL_LINE_CHARS], Name[UEFI_SERIAL_LINE_CHARS / 2];
    ULONG Port, Adapters, i;
    BOOLEAN Direct;

    if (!FwDebugEnabled || BootServicesExitedFlag)
        return;

    BootLogStart(NewLog);
    if (!UefiSerialProbed)
        UefiSerialProbe();

    Direct = FwArchHasDirectSerial();

    RtlStringCchPrintfA(Line,
                        RTL_NUMBER_OF(Line),
                        "\n%s, firmware %ls revision 0x%08lX, UEFI %lu.%02lu\n",
                        Application,
                        GlobalSystemTable->FirmwareVendor ? GlobalSystemTable->FirmwareVendor : L"(unnamed)",
                        (ULONG)GlobalSystemTable->FirmwareRevision,
                        (ULONG)(GlobalSystemTable->Hdr.Revision >> 16),
                        (ULONG)(GlobalSystemTable->Hdr.Revision & 0xFFFF));
    FwDebugPrint(Line);
#ifdef UEFI_DIRECT_COM1
    BootLogWrite(Direct ? "COM1 probe succeeded\n" : "COM1 probe failed\n");
    BootLogWrite(UefiSerialFirmwareWrites ? "SerialIo enabled\n" : "SerialIo disabled\n");
#endif
    if (UefiSerialCount == 0)
        FwDebugPrint("No firmware serial port\n");

    for (Port = 0; Port < UefiSerialCount; Port++)
    {
        UefiSerialDescribe(Port, Name, RTL_NUMBER_OF(Name));
        RtlStringCchPrintfA(Line,
                            RTL_NUMBER_OF(Line),
                            "Serial port %lu of %lu: %s, %I64u baud",
                            Port + 1,
                            UefiSerialCount,
                            Name,
                            UefiSerialPorts[Port]->Mode ? (ULONGLONG)UefiSerialPorts[Port]->Mode->BaudRate : 0ULL);
        for (i = 0; i < UefiSerialCount; i++)
        {
            /* Do not write through the UART owned by the direct writer. */
            if (Direct && UefiSerialPortIsCom1[i])
                continue;

            UefiSerialWritePort(i, Line);
            UefiSerialWritePort(i, i == Port ? " <- this port\n" : "\n");
        }
        UdpLogWrite(Line);
        UdpLogWrite("\n");
        BootLogWrite(Line);
        BootLogWrite("\n");
    }

    Adapters = UdpLogOpen();
    RtlStringCchPrintfA(Line, RTL_NUMBER_OF(Line), "UDP log broadcast to port 6666 on %lu network adapters\n", Adapters);
    FwDebugPrint(Line);
}
