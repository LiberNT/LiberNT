/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window manager state: the user atom table, per-thread and per-process state, client procedures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

PRTL_ATOM_TABLE W32kUserAtomTable;

ULONG
W32kGetTickCount(VOID)
{
    ULARGE_INTEGER Ticks;

    Ticks.QuadPart = SharedUserData->TickCountQuad;
    return (ULONG)((Ticks.QuadPart * SharedUserData->TickCountMultiplier) >> 24);
}

DWORD
W32kGetMessagePos(VOID)
{
    POINT Point;

    ASSERT(W32kIsUserLocked());

    W32kGetCursorPosition(&Point);
    return MAKELONG((SHORT)Point.x, (SHORT)Point.y);
}

NTSTATUS
W32kCopyUnicodeStringFromUser(
    _Out_ PUNICODE_STRING Captured,
    _In_opt_ PUNICODE_STRING UserString,
    _In_ BOOLEAN AllowAtom)
{
    UNICODE_STRING Local;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlZeroMemory(Captured, sizeof(*Captured));
    if (UserString == NULL)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserString, sizeof(*UserString), sizeof(ULONG));
        Local = *UserString;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (AllowAtom && IS_INTRESOURCE(Local.Buffer))
    {
        Captured->Buffer = Local.Buffer;
        return STATUS_SUCCESS;
    }

    if ((Local.Length & 1) != 0 || (Local.Length != 0 && Local.Buffer == NULL))
        return STATUS_INVALID_PARAMETER;

    Captured->Buffer = ExAllocatePoolWithTag(PagedPool, Local.Length + sizeof(WCHAR), W32K_TAG_TEXT);
    if (Captured->Buffer == NULL)
        return STATUS_NO_MEMORY;

    _SEH2_TRY
    {
        if (Local.Length != 0)
        {
            ProbeForRead(Local.Buffer, Local.Length, sizeof(WCHAR));
            RtlCopyMemory(Captured->Buffer, Local.Buffer, Local.Length);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Captured->Buffer, W32K_TAG_TEXT);
        Captured->Buffer = NULL;
        return Status;
    }

    Captured->Length = Local.Length;
    Captured->MaximumLength = Local.Length + sizeof(WCHAR);
    Captured->Buffer[Local.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

VOID
W32kFreeCapturedString(
    _Inout_ PUNICODE_STRING Captured)
{
    if (Captured->Buffer != NULL && !IS_INTRESOURCE(Captured->Buffer))
        ExFreePoolWithTag(Captured->Buffer, W32K_TAG_TEXT);
    RtlZeroMemory(Captured, sizeof(*Captured));
}

VOID
W32kPublishThreadWindows(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_DESKTOP FullDesktop;
    PW32K_THREAD_INFO Info;
    PTEB Teb;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread->Thread != PsGetCurrentThread() || W32Thread->Desktop == NULL)
        return;

    FullDesktop = W32kFullDesktop(W32Thread->Desktop);
    Teb = PsGetThreadTeb(W32Thread->Thread);
    if (FullDesktop == NULL || Teb == NULL)
        return;

    Info = (PW32K_THREAD_INFO)Teb->Win32ClientInfo;
    _SEH2_TRY
    {
        Info->TopWindow = HandleToULong(W32kWindowHandle(FullDesktop->DesktopWindow));
        Info->MessageWindow = HandleToULong(W32kWindowHandle(FullDesktop->MessageWindow));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    /* TODO: the 32-bit TEB of a WoW64 thread */
}

static LIST_ENTRY W32kFullProcesses;

/* Another process's W32K_PROCESS is freed outside the user lock: reach it only through a state still on this list */
PW32K_FULL_PROCESS
W32kLookupFullProcess(
    _In_ PEPROCESS Process)
{
    PW32K_FULL_PROCESS FullProcess;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = W32kFullProcesses.Flink; Entry != &W32kFullProcesses; Entry = Entry->Flink)
    {
        FullProcess = CONTAINING_RECORD(Entry, W32K_FULL_PROCESS, Link);
        ASSERT(FullProcess->Process->FullState == FullProcess);
        if (FullProcess->Process->Process == Process)
            return FullProcess;
    }
    return NULL;
}

VOID
W32kReleaseProcessIdle(
    _In_ PW32K_PROCESS_IDLE Idle)
{
    LONG References = InterlockedDecrement(&Idle->References);

    ASSERT(References >= 0);
    if (References == 0)
        ExFreePoolWithTag(Idle, W32K_TAG_FULL);
}

VOID
W32kSetThreadIdle(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Thread->Process);

    ASSERT(W32kIsUserLocked());

    if (FullProcess != NULL && FullProcess->Idle != NULL)
        KeSetEvent(&FullProcess->Idle->Event, IO_NO_INCREMENT, FALSE);
}

