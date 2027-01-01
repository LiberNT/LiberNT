/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/data.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include "terminal.h"

ULONG SACDebug;
BOOLEAN CommandConsoleLaunchingEnabled;

static UNICODE_STRING ConsoleLink = RTL_CONSTANT_STRING(L"\\DosDevices\\SAC");
static HANDLE ConsoleEvent;
static BOOLEAN HasGlobalData;

static
VOID
ApplyCommandConsolePolicy(VOID)
{
    NTSTATUS Status;

    Status = GetCommandConsoleLaunchingPermission(&CommandConsoleLaunchingEnabled);
    if (NT_SUCCESS(Status) && CommandConsoleLaunchingEnabled)
        Status = ImposeSacCmdServiceStartTypePolicy();

    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "the command console policy is not applied: %X\n", Status);
    }
}

static
BOOLEAN
AllocateBuffers(VOID)
{
    SerialPortBuffer = SacAllocatePool(SAC_SERIAL_PORT_BUFFER_SIZE, GLOBAL_BLOCK_TAG);
    Utf8ConversionBuffer = SacAllocatePool(Utf8ConversionBufferSize, GLOBAL_BLOCK_TAG);
    return SerialPortBuffer && Utf8ConversionBuffer;
}

static
BOOLEAN
CreateConsoleEvent(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SACEvent");

    return IoCreateSynchronizationEvent(&Name, &ConsoleEvent) != NULL;
}

BOOLEAN
NTAPI
InitializeGlobalData(
    _In_ PUNICODE_STRING RegistryPath,
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING Device = RTL_CONSTANT_STRING(L"\\Device\\SAC");

    PAGED_CODE();

    if (HasGlobalData)
        return TRUE;

    if (!NT_SUCCESS(IoCreateSymbolicLink(&ConsoleLink, &Device)))
        return FALSE;

    HasGlobalData = InitializeMemoryManagement();
    if (!HasGlobalData)
    {
        IoDeleteSymbolicLink(&ConsoleLink);
        return FALSE;
    }

    /* From here on the caller cleans up with DeleteGlobalData */
    if (!NT_SUCCESS(PreloadGlobalMessageTable(DriverObject->DriverStart)) || !AllocateBuffers())
        return FALSE;

    ApplyCommandConsolePolicy();
    /* TODO: the events that the command prompt service registers */

    if (!NT_SUCCESS(ChanMgrInitialize()) || !CreateConsoleEvent())
        return FALSE;

    /* TODO: reload the messages when the Phase1InitComplete callback reports the end of the boot */
    InitializeMachineInformation();
    return NT_SUCCESS(RegisterBlueScreenMachineInformation());
}

VOID
NTAPI
DeleteGlobalData(VOID)
{
    if (!HasGlobalData)
        return;

    HasGlobalData = FALSE;
    ConMgrShutdown();
    ChanMgrShutdown();
    FreeMachineInformation();

    if (ConsoleEvent)
        ZwClose(ConsoleEvent);

    ConsoleEvent = NULL;

    if (Utf8ConversionBuffer)
        SacFreePool(Utf8ConversionBuffer);

    if (SerialPortBuffer)
        SacFreePool(SerialPortBuffer);

    TearDownGlobalMessageTable();
    FreeMemoryManagement();
    IoDeleteSymbolicLink(&ConsoleLink);
}
