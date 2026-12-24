/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program that opens an adapter while the adapter is being reset waits for the reset instead of losing the adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include "drivers/directx/dxgkrnl/gpuva_core.c"
#include <hostrt.h>

typedef enum _RESET_END
{
    ResetReopens,
    ResetFailsAdapter,
    ResetNeverEnds
} RESET_END;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static UCHAR ProgramObject[64];
static RESET_END End;
static BOOLEAN ResetOwnsMutex, SystemOpener;
static ULONG Waits, Creates, CallsHeld;

BOOLEAN
DxgkCapsCoreInterfaceVersionAtLeast(ULONG InterfaceVersion, ULONG Level)
{
    HOST_CHECK(InterfaceVersion == DXGKDDI_INTERFACE_VERSION_WDDM2_0);
    return TRUE;
}

PETHREAD NTAPI
PsGetCurrentThread(VOID)
{
    return (PETHREAD)(ULONG_PTR)0x1000;
}

BOOLEAN NTAPI
PsIsThreadTerminating(PETHREAD Thread)
{
    HOST_CHECK(Thread == PsGetCurrentThread());
    return FALSE;
}

BOOLEAN NTAPI
PsIsSystemProcess(PEPROCESS Object)
{
    HOST_CHECK(Object == (PEPROCESS)ProgramObject);
    return SystemOpener;
}

VOID NTAPI
RtlRbInsertNodeEx(PRTL_RB_TREE Tree, PRTL_BALANCED_NODE Parent, BOOLEAN Right, PRTL_BALANCED_NODE Node)
{
    HOST_CHECK(Tree->Root == NULL && Parent == NULL);
    Tree->Root = Tree->Min = Node;
}

BOOLEAN
DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(a == &Adapter);
    if (a->KmdCallsBlocked != 0 && a->KmdExclusiveOwnerThread != PsGetCurrentThread())
        return FALSE;
    CallsHeld++;
    return TRUE;
}

VOID
DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(a == &Adapter);
    HOST_CHECK(CallsHeld == 1);
    CallsHeld--;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Adapter.KmdExclusiveMutex);
    HOST_CHECK(Timeout != NULL && Timeout->QuadPart < 0);
    HOST_CHECK(CallsHeld == 0);
    Waits++;
    HOST_CHECK(ResetOwnsMutex);
    if (End == ResetNeverEnds)
    {
        Adapter.RundownStarted = 1;
        return STATUS_TIMEOUT;
    }
    if (End == ResetReopens)
        Adapter.KmdCallsBlocked = 0;
    else
        Adapter.DeviceFailed = 1;
    ResetOwnsMutex = FALSE;
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Adapter.KmdExclusiveMutex);
    HOST_CHECK(!ResetOwnsMutex);
    return 0;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
CreateProcessDdi(IN_CONST_HANDLE hAdapter, INOUT_PDXGKARG_CREATEPROCESS Args)
{
    HOST_CHECK(CallsHeld == 1);
    HOST_CHECK(Args->hDxgkProcess == (HANDLE)&Process);
    Creates++;
    Args->hKmdProcess = (HANDLE)(ULONG_PTR)0x5000;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DestroyProcessDdi(IN_CONST_HANDLE hAdapter, IN_CONST_HANDLE hKmdProcess)
{
    return STATUS_SUCCESS;
}

static NTSTATUS
Create(BOOLEAN Resetting, RESET_END ResetEnd)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Process, sizeof(Process));
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    Adapter.MiniportContext = &Miniport;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_0;
    Miniport.InitData.s.DxgkDdiCreateProcess = CreateProcessDdi;
    Miniport.InitData.s.DxgkDdiDestroyProcess = DestroyProcessDdi;
    Process.Process = (PEPROCESS)ProgramObject;
    End = ResetEnd;
    ResetOwnsMutex = Resetting;
    Adapter.KmdCallsBlocked = Resetting;
    Waits = 0;
    Creates = 0;
    CallsHeld = 0;
    return DxgkGpuVaCreateProcess(&Adapter, &Process);
}

int
main(void)
{
    NTSTATUS Status;

    Status = Create(FALSE, ResetReopens);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "opening an idle adapter fails with 0x%08X", Status);
    HOST_CHECK(Waits == 0 && Creates == 1 && Process.MiniportProcessCreated);

    Status = Create(TRUE, ResetReopens);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "opening an adapter during its reset fails with 0x%08X", Status);
    HOST_CHECK(Waits == 1 && Creates == 1 && CallsHeld == 0);
    HOST_CHECK(Process.MiniportProcessCreated && Process.hMiniportProcess == (HANDLE)(ULONG_PTR)0x5000);

    Status = Create(TRUE, ResetFailsAdapter);
    HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "opening an adapter that did not survive its reset gives 0x%08X", Status);
    HOST_CHECK(Waits == 1 && Creates == 0 && !Process.MiniportProcessCreated);

    Status = Create(TRUE, ResetNeverEnds);
    HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "opening an adapter that is being removed gives 0x%08X", Status);
    HOST_CHECK(Waits == 1 && Creates == 0 && !Process.MiniportProcessCreated);

    SystemOpener = TRUE;
    Status = Create(TRUE, ResetReopens);
    HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "the desktop, which holds its present lock here, gets 0x%08X", Status);
    HOST_CHECK(Waits == 0 && Creates == 0);
    return HOST_CHECK_DONE();
}
