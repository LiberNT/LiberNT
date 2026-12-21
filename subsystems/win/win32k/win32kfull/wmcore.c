/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window manager state: the user atom table, per-thread and per-process state, client procedures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_ATOM_TABLE_SESSION
{
    PRTL_ATOM_TABLE UserAtomTable;
} W32K_ATOM_TABLE_SESSION;

W32K_DEFINE_SESSION_PART(W32kAtomTableSession, W32K_ATOM_TABLE_SESSION, NULL);

#define W32kAtomTableSessionOf() W32K_FULL_SESSION(W32kAtomTableSession, W32K_ATOM_TABLE_SESSION)

PRTL_ATOM_TABLE *
W32kUserAtomTableOf(VOID)
{
    return &W32kAtomTableSessionOf()->UserAtomTable;
}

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
    PW32K_FULL_DESKTOP FullDesktop = NULL;
    PW32K_THREAD_INFO Info;
    ULONG TopWindow = 0;
    ULONG MessageWindow = 0;
    PTEB Teb;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kThreadQueue(W32Thread) != NULL);

    if (W32Thread->Thread != PsGetCurrentThread())
        return;
    Teb = PsGetThreadTeb(W32Thread->Thread);
    if (Teb == NULL)
        return;
    if (W32Thread->Desktop != NULL)
        FullDesktop = W32kFullDesktop(W32Thread->Desktop);
    if (FullDesktop != NULL)
    {
        TopWindow = HandleToULong(W32kWindowHandle(FullDesktop->DesktopWindow));
        MessageWindow = HandleToULong(W32kWindowHandle(FullDesktop->MessageWindow));
    }

    Info = (PW32K_THREAD_INFO)Teb->Win32ClientInfo;
    _SEH2_TRY
    {
        Info->TopWindow = TopWindow;
        Info->MessageWindow = MessageWindow;
        W32kThreadQueue(W32Thread)->WindowsPublished = (TopWindow != 0);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    /* TODO: the 32-bit TEB of a WoW64 thread */
}

typedef struct _W32K_FULL_PROCESS_SESSION
{
    LIST_ENTRY W32kFullProcesses;
} W32K_FULL_PROCESS_SESSION;

W32K_DEFINE_SESSION_PART(W32kFullProcessSession, W32K_FULL_PROCESS_SESSION, NULL);

#define W32kFullProcessSessionOf() W32K_FULL_SESSION(W32kFullProcessSession, W32K_FULL_PROCESS_SESSION)
#define W32kFullProcesses (W32kFullProcessSessionOf()->W32kFullProcesses)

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

PW32K_FULL_PROCESS
W32kNextFullProcess(
    _In_opt_ PW32K_FULL_PROCESS Previous)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    Entry = (Previous != NULL) ? Previous->Link.Flink : W32kFullProcesses.Flink;
    if (Entry == &W32kFullProcesses)
        return NULL;
    return CONTAINING_RECORD(Entry, W32K_FULL_PROCESS, Link);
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
            FullProcess->StartupPosition.x = (LONG)Parameters->StartingX;
            FullProcess->StartupPosition.y = (LONG)Parameters->StartingY;
            FullProcess->StartupSize.cx = (LONG)Parameters->CountX;
            FullProcess->StartupSize.cy = (LONG)Parameters->CountY;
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
        FullProcess->Process = W32Thread->Process;
        FullProcess->IntegrityLevel = W32kQueryProcessIntegrity(W32Thread->Process->Process);
        InsertTailList(&W32kFullProcesses, &FullProcess->Link);
        InitializeListHead(&FullProcess->Classes);
        InitializeListHead(&FullProcess->RawInputLink);
        InitializeListHead(&FullProcess->ClipboardCache);
        InitializeListHead(&FullProcess->ClipboardStale);
        W32Thread->Process->FullState = FullProcess;
    }
    FullProcess = W32Thread->Process->FullState;
    if (!FullProcess->StartupCaptured && W32Thread->Process->Process == PsGetCurrentProcess())
    {
        W32kCaptureStartupInfo(FullProcess);
        FullProcess->StartupCaptured = TRUE;
    }

    if (W32Thread->FullState == NULL)
    {
        Status = W32kCreateQueue(W32Thread);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (!W32kThreadQueue(W32Thread)->WindowsPublished)
        W32kPublishThreadWindows(W32Thread);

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

    W32kComposeProcessExit(W32Process->Process);
    W32kApiHookProcessExit(W32Process);
    W32kRimProcessExit(W32Process);
    W32kRawInjectionProcessExit(W32Process);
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
    W32kFontSmoothingChanged,
    W32kKeyboardLayoutChanged,
    W32kKeyboardLayoutLeaving,
    W32kWallpaperChanged,
    W32kCursorSchemeChanged,
    W32kSysColorsSet,
    W32kSettingChanged,
    W32kKeyboardIndicatorsChanged,
    W32kThreadHoldsDesktop,
    W32kThreadDesktopChanged,
    W32kInputDesktopSwitched,
    W32kDesktopDisplayChanged,
    W32kRefitMaximizedWindows,
    W32kWindowScreenRect,
    W32kPrivateSystemParameter,
    W32kScreenPointerMoved
};