ULONG
W32kModifyStartupFlags(
    _Inout_ PW32K_FULL_PROCESS FullProcess,
    _In_ ULONG Mask,
    _In_ ULONG Flags)
{
    ULONG Previous = FullProcess->StartupFlags;

    ASSERT(W32kIsUserLockedExclusive());

    FullProcess->StartupFlags = (Previous & ~Mask) | Flags;
    return Previous;
}

static
VOID
W32kCaptureStartupInfo(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PPEB Peb = PsGetProcessPeb(PsGetCurrentProcess());

    if (Peb == NULL)
        return;
    _SEH2_TRY
    {
        ProbeForRead(Peb, sizeof(*Peb), sizeof(ULONG_PTR));
        Parameters = Peb->ProcessParameters;
        if (Parameters != NULL)
        {
            ProbeForRead(Parameters, sizeof(*Parameters), sizeof(ULONG_PTR));
            FullProcess->StartupFlags = Parameters->WindowFlags;
            FullProcess->StartupShow = (USHORT)Parameters->ShowWindowFlags;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        FullProcess->StartupFlags = 0;
        FullProcess->StartupShow = 0;
    }
    _SEH2_END;
}

NTSTATUS
W32kEnsureThreadState(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread->Process->FullState == NULL)
    {
        FullProcess = ExAllocatePoolZero(PagedPool, sizeof(*FullProcess), W32K_TAG_FULL);
        if (FullProcess == NULL)
            return STATUS_NO_MEMORY;
        FullProcess->Idle = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*FullProcess->Idle), W32K_TAG_FULL);
        if (FullProcess->Idle == NULL)
        {
            ExFreePoolWithTag(FullProcess, W32K_TAG_FULL);
            return STATUS_NO_MEMORY;
        }
        FullProcess->Idle->References = 1;
        KeInitializeEvent(&FullProcess->Idle->Event, NotificationEvent, FALSE);
        if (W32Thread->Process->Process == PsGetCurrentProcess())
            W32kCaptureStartupInfo(FullProcess);
        FullProcess->Process = W32Thread->Process;
        FullProcess->IntegrityLevel = W32kQueryProcessIntegrity(W32Thread->Process->Process);
        InsertTailList(&W32kFullProcesses, &FullProcess->Link);
        InitializeListHead(&FullProcess->Classes);
        InitializeListHead(&FullProcess->RawInputLink);
        InitializeListHead(&FullProcess->ClipboardCache);
        InitializeListHead(&FullProcess->ClipboardStale);
        W32Thread->Process->FullState = FullProcess;
    }

    if (W32Thread->FullState == NULL)
    {
        Status = W32kCreateQueue(W32Thread);
        if (!NT_SUCCESS(Status))
            return Status;
        W32kPublishThreadWindows(W32Thread);
    }

    ASSERT(W32kThreadQueue(W32Thread)->Thread == W32Thread);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
W32kFullThreadExit(
    _Inout_ PW32K_THREAD W32Thread)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kUmfdThreadExit(W32Thread->Thread);
    W32kFreeThreadHooks(W32Thread);
    W32kFreeThreadWinEvents(W32Thread);
    W32kClipboardThreadExit(W32Thread);
    W32kBlockInputThreadExit(W32Thread);
    if (W32Thread->FullState == NULL)
        return;

    W32kDestroyThreadWindows(W32Thread);
    W32kFreeThreadInputContexts(W32Thread);
    W32kReleaseThreadDces(W32Thread);
    W32kFreeThreadHotKeys(W32Thread);
    W32kDestroyQueue(W32Thread);
    ASSERT(W32Thread->FullState == NULL);
}

static
VOID
NTAPI
W32kFullProcessExit(
    _Inout_ PW32K_PROCESS W32Process)
{
    PW32K_FULL_PROCESS FullProcess = W32Process->FullState;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (FullProcess == NULL)
        return;

    W32kDestroyProcessClasses(W32Process);
    ASSERT(IsListEmpty(&FullProcess->Classes));
    W32kRawInputProcessExit(FullProcess);
    ASSERT(IsListEmpty(&FullProcess->RawInputLink));
    W32kClipboardProcessExit(FullProcess);
    ASSERT(IsListEmpty(&FullProcess->ClipboardCache));
    ASSERT(IsListEmpty(&FullProcess->ClipboardStale));
    W32kFreeUipiFilter(&FullProcess->MessageFilter);
    W32kFreeTouchInjection(FullProcess);
    ASSERT(FullProcess->TouchInjection == NULL);
    RemoveEntryList(&FullProcess->Link);
    KeSetEvent(&FullProcess->Idle->Event, IO_NO_INCREMENT, FALSE);
    W32kReleaseProcessIdle(FullProcess->Idle);
    FullProcess->Idle = NULL;
    W32Process->FullState = NULL;
    ExFreePoolWithTag(FullProcess, W32K_TAG_FULL);
}

