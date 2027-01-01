/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display outputs of the compositor: validation, claims, releases, stale owners
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gpuout.c"
#include <hostrt.h>
#include <string.h>
#include "flipcalls.h"

#define DWM_PID ((HANDLE)(ULONG_PTR)0x40)
#define NEW_DWM_PID ((HANDLE)(ULONG_PTR)0x44)
#define APP_PID ((HANDLE)(ULONG_PTR)0x48)

typedef struct _OWNER_CALL
{
    LUID AdapterLuid;
    ULONG VidPnSourceId;
    HANDLE ProcessId;
    ULONG_PTR Window;
    ULONGLONG Generation;
    ULONG Width;
    ULONG Height;
    BOOLEAN Claim;
} OWNER_CALL;

static W32K_COMPOSE_SESSION State;
static LONG LockDepth;
static PEPROCESS CurrentProcess;
static HANDLE CurrentPid;
static int AppProcessObject, DwmProcessObject, NewDwmProcessObject;
static W32K_PROCESS AppProcess, DwmProcess, NewDwmProcess;
static W32K_THREAD AppThread, DwmThread, NewDwmThread;
static W32K_WINDOW AppWindow, Out1, Out2, NewOut;
static PW32K_WINDOW AllWindows[] = { &AppWindow, &Out1, &Out2, &NewOut };
static ULONG QueryCalls;
static WCHAR QueriedDevice[32];
static NTSTATUS QueryStatus;
static ULONG OwnerCalls;
static OWNER_CALL LastOwner;
static NTSTATUS ClaimStatus;
static NTSTATUS ReleaseStatus;
static BOOLEAN BridgeUnderUserLock;
static BOOLEAN BridgeOutsideOutputLock;

PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }
PEPROCESS PsGetCurrentProcess(VOID) { return CurrentProcess; }
HANDLE PsGetCurrentProcessId(VOID) { return CurrentPid; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }

VOID NTAPI W32kEnterUserShared(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    HOST_CHECK_MSG(State.OutputLockOwner == KeGetCurrentThread(), "the user lock is taken outside the output lock");
    LockDepth++;
}

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth == 1, "the user lock is released while not held");
    LockDepth--;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    HOST_CHECK(LockDepth == 1);
    for (Index = 0; Index < ARRAYSIZE(AllWindows); Index++)
    {
        if (AllWindows[Index]->Header.Handle == (HANDLE)Handle)
            return (AllWindows[Index]->Flags & W32K_WINDOW_KERNEL_DESTROYED) ? NULL : AllWindows[Index];
    }
    return NULL;
}

static ULONG DisplayTurn;

ULONG NTAPI W32kGetDisplayTurnLocked(PCWSTR Device)
{
    HOST_CHECK(LockDepth == 1 && Device[0] == L'\\');
    return DisplayTurn;
}

static VOID BridgeCall(VOID)
{
    BridgeUnderUserLock |= LockDepth != 0;
    BridgeOutsideOutputLock |= State.OutputLockOwner != KeGetCurrentThread();
}