#define W32K_TAG_FULL_SESSION 'SF3W'

W32K_DECLARE_SESSION_PART(W32kUpdateLockSession);
W32K_DECLARE_SESSION_PART(W32kRawInputSession);
W32K_DECLARE_SESSION_PART(W32kImeHotKeySession);
W32K_DECLARE_SESSION_PART(W32kCursorHistorySession);
W32K_DECLARE_SESSION_PART(W32kDceSession);
W32K_DECLARE_SESSION_PART(W32kTooltipSession);
W32K_DECLARE_SESSION_PART(W32kKeyboardSession);
W32K_DECLARE_SESSION_PART(W32kAttachSession);
W32K_DECLARE_SESSION_PART(W32kLogonSession);
W32K_DECLARE_SESSION_PART(W32kWinEventSession);
W32K_DECLARE_SESSION_PART(W32kGhostSession);
W32K_DECLARE_SESSION_PART(W32kForegroundBoostSession);
W32K_DECLARE_SESSION_PART(W32kShellHookSession);
W32K_DECLARE_SESSION_PART(W32kForegroundSession);
W32K_DECLARE_SESSION_PART(W32kAtomTableSession);
W32K_DECLARE_SESSION_PART(W32kFullProcessSession);
W32K_DECLARE_SESSION_PART(W32kIconCacheSession);
W32K_DECLARE_SESSION_PART(W32kRawDeviceSession);
W32K_DECLARE_SESSION_PART(W32kRimSession);
W32K_DECLARE_SESSION_PART(W32kSystemWindowSession);
W32K_DECLARE_SESSION_PART(W32kHotKeySession);
W32K_DECLARE_SESSION_PART(W32kMenuMetricSession);
W32K_DECLARE_SESSION_PART(W32kSystemClassSession);
W32K_DECLARE_SESSION_PART(W32kHookSession);
W32K_DECLARE_SESSION_PART(W32kUmfdSession);
W32K_DECLARE_SESSION_PART(W32kFontSettingSession);
W32K_DECLARE_SESSION_PART(W32kWallpaperSession);
W32K_DECLARE_SESSION_PART(W32kFontLoadSession);
W32K_DECLARE_SESSION_PART(W32kSystemObjectSession);
W32K_DECLARE_SESSION_PART(W32kFontKeySession);
W32K_DECLARE_SESSION_PART(W32kFontRenderSession);
W32K_DECLARE_SESSION_PART(W32kFontDefaultSession);
W32K_DECLARE_SESSION_PART(W32kFontSubstSession);
W32K_DECLARE_SESSION_PART(W32kFontFamilySession);
W32K_DECLARE_SESSION_PART(W32kFontLinkSession);
W32K_DECLARE_SESSION_PART(W32kFontHandleSession);
W32K_DECLARE_SESSION_PART(W32kFontCacheSession);
W32K_DECLARE_SESSION_PART(W32kFontCookieSession);
W32K_DECLARE_SESSION_PART(W32kRotationSession);
W32K_DECLARE_SESSION_PART(W32kComposeSession);
W32K_DECLARE_SESSION_PART(W32kSystemIconSession);
W32K_DECLARE_SESSION_PART(W32kLntSettingsSession);
W32K_DECLARE_SESSION_PART(W32kScreenPointerSession);
W32K_DECLARE_SESSION_PART(W32kApiHookSession);
W32K_DECLARE_SESSION_PART(W32kRemoteSession);
W32K_DECLARE_SESSION_PART(W32kIamSession);
W32K_DECLARE_SESSION_PART(W32kMagSession);
W32K_DECLARE_SESSION_PART(W32kVisualIdSession);
W32K_DECLARE_SESSION_PART(W32kPalmSession);
W32K_DECLARE_SESSION_PART(W32kInputServiceSession);
W32K_DECLARE_SESSION_PART(W32kSystemServiceSession);

