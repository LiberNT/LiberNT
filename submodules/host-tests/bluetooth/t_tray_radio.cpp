/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tray shows a radio as off when only its configuration says so
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostatl.h>
#include "base/shell/explorer/trayflyouts.cpp"
#include <hostcheck.h>
#include <hostkernel32.h>

/* The constructors of the ATL module */
extern "C" BOOL WINAPI GetModuleHandleExW(DWORD Options, LPCWSTR Name, HMODULE *Module)
{
    *Module = (HMODULE)1;
    return TRUE;
}
extern "C" VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
extern "C" VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }

static ULONG Status, Problem, Flags;

CMAPI CONFIGRET WINAPI
CM_Get_DevNode_Status(PULONG State, PULONG Code, DEVINST Node, ULONG Options)
{
    *State = Status;
    *Code = Problem;
    return CR_SUCCESS;
}

CMAPI CONFIGRET WINAPI
CM_Get_DevNode_Registry_PropertyW(DEVINST Node, ULONG Property, PULONG Type, PVOID Data, PULONG Size, ULONG Options)
{
    if (Property != CM_DRP_CONFIGFLAGS || *Size != sizeof(Flags))
        return CR_FAILURE;
    *(PULONG)Data = Flags;
    if (Type)
        *Type = REG_DWORD;
    return CR_SUCCESS;
}

static BOOL
Disabled(ULONG State, ULONG Code, ULONG Config)
{
    TFYDEVICES Devices = {};

    Status = State;
    Problem = Code;
    Flags = Config;
    Devices.Bluetooth = TRUE;
    TfyAddDevice(&Devices, 1, L"Radio");
    return Devices.cDevices == 1 && Devices.bDisabled[0] && !lstrcmpW(Devices.szInstance[0], L"Radio");
}

static BOOL
Enabled(ULONG State, ULONG Code, ULONG Config)
{
    TFYDEVICES Devices = {};

    Status = State;
    Problem = Code;
    Flags = Config;
    Devices.Bluetooth = TRUE;
    TfyAddDevice(&Devices, 1, L"Radio");
    return Devices.cDevices == 1 && !Devices.bDisabled[0] && !lstrcmpW(Devices.szInstance[0], L"Radio");
}

int
main(void)
{
    HOST_CHECK(Disabled(DN_HAS_PROBLEM, CM_PROB_DISABLED, 0));
    HOST_CHECK(Disabled(DN_STARTED | DN_NEED_RESTART, 0, CONFIGFLAG_DISABLED));
    HOST_CHECK(Disabled(DN_STARTED, 0, CONFIGFLAG_DISABLED));
    HOST_CHECK(Enabled(DN_STARTED | DN_NEED_RESTART, 0, 0));
    HOST_CHECK(Enabled(DN_STARTED, 0, 0));
    return HOST_CHECK_DONE();
}