static
NTSTATUS
NTAPI
W32kFullDesktopCreate(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->FullState == NULL);
    ASSERT(Desktop->Info != NULL);

    Desktop->FullState = ExAllocatePoolZero(PagedPool, sizeof(W32K_FULL_DESKTOP), W32K_TAG_FULL);
    if (Desktop->FullState == NULL)
        return STATUS_NO_MEMORY;

    return W32kCreateDesktopWindows(Desktop);
}

static
VOID
NTAPI
W32kFullDesktopDelete(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->FullState == NULL)
        return;

    W32kDestroyDesktopWindows(Desktop);
    W32kReleaseDesktopClassViews(Desktop);
    ExFreePoolWithTag(Desktop->FullState, W32K_TAG_FULL);
    Desktop->FullState = NULL;
}

static
VOID
NTAPI
W32kFullGdiProcessExit(
    _Inout_ PW32K_PROCESS W32Process)
{
    PAGED_CODE();
    W32kGdiProcessExit(W32Process);
}

static const W32K_FULL_CALLBACKS W32kCallbacks =
{
    W32kFullThreadExit,
    W32kFullProcessExit,
    W32kFullDesktopCreate,
    W32kFullDesktopDelete,
    W32kFullGdiProcessExit,
    W32kUpdateSystemColorObjects,
    W32kGetDcEnumClip,
    W32kDeleteDce,
    W32kClipboardWindowStationDelete,
    W32kTopLevelWindow,
    W32kFontSmoothingChanged
};

NTSTATUS
NTAPI
W32kFullInitialize(
    _In_ PDRIVER_OBJECT DriverObject)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kUserAtomTable == NULL);
    ASSERT(DriverObject != NULL);

    InitializeListHead(&W32kFullProcesses);

    Status = RtlCreateAtomTable(0, &W32kUserAtomTable);
    if (!NT_SUCCESS(Status))
        return Status;

    W32kEnterUserExclusive();
    Status = W32kInitializeClasses();
    if (NT_SUCCESS(Status))
        Status = W32kInitializeWindows();
    if (NT_SUCCESS(Status))
    {
        W32kInitializeHooks();
        W32kInitializeWinEvents();
        W32kInitializeInputContexts();
        W32kInitializeRawInput();
        W32kInitializeRawDevices(DriverObject);
    }
    if (NT_SUCCESS(Status))
        Status = W32kInitializeCursors();
    if (NT_SUCCESS(Status))
        W32kInitializeMenus();
    if (NT_SUCCESS(Status))
    {
        W32kInitializeWindowPositions();
        W32kInitializeDces();
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return Status;

    Status = W32kInitializeGdiObjects();
    if (NT_SUCCESS(Status))
        Status = W32kInitializeDcs();
    if (NT_SUCCESS(Status))
        Status = W32kFontInitialize();
    if (!NT_SUCCESS(Status))
        return Status;

    W32kRegisterFullCallbacks(&W32kCallbacks);
    W32kEnterUserExclusive();
    W32kFontSmoothingChanged(W32kGetSystemParameterLocked(SPI_GETFONTSMOOTHING),
                             W32kGetSystemParameterLocked(SPI_GETFONTSMOOTHINGTYPE),
                             W32kGetSystemParameterLocked(SPI_GETFONTSMOOTHINGORIENTATION));
    W32kLeaveUser();
    return W32kCreateSystemColorObjects();
}

NTSTATUS
NTAPI
NtUserInitializeClientPfnArrays(
    _In_ const ULONGLONG *ProcsA,
    _In_ const ULONGLONG *ProcsW,
    _In_ const ULONGLONG *Workers,
    _In_ HINSTANCE User32)
{
    W32K_CLIENT_PFNS Local;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_THREAD W32Thread;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlZeroMemory(&Local, sizeof(Local));
    _SEH2_TRY
    {
        ProbeForRead(ProcsA, W32kProcCount * sizeof(ULONGLONG), sizeof(ULONG));
        ProbeForRead(ProcsW, W32kProcCount * sizeof(ULONGLONG), sizeof(ULONG));
        ProbeForRead(Workers, W32K_CLIENT_WORKER_COUNT * sizeof(ULONGLONG), sizeof(ULONG));
        for (Index = 0; Index < W32kProcCount; Index++)
        {
            Local.ProcsA[Index] = (ULONG_PTR)ProcsA[Index];
            Local.ProcsW[Index] = (ULONG_PTR)ProcsW[Index];
        }
        for (Index = 0; Index < W32K_CLIENT_WORKER_COUNT; Index++)
            Local.Workers[Index] = (ULONG_PTR)Workers[Index];
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return STATUS_INVALID_PARAMETER;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
    {
        FullProcess = W32kFullProcess(W32Thread->Process);
        Local.Initialized = TRUE;
        Local.User32 = (ULONG_PTR)User32;
        FullProcess->Pfns = Local;
    }
    W32kLeaveUser();
    return Status;
}
