/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/data.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

ULONG SACDebug;
BOOLEAN CommandConsoleLaunchingEnabled;

static UNICODE_STRING LinkName = RTL_CONSTANT_STRING(L"\\DosDevices\\SAC");
static BOOLEAN GlobalDataInitialized;
static PKEVENT SACEvent;
static HANDLE SACEventHandle;

BOOLEAN
NTAPI
InitializeGlobalData(
    _In_ PUNICODE_STRING RegistryPath,
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\SAC");
    UNICODE_STRING EventName = RTL_CONSTANT_STRING(L"\\SACEvent");
    NTSTATUS Status;

    PAGED_CODE();

    if (GlobalDataInitialized)
        return TRUE;

    Status = IoCreateSymbolicLink(&LinkName, &DeviceName);
    if (!NT_SUCCESS(Status))
        return FALSE;

    if (!InitializeMemoryManagement())
    {
        IoDeleteSymbolicLink(&LinkName);
        return FALSE;
    }

    GlobalDataInitialized = TRUE;

    Status = PreloadGlobalMessageTable(DriverObject->DriverStart);
    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "unable to pre-load message table: %X\n", Status);
        return FALSE;
    }

    Status = GetCommandConsoleLaunchingPermission(&CommandConsoleLaunchingEnabled);
    if (NT_SUCCESS(Status) && CommandConsoleLaunchingEnabled)
        Status = ImposeSacCmdServiceStartTypePolicy();

    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "unable to apply the command console policy: %X\n", Status);
    }

    Utf8ConversionBuffer = SacAllocatePool(Utf8ConversionBufferSize, GLOBAL_BLOCK_TAG);
    if (!Utf8ConversionBuffer)
        return FALSE;

    Status = ChanMgrInitialize();
    if (!NT_SUCCESS(Status))
        return FALSE;

    SerialPortBuffer = SacAllocatePool(SAC_SERIAL_PORT_BUFFER_SIZE, GLOBAL_BLOCK_TAG);
    if (!SerialPortBuffer)
        return FALSE;

    InitializeCmdEventInfo();

    SACEvent = IoCreateSynchronizationEvent(&EventName, &SACEventHandle);
    if (!SACEvent)
        return FALSE;

    InitializeMachineInformation();

    /* TODO: reload the messages when the Phase1InitComplete callback reports the end of the boot */
    Status = RegisterBlueScreenMachineInformation();
    return NT_SUCCESS(Status);
}

VOID
NTAPI
FreeGlobalData(VOID)
{
    if (!GlobalDataInitialized)
        return;

    if (SACEvent)
    {
        ZwClose(SACEventHandle);
        SACEvent = NULL;
    }

    TearDownGlobalMessageTable();
    IoDeleteSymbolicLink(&LinkName);

    ConMgrShutdown();
    ChanMgrShutdown();

    if (SerialPortBuffer)
        SacFreePool(SerialPortBuffer);

    if (Utf8ConversionBuffer)
        SacFreePool(Utf8ConversionBuffer);

    FreeMachineInformation();
    FreeMemoryManagement();
    GlobalDataInitialized = FALSE;
}