NTSTATUS NTAPI W32kQueryDisplaySource(PCWSTR DeviceName, LUID *AdapterLuid, ULONG *VidPnSourceId)
{
    ULONG Length = 0;

    BridgeCall();
    QueryCalls++;
    while (Length + 1 < ARRAYSIZE(QueriedDevice) && DeviceName[Length] != UNICODE_NULL)
    {
        QueriedDevice[Length] = DeviceName[Length];
        Length++;
    }
    QueriedDevice[Length] = UNICODE_NULL;
    if (!NT_SUCCESS(QueryStatus))
        return QueryStatus;
    AdapterLuid->LowPart = 0x21;
    AdapterLuid->HighPart = 0;
    *VidPnSourceId = DeviceName[Length - 1] == L'2' ? 1 : 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI W32kSetCompositorSourceOwner(const LUID *AdapterLuid, ULONG VidPnSourceId, HANDLE ProcessId,
                                            ULONG_PTR Window, ULONGLONG Generation, ULONG Width, ULONG Height,
                                            BOOLEAN Claim)
{
    BridgeCall();
    OwnerCalls++;
    LastOwner.AdapterLuid = *AdapterLuid;
    LastOwner.VidPnSourceId = VidPnSourceId;
    LastOwner.ProcessId = ProcessId;
    LastOwner.Window = Window;
    LastOwner.Generation = Generation;
    LastOwner.Width = Width;
    LastOwner.Height = Height;
    LastOwner.Claim = Claim;
    return Claim ? ClaimStatus : ReleaseStatus;
}

static BOOLEAN SameDevice(PCWSTR Expected)
{
    ULONG Index;

    for (Index = 0; Expected[Index] != UNICODE_NULL; Index++)
    {
        if (QueriedDevice[Index] != Expected[Index])
            return FALSE;
    }
    return QueriedDevice[Index] == UNICODE_NULL;
}

static BOOLEAN OwnerIs(BOOLEAN Claim, ULONG Source, HANDLE ProcessId, PW32K_WINDOW Window, ULONGLONG Generation,
                       ULONG Width, ULONG Height)
{
    return LastOwner.Claim == Claim && LastOwner.AdapterLuid.LowPart == 0x21 && LastOwner.AdapterLuid.HighPart == 0 &&
           LastOwner.VidPnSourceId == Source && LastOwner.ProcessId == ProcessId &&
           LastOwner.Window == (ULONG_PTR)Window->Header.Handle && LastOwner.Generation == Generation &&
           LastOwner.Width == Width && LastOwner.Height == Height;
}

static VOID SetDevice(PDWM_GPU_OUTPUT Request, PCWSTR Device)
{
    ULONG Index;

    RtlZeroMemory(Request->Device, sizeof(Request->Device));
    for (Index = 0; Device[Index] != UNICODE_NULL; Index++)
        Request->Device[Index] = Device[Index];
}

static DWM_GPU_OUTPUT Output(ULONG Index, PW32K_WINDOW Window, ULONG Width, ULONG Height, PCWSTR Device)
{
    DWM_GPU_OUTPUT Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Output = Index;
    Request.Window = Window != NULL ? (ULONGLONG)(ULONG_PTR)Window->Header.Handle : 0;
    Request.Width = Width;
    Request.Height = Height;
    SetDevice(&Request, Device);
    return Request;
}

static NTSTATUS Send(PDWM_GPU_OUTPUT Request)
{
    NTSTATUS Status = W32kDwmSetGpuOutputRequest(Request);

    HOST_CHECK_MSG(LockDepth == 0 && State.OutputLockOwner == NULL && State.OutputLock == 0,
                   "an output request returns with a lock held");
    return Status;
}

static NTSTATUS Register(ULONG Index, PW32K_WINDOW Window, ULONG Width, ULONG Height, PCWSTR Device)
{
    DWM_GPU_OUTPUT Request = Output(Index, Window, Width, Height, Device);

    return Send(&Request);
}

static NTSTATUS Unregister(ULONG Index)
{
    DWM_GPU_OUTPUT Request = Output(Index, NULL, 0, 0, L"");

    return Send(&Request);
}

static VOID AsProcess(PEPROCESS Process, HANDLE ProcessId)
{
    CurrentProcess = Process;
    CurrentPid = ProcessId;
}

static VOID CheckRefused(PDWM_GPU_OUTPUT Request, NTSTATUS Expected, const char *What)
{
    W32K_GPU_OUTPUT Saved[DWM_MAX_GPU_OUTPUTS];
    ULONG Calls = QueryCalls + OwnerCalls;
    NTSTATUS Status;

    RtlCopyMemory(Saved, State.Outputs, sizeof(Saved));
    Status = Send(Request);
    HOST_CHECK_MSG(Status == Expected, "%s: %08lx instead of %08lx", What, (unsigned long)Status, (unsigned long)Expected);
    HOST_CHECK_MSG(QueryCalls + OwnerCalls == Calls, "%s: a refused request reaches the graphics kernel", What);
    HOST_CHECK_MSG(RtlEqualMemory(Saved, State.Outputs, sizeof(Saved)), "%s: a refused request changes an output", What);
}

static VOID TestShape(VOID)
{
    DWM_GPU_OUTPUT Request;
    ULONG Index;

    Request = Output(0, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1");
    Request.StructSize--;
    CheckRefused(&Request, STATUS_INFO_LENGTH_MISMATCH, "short request");
    Request = Output(DWM_MAX_GPU_OUTPUTS, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "output past the last");
    Request = Output(DWM_MAX_GPU_OUTPUTS, NULL, 0, 0, L"");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "release past the last");
    Request = Output(0, &Out1, 0, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no width");
    Request = Output(0, &Out1, 1920, 0, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no height");
    Request = Output(0, &Out1, (ULONG)MAXLONG + 1, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "width past MAXLONG");
    Request = Output(0, &Out1, 1920, (ULONG)MAXLONG + 1, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "height past MAXLONG");
    Request = Output(0, &Out1, 1920, 1080, L"");
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no device");
    for (Index = 0; Index < ARRAYSIZE(Request.Device); Index++)
        Request.Device[Index] = L'A';
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "unterminated device");
}

static VOID TestAccess(VOID)
{
    DWM_GPU_OUTPUT Request;

    AsProcess((PEPROCESS)&AppProcessObject, APP_PID);
    Request = Output(0, &AppWindow, 1920, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "not the compositor");
    Request = Output(0, NULL, 0, 0, L"");
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "release by another process");
    AsProcess((PEPROCESS)&DwmProcessObject, DWM_PID);
    Request = Output(0, &AppWindow, 1920, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "window of another process");
    Request = Output(0, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1");
    Request.Window = 0x1FFE;
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "unknown window");
}

static VOID TestClaims(VOID)
{
    PW32K_GPU_OUTPUT First = &State.Outputs[0];
    PW32K_GPU_OUTPUT Second = &State.Outputs[1];
    DWM_GPU_OUTPUT Request;

    HOST_CHECK(Register(0, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1") == STATUS_SUCCESS);
    HOST_CHECK_MSG(QueryCalls == 1 && SameDevice(L"\\\\.\\DISPLAY1"), "the output's display is not looked up");
    HOST_CHECK_MSG(OwnerCalls == 1 && OwnerIs(TRUE, 0, DWM_PID, &Out1, 1, 1920, 1080),
                   "the source is not claimed for the output window");
    HOST_CHECK(First->Window == (ULONG_PTR)Out1.Header.Handle && First->Width == 1920 && First->Height == 1080);
    HOST_CHECK(First->Owner.Generation == 1 && First->Owner.ProcessId == DWM_PID && First->Owner.VidPnSourceId == 0);

    HOST_CHECK(Register(0, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1") == STATUS_SUCCESS);
    HOST_CHECK_MSG(QueryCalls == 1 && OwnerCalls == 1, "registering the same output again claims its source again");
    Request = Output(0, &Out1, 1280, 720, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_DEVICE_BUSY, "same output at another size");
    Request = Output(0, &Out2, 1920, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_DEVICE_BUSY, "same output for another window");

    DisplayTurn = DMDO_90;
    Request = Output(0, &Out1, 1920, 1080, L"\\\\.\\DISPLAY1");
    CheckRefused(&Request, STATUS_DEVICE_BUSY, "same output of a display that turned");
    HOST_CHECK(First->Turn == DMDO_DEFAULT);

    HOST_CHECK(Register(1, &Out2, 1280, 1024, L"\\\\.\\DISPLAY2") == STATUS_SUCCESS);
    HOST_CHECK(Second->Turn == DMDO_90);
    DisplayTurn = DMDO_DEFAULT;
    HOST_CHECK(OwnerCalls == 2 && OwnerIs(TRUE, 1, DWM_PID, &Out2, 2, 1280, 1024));
    HOST_CHECK(Second->Owner.Generation == 2 && Second->Owner.VidPnSourceId == 1);

    HOST_CHECK(Unregister(0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(OwnerCalls == 3 && OwnerIs(FALSE, 0, DWM_PID, &Out1, 1, 0, 0), "the source is not released");
    HOST_CHECK(First->Window == 0 && First->Width == 0 && First->Owner.Generation == 0);
    HOST_CHECK(Unregister(0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(OwnerCalls == 3, "a free output is released again");

    ReleaseStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(Unregister(1) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Second->Turn == DMDO_DEFAULT);
    HOST_CHECK_MSG(Second->Window == 0 && Second->Owner.Generation == 2, "a refused release forgets its owner");
    ReleaseStatus = STATUS_SUCCESS;
    HOST_CHECK(Register(1, &Out2, 1280, 1024, L"\\\\.\\DISPLAY2") == STATUS_SUCCESS);
    HOST_CHECK_MSG(OwnerCalls == 6 && OwnerIs(TRUE, 1, DWM_PID, &Out2, 3, 1280, 1024),
                   "the refused release is not retried before the next claim");
    HOST_CHECK(Second->Owner.Generation == 3);

    ReleaseStatus = STATUS_NOT_FOUND;
    HOST_CHECK_MSG(Unregister(1) == STATUS_SUCCESS, "a source the graphics kernel already dropped fails to release");
    HOST_CHECK(Second->Window == 0 && Second->Owner.Generation == 0);
    ReleaseStatus = STATUS_SUCCESS;

    HOST_CHECK(Register(2, &Out1, 800, 600, L"\\\\.\\DISPLAY1") == STATUS_SUCCESS);
    HOST_CHECK(State.Outputs[2].Owner.Generation == 4);
    Out1.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK_MSG(Register(2, &Out2, 800, 600, L"\\\\.\\DISPLAY1") == STATUS_SUCCESS,
                   "an output whose window is gone stays busy");
    HOST_CHECK(OwnerIs(TRUE, 0, DWM_PID, &Out2, 5, 800, 600) && OwnerCalls == 10);
    HOST_CHECK(State.Outputs[2].Window == (ULONG_PTR)Out2.Header.Handle && State.Outputs[2].Owner.Generation == 5);
    Out1.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;

    ClaimStatus = STATUS_DELETE_PENDING;
    HOST_CHECK(Register(3, &Out1, 800, 600, L"\\\\.\\DISPLAY1") == STATUS_DELETE_PENDING);
    HOST_CHECK_MSG(State.Outputs[3].Window == 0 && State.Outputs[3].Owner.Generation == 0,
                   "a refused claim is kept");
    ClaimStatus = STATUS_SUCCESS;
    QueryStatus = STATUS_NOT_FOUND;
    HOST_CHECK(Register(3, &Out1, 800, 600, L"\\\\.\\DISPLAY9") == STATUS_NOT_FOUND);
    HOST_CHECK_MSG(OwnerCalls == 11, "a source is claimed for a display that is not found");
    QueryStatus = STATUS_SUCCESS;
    HOST_CHECK(State.Outputs[3].Window == 0 && State.Outputs[3].Owner.Generation == 0);

    State.NextOutputGeneration = MAXULONGLONG;
    HOST_CHECK(Register(3, &Out1, 800, 600, L"\\\\.\\DISPLAY1") == STATUS_INTEGER_OVERFLOW);
    HOST_CHECK(OwnerCalls == 11 && State.Outputs[3].Owner.Generation == 0);
    State.NextOutputGeneration = 6;
    HOST_CHECK(!BridgeUnderUserLock && !BridgeOutsideOutputLock);
}

static VOID TestCompositorChange(VOID)
{
    PW32K_GPU_OUTPUT Third = &State.Outputs[2];
    ULONG Calls;

    State.Compositor = (PEPROCESS)&NewDwmProcessObject;
    AsProcess((PEPROCESS)&NewDwmProcessObject, NEW_DWM_PID);
    HOST_CHECK_MSG(Register(2, &NewOut, 800, 600, L"\\\\.\\DISPLAY1") == STATUS_SUCCESS,
                   "the previous compositor's output stays busy");
    HOST_CHECK(OwnerCalls == 13 && OwnerIs(TRUE, 0, NEW_DWM_PID, &NewOut, 7, 800, 600));
    HOST_CHECK(Third->Owner.ProcessId == NEW_DWM_PID && Third->Owner.Generation == 7);

    AsProcess((PEPROCESS)&DwmProcessObject, DWM_PID);
    Calls = OwnerCalls;
    W32kReleaseGpuOutputs(&State);
    HOST_CHECK_MSG(OwnerCalls == Calls && Third->Owner.Generation == 7, "another process releases the compositor's outputs");
    AsProcess((PEPROCESS)&NewDwmProcessObject, NEW_DWM_PID);
    W32kReleaseGpuOutputs(&State);
    HOST_CHECK(OwnerCalls == Calls + 1 && OwnerIs(FALSE, 0, NEW_DWM_PID, &NewOut, 7, 0, 0));
    HOST_CHECK(Third->Window == 0 && Third->Owner.Generation == 0);
    HOST_CHECK(State.OutputLockOwner == NULL && State.OutputLock == 0 && LockDepth == 0);
}

int main(void)
{
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    AsProcess((PEPROCESS)&DwmProcessObject, DWM_PID);

    AppProcess.Process = (PEPROCESS)&AppProcessObject;
    DwmProcess.Process = (PEPROCESS)&DwmProcessObject;
    NewDwmProcess.Process = (PEPROCESS)&NewDwmProcessObject;
    AppThread.Process = &AppProcess;
    DwmThread.Process = &DwmProcess;
    NewDwmThread.Process = &NewDwmProcess;
    AppWindow.Header.Handle = (HANDLE)0x1002;
    AppWindow.Thread = &AppThread;
    Out1.Header.Handle = (HANDLE)0x1010;
    Out1.Thread = &DwmThread;
    Out2.Header.Handle = (HANDLE)0x1014;
    Out2.Thread = &DwmThread;
    NewOut.Header.Handle = (HANDLE)0x1018;
    NewOut.Thread = &NewDwmThread;

    TestShape();
    TestAccess();
    TestClaims();
    TestCompositorChange();
    return HOST_CHECK_DONE();
}