static const PCW32K_SESSION_PART W32kFullSessionParts[] =
{
    &W32kUpdateLockSessionPart,
    &W32kRawInputSessionPart,
    &W32kImeHotKeySessionPart,
    &W32kCursorHistorySessionPart,
    &W32kDceSessionPart,
    &W32kTooltipSessionPart,
    &W32kKeyboardSessionPart,
    &W32kAttachSessionPart,
    &W32kLogonSessionPart,
    &W32kWinEventSessionPart,
    &W32kGhostSessionPart,
    &W32kForegroundBoostSessionPart,
    &W32kShellHookSessionPart,
    &W32kForegroundSessionPart,
    &W32kAtomTableSessionPart,
    &W32kFullProcessSessionPart,
    &W32kIconCacheSessionPart,
    &W32kRawDeviceSessionPart,
    &W32kRimSessionPart,
    &W32kSystemWindowSessionPart,
    &W32kHotKeySessionPart,
    &W32kMenuMetricSessionPart,
    &W32kSystemClassSessionPart,
    &W32kHookSessionPart,
    &W32kUmfdSessionPart,
    &W32kFontSettingSessionPart,
    &W32kWallpaperSessionPart,
    &W32kFontLoadSessionPart,
    &W32kSystemObjectSessionPart,
    &W32kFontKeySessionPart,
    &W32kFontRenderSessionPart,
    &W32kFontDefaultSessionPart,
    &W32kFontSubstSessionPart,
    &W32kFontFamilySessionPart,
    &W32kFontLinkSessionPart,
    &W32kFontHandleSessionPart,
    &W32kFontCacheSessionPart,
    &W32kFontCookieSessionPart,
    &W32kRotationSessionPart,
    &W32kComposeSessionPart,
    &W32kSystemIconSessionPart,
    &W32kLntSettingsSessionPart,
    &W32kScreenPointerSessionPart,
    &W32kApiHookSessionPart,
    &W32kRemoteSessionPart,
    &W32kIamSessionPart,
    &W32kMagSessionPart,
    &W32kVisualIdSessionPart,
    &W32kPalmSessionPart,
    &W32kInputServiceSessionPart,
    &W32kSystemServiceSessionPart,
};

static ULONG W32kFullSessionSize;

NTSTATUS
NTAPI
W32kFullInitialize(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PW32K_SESSION_STATE State;
    PVOID Area;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DriverObject != NULL);

    State = W32GetSessionState();
    ASSERT(State != NULL);
    if (State == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(State->FullState == NULL);

    Status = W32kCreateSessionArea(W32kFullSessionParts, RTL_NUMBER_OF(W32kFullSessionParts), &W32kFullSessionSize,
                                   W32K_TAG_FULL_SESSION, &Area);
    if (!NT_SUCCESS(Status))
        return Status;
    WritePointerRelease((PVOID volatile *)&State->FullState, Area);
    ASSERT(W32kFullSessionArea() == Area);
    ASSERT(W32kUserAtomTable == NULL);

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
