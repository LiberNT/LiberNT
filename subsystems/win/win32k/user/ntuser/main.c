/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS Win32k subsystem
 * PURPOSE:          Driver entry and initialization of win32k
 * FILE:             win32ss/user/ntuser/main.c
 * PROGRAMER:
 */

#include <win32k.h>
#include <internal/exwin32reg.h>
#include <napi.h>
#include <winbase_undoc.h>
#include "dcomposition.h"
#include "composition.h"
#include "drivers/wddm/wddm_bridge.h"

#define NDEBUG
#include <debug.h>
#include <kdros.h>

HANDLE hModuleWin;

NTSTATUS ExitProcessCallback(PEPROCESS Process, PUSER_INTERACTIVE_RELEASE Release);
NTSTATUS NTAPI ExitThreadCallback(PETHREAD Thread);

/* Undocumented but exported ntoskrnl function */
NTKERNELAPI
PPEB
NTAPI
PsGetProcessPeb(PEPROCESS Process);

// TODO: Should be moved to some GDI header
NTSTATUS GdiProcessCreate(PEPROCESS Process);
NTSTATUS GdiProcessDestroy(PEPROCESS Process);
NTSTATUS GdiThreadCreate(PETHREAD Thread);
NTSTATUS GdiThreadDestroy(PETHREAD Thread);

PSERVERINFO gpsi = NULL; // Global User Server Information.

PPROCESSINFO ppiScrnSaver;
PPROCESSINFO gppiList = NULL;

extern ULONG_PTR Win32kSSDT[];
extern UCHAR Win32kSSPT[];
extern ULONG Win32kNumberOfSysCalls;

#if DBG
void
NTAPI
DbgPreServiceHook(ULONG ulSyscallId, PULONG_PTR pulArguments)
{
    GdiDbgPreServiceHook(ulSyscallId, pulArguments);
    UserDbgPreServiceHook(ulSyscallId, pulArguments);
}

ULONG_PTR
NTAPI
DbgPostServiceHook(ULONG ulSyscallId, ULONG_PTR ulResult)
{
    ulResult = GdiDbgPostServiceHook(ulSyscallId, ulResult);
    ulResult = UserDbgPostServiceHook(ulSyscallId, ulResult);
    return ulResult;
}
#endif


NTSTATUS
AllocW32Process(IN  PEPROCESS Process,
                OUT PPROCESSINFO* W32Process)
{
    PPROCESSINFO ppiCurrent;
    NTSTATUS Status;

    TRACE_CH(UserProcess, "In AllocW32Process(0x%p)\n", Process);

    /* Check that we were not called with an already existing Win32 process info */
    ppiCurrent = PsGetProcessWin32Process(Process);
    if (ppiCurrent)
    {
        *W32Process = ppiCurrent;
        return STATUS_SUCCESS;
    }

    /* Allocate a new Win32 process info */
    ppiCurrent = ExAllocatePoolWithTag(NonPagedPool,
                                       sizeof(*ppiCurrent),
                                       USERTAG_PROCESSINFO);
    if (ppiCurrent == NULL)
    {
        ERR_CH(UserProcess, "Failed to allocate ppi for PID:0x%lx\n",
               HandleToUlong(Process->UniqueProcessId));
        return STATUS_NO_MEMORY;
    }

    TRACE_CH(UserProcess, "Allocated ppi 0x%p for PID:0x%lx\n",
             ppiCurrent, HandleToUlong(Process->UniqueProcessId));

    RtlZeroMemory(ppiCurrent, sizeof(*ppiCurrent));

    Status = PsSetProcessWin32Process(Process, ppiCurrent, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(ppiCurrent, USERTAG_PROCESSINFO);
        return Status;
    }

    IntReferenceProcessInfo(ppiCurrent);

    *W32Process = ppiCurrent;
    return STATUS_SUCCESS;
}

/*
 * Called from IntDereferenceProcessInfo
 */
VOID
UserDeleteW32Process(
    _Pre_notnull_ __drv_freesMem(Mem) PPROCESSINFO ppiCurrent)
{
    if (ppiCurrent->InputIdleEvent)
    {
        /* Free the allocated memory */
        ExFreePoolWithTag(ppiCurrent->InputIdleEvent, USERTAG_EVENT);
    }

    /* Close the startup desktop */
    if (ppiCurrent->rpdeskStartup)
        ObDereferenceObject(ppiCurrent->rpdeskStartup);

#if DBG
    if (DBG_IS_CHANNEL_ENABLED(ppiCurrent, DbgChUserObj, WARN_LEVEL))
    {
        TRACE_PPI(ppiCurrent, UserObj, "Dumping user handles now that process info %p is gets freed.\n", ppiCurrent);
        DbgUserDumpHandleTable();
    }
#endif

    if (ppiCurrent->ClientProcs)
        ExFreePoolWithTag(ppiCurrent->ClientProcs, USERTAG_PROCESSINFO);

    /* Free the PROCESSINFO */
    ExFreePoolWithTag(ppiCurrent, USERTAG_PROCESSINFO);
}

NTSTATUS
UserProcessCreate(PEPROCESS Process)
{
    PPROCESSINFO ppiCurrent = PsGetProcessWin32Process(Process);
    ASSERT(ppiCurrent);

    InitializeListHead(&ppiCurrent->DriverObjListHead);
    ExInitializeFastMutex(&ppiCurrent->DriverObjListLock);

    {
        PKEVENT Event;

        /* Allocate memory for the event structure */
        Event = ExAllocatePoolWithTag(NonPagedPool,
                                      sizeof(*Event),
                                      USERTAG_EVENT);
        if (Event)
        {
            /* Initialize the kernel event */
            KeInitializeEvent(Event,
                              SynchronizationEvent,
                              FALSE);
        }
        else
        {
            /* Out of memory */
            DPRINT("CreateEvent() failed\n");
            KeBugCheck(0);
        }

        /* Set the event */
        ppiCurrent->InputIdleEvent = Event;
        KeInitializeEvent(ppiCurrent->InputIdleEvent, NotificationEvent, FALSE);
    }

    ppiCurrent->peProcess = Process;
    ppiCurrent->W32Pid = HandleToUlong(PsGetProcessId(Process));
    InitializeListHead(&ppiCurrent->MsgFilterList);

    /* Setup process flags */
    ppiCurrent->W32PF_flags |= W32PF_PROCESSCONNECTED;
    {
        PPEB Peb = PsGetProcessPeb(Process);
        PRTL_USER_PROCESS_PARAMETERS ProcessParams;
        ULONG WindowFlags = 0;

        if (Peb)
        {
            _SEH2_TRY
            {
                ProbeForRead(&Peb->ProcessParameters, sizeof(Peb->ProcessParameters), sizeof(PVOID));
                ProcessParams = *(PRTL_USER_PROCESS_PARAMETERS volatile *)&Peb->ProcessParameters;
                if (ProcessParams)
                {
                    ProbeForRead(&ProcessParams->WindowFlags, sizeof(ProcessParams->WindowFlags), sizeof(ULONG));
                    WindowFlags = ProcessParams->WindowFlags;
                }
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                WindowFlags = 0;
            }
            _SEH2_END;
        }
        if (WindowFlags & STARTF_SCREENSAVER)
        {
            ppiScrnSaver = ppiCurrent;
            ppiCurrent->W32PF_flags |= W32PF_SCREENSAVER;
        }
    }

    IntApplyProcessStart(ppiCurrent);

    return STATUS_SUCCESS;
}

NTSTATUS
UserProcessDestroy(PEPROCESS Process, PUSER_INTERACTIVE_RELEASE Release)
{
    PPROCESSINFO ppiCurrent = PsGetProcessWin32Process(Process);
    ASSERT(ppiCurrent);

    if (ppiScrnSaver == ppiCurrent)
        ppiScrnSaver = NULL;

    IntFreeImeHotKeys();

    if (gpwlCache)
    {
        ExFreePoolWithTag(gpwlCache, USERTAG_WINDOWLIST);
        gpwlCache = NULL;
    }

    /* Destroy user objects */
    UserDestroyObjectsForOwner(gHandleTable, ppiCurrent);
    IntUipiFreeProcessFilters(ppiCurrent);
    RawInputCleanupProcess(ppiCurrent);
    PointerCleanupProcess(ppiCurrent);
    UserCleanupPowerSettingNotifications(ppiCurrent);

    TRACE_CH(UserProcess, "Freeing ppi 0x%p\n", ppiCurrent);
#if DBG
    if (DBG_IS_CHANNEL_ENABLED(ppiCurrent, DbgChUserObj, WARN_LEVEL))
    {
        TRACE_CH(UserObj, "Dumping user handles at the end of the process %s (Info %p).\n",
            ppiCurrent->peProcess->ImageFileName, ppiCurrent);
        DbgUserDumpHandleTable();
    }
#endif

    /* Remove it from the list of GUI apps */
    co_IntGraphicsCheck(FALSE);

    /*
     * Deregister logon application automatically
     */
    {
        PUSER_SESSION Session = UserGetProcessSession(ppiCurrent->peProcess);

        BOOLEAN KeepRoot = Session && UserTestStationHook(L"LiberNTStationKeepRoot", Session->SessionId);

        if (Session && Session->LogonPid == PsGetProcessId(ppiCurrent->peProcess))
        {
            if (!KeepRoot && !UserTestStationHook(L"LiberNTStationSkipOwnerDetach", Session->SessionId))
                IntDetachInteractiveState(Session, TRUE, Release);
            Session->LogonPid = 0;
        }
        else if (Session && Session->CsrProcess == Process && !KeepRoot)
        {
            IntDetachInteractiveState(Session, TRUE, Release);
        }
    }

    /* Close the current window station */
    UserSetProcessWindowStation(NULL);

    if (gppiInputProvider == ppiCurrent) gppiInputProvider = NULL;
    if (gppiLastInput == ppiCurrent) gppiLastInput = NULL;

    if (ppiCurrent->hdeskStartup)
    {
        /* A process that created its startup desktop holds it protected from close, as CreateDesktop returned it */
        IntSetDesktopHandleProtection(ppiCurrent->hdeskStartup, FALSE);
        ZwClose(ppiCurrent->hdeskStartup);
        ppiCurrent->hdeskStartup = NULL;
    }

    /* Clean up the process icon cache */
    IntCleanupCurIconCache(ppiCurrent);

    IntUnmapProcessDesktopViews(ppiCurrent);

    return STATUS_SUCCESS;
}

NTSTATUS
InitProcessCallback(PEPROCESS Process, PUSER_INTERACTIVE_RELEASE Release)
{
    NTSTATUS Status;
    PPROCESSINFO ppiCurrent;
    PVOID KernelMapping = NULL, UserMapping = NULL;

    /* We might be called with an already allocated win32 process */
    ppiCurrent = PsGetProcessWin32Process(Process);
    if (ppiCurrent != NULL)
    {
        /* There is no more to do for us (this is a success code!) */
        return STATUS_ALREADY_WIN32;
    }
    // if (ppiCurrent->W32PF_flags & W32PF_PROCESSCONNECTED)
        // return STATUS_ALREADY_WIN32;

    /* Allocate a new Win32 process info */
    Status = AllocW32Process(Process, &ppiCurrent);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserProcess, "Failed to allocate ppi for PID:0x%lx\n",
               HandleToUlong(Process->UniqueProcessId));
        return Status;
    }

#if DBG
    DbgInitDebugChannels();
#if defined(KDBG)
    KdRosRegisterCliCallback(DbgGdiKdbgCliCallback);
#endif
#endif

    /* Map the global user heap into the process */
    Status = MapGlobalUserHeap(Process, &KernelMapping, &UserMapping);
    if (!NT_SUCCESS(Status))
    {
        TRACE_CH(UserProcess, "Failed to map the global heap! 0x%x\n", Status);
        goto error;
    }

    TRACE_CH(UserProcess, "InitProcessCallback -- We have KernelMapping 0x%p and UserMapping 0x%p with delta = 0x%x\n",
           KernelMapping, UserMapping, (ULONG_PTR)KernelMapping - (ULONG_PTR)UserMapping);

    /* Initialize USER process info */
    Status = UserProcessCreate(Process);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserProcess, "UserProcessCreate failed, Status 0x%08lx\n", Status);
        goto error;
    }

    /* Initialize GDI process info */
    Status = GdiProcessCreate(Process);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserProcess, "GdiProcessCreate failed, Status 0x%08lx\n", Status);
        goto error;
    }

    /* Add the process to the global list */
    ppiCurrent->ppiNext = gppiList;
    gppiList = ppiCurrent;

    /* If we belong to a job that restricts the UI, join it now. A process is
       normally assigned to its job while still suspended, i.e. before it ever
       calls into win32k, so the kernel could not hand us over back then. */
    Status = IntJobConnectProcess(ppiCurrent);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserProcess, "IntJobConnectProcess failed, Status 0x%08lx\n", Status);
        goto error;
    }

    WddmHandOverProcessCallout(&ppiCurrent->DxgProcess, TRUE);

    return STATUS_SUCCESS;

error:
    ERR_CH(UserProcess, "InitProcessCallback failed! Freeing ppi 0x%p for PID:0x%lx\n",
           ppiCurrent, HandleToUlong(Process->UniqueProcessId));
    ExitProcessCallback(Process, Release);
    return Status;
}

NTSTATUS
ExitProcessCallback(PEPROCESS Process, PUSER_INTERACTIVE_RELEASE Release)
{
    PPROCESSINFO ppiCurrent, *pppi;

    /* Get the Win32 Process */
    ppiCurrent = PsGetProcessWin32Process(Process);
    ASSERT(ppiCurrent);
    ASSERT(ppiCurrent->peProcess == Process);

    TRACE_CH(UserProcess, "Destroying ppi 0x%p\n", ppiCurrent);
    ppiCurrent->W32PF_flags |= W32PF_TERMINATED;

    if (ppiCurrent->W32PF_flags & W32PF_STARTGLASS)
        IntCalcStartCursorHide(ppiCurrent, 0);

    /* Leave the job we were restricted by, if any */
    IntJobDisconnectProcess(ppiCurrent);

    /* Remove it from the list */
    pppi = &gppiList;
    while (*pppi != NULL && *pppi != ppiCurrent)
    {
        pppi = &(*pppi)->ppiNext;
    }
    ASSERT(*pppi == ppiCurrent);
    *pppi = ppiCurrent->ppiNext;

    WddmHandOverProcessCallout(&ppiCurrent->DxgProcess, FALSE);

    /* Retire compositor ownership and channel mappings before GDI teardown. */
    IntCompositionCleanupProcess(Process);
    IntDCompositionCleanupProcess(ppiCurrent);

    /* Cleanup USER info, which still uses the GDI objects of its windows */
    UserProcessDestroy(Process, Release);

    /* Cleanup GDI info */
    GdiProcessDestroy(Process);

    /* The process is dying */
    PsSetProcessWin32Process(Process, NULL, ppiCurrent);
    ppiCurrent->peProcess = NULL;

    /* Finally, dereference */
    IntDereferenceProcessInfo(ppiCurrent);

    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
Win32kProcessCallback(PEPROCESS Process,
                      BOOLEAN Initialize)
{
    NTSTATUS Status;
    USER_INTERACTIVE_RELEASE Release = { NULL, NULL };

    /*
     * Use PsGetProcessPeb() instead of direct Process->Peb access.
     * The SDK's EPROCESS layout may differ from the ntoskrnl internal
     * layout on Win7+, making direct field access unreliable from
     * external modules like win32k.
     */
    if (!PsGetProcessPeb(Process))
    {
        DPRINT1("Win32kProcessCallback: Process %p (PID %p) has no PEB, "
                "skipping win32k initialization\n",
                Process, PsGetProcessId(Process));
        return STATUS_SUCCESS;
    }

    TRACE_CH(UserProcess, "Win32kProcessCallback -->\n");

    UserEnterExclusive();

    if (Initialize)
    {
        Status = InitProcessCallback(Process, &Release);
    }
    else
    {
        Status = ExitProcessCallback(Process, &Release);
    }

    UserLeave();
    UserReleaseInteractive(&Release);

    TRACE_CH(UserProcess, "<-- Win32kProcessCallback\n");

    return Status;
}



#define W32_THREAD_SIGNATURE 'atsU'

typedef struct _W32_THREAD_ALLOCATION
{
    W32_THREAD_LAYOUT Layout;
#if DBG
    ULONG Signature;
#endif
    DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) THREADINFO ThreadInfo;
} W32_THREAD_ALLOCATION, *PW32_THREAD_ALLOCATION;

C_ASSERT(FIELD_OFFSET(W32_THREAD_ALLOCATION, ThreadInfo) % MEMORY_ALLOCATION_ALIGNMENT == 0);
C_ASSERT(FIELD_OFFSET(W32_THREAD_ALLOCATION, ThreadInfo) % TYPE_ALIGNMENT(THREADINFO) == 0);

PW32_THREAD_LAYOUT
FASTCALL
IntThreadLayoutState(
    _In_ PTHREADINFO pti)
{
    PW32_THREAD_ALLOCATION Allocation = CONTAINING_RECORD(pti, W32_THREAD_ALLOCATION, ThreadInfo);

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pti->RefCount > 0);
#if DBG
    ASSERT(Allocation->Signature == W32_THREAD_SIGNATURE);
#endif
    return &Allocation->Layout;
}

NTSTATUS
AllocW32Thread(IN  PETHREAD Thread,
               OUT PTHREADINFO* W32Thread)
{
    PW32_THREAD_ALLOCATION Allocation;
    PTHREADINFO ptiCurrent;

    TRACE_CH(UserThread, "In AllocW32Thread(0x%p)\n", Thread);

    /* Check that we were not called with an already existing Win32 thread info */
    ptiCurrent = PsGetThreadWin32Thread(Thread);
    NT_ASSERT(ptiCurrent == NULL);

    /* Allocate a new Win32 thread info */
    Allocation = ExAllocatePoolWithTag(NonPagedPool,
                                       sizeof(*Allocation),
                                       USERTAG_THREADINFO);
    if (Allocation == NULL)
    {
        ERR_CH(UserThread, "Failed to allocate pti for TID:0x%lx\n",
               HandleToUlong(Thread->Cid.UniqueThread));
        return STATUS_NO_MEMORY;
    }

    RtlZeroMemory(Allocation, sizeof(*Allocation));
#if DBG
    Allocation->Signature = W32_THREAD_SIGNATURE;
#endif
    ptiCurrent = &Allocation->ThreadInfo;
    ASSERT(((ULONG_PTR)ptiCurrent % MEMORY_ALLOCATION_ALIGNMENT) == 0);

    TRACE_CH(UserThread, "Allocated pti 0x%p for TID:0x%lx\n",
             ptiCurrent, HandleToUlong(Thread->Cid.UniqueThread));

    PsSetThreadWin32Thread(Thread, ptiCurrent, NULL);
    ObReferenceObject(Thread);
    IntReferenceThreadInfo(ptiCurrent);

    *W32Thread = ptiCurrent;
    return STATUS_SUCCESS;
}

/*
 * Called from IntDereferenceThreadInfo
 */
VOID
UserDeleteW32Thread(PTHREADINFO pti)
{
   PPROCESSINFO ppi = pti->ppi;
   PW32_THREAD_ALLOCATION Allocation;

   TRACE_CH(UserThread, "UserDeleteW32Thread pti 0x%p\n",pti);

   /* Free the message queue */
   if (pti->MessageQueue)
   {
      MsqDestroyMessageQueue(pti);
   }

   MsqCleanupThreadMsgs(pti);

   ObDereferenceObject(pti->pEThread);

   Allocation = CONTAINING_RECORD(pti, W32_THREAD_ALLOCATION, ThreadInfo);
#if DBG
   ASSERT(Allocation->Signature == W32_THREAD_SIGNATURE);
   Allocation->Signature = 0;
#endif
   ExFreePoolWithTag(Allocation, USERTAG_THREADINFO);

   IntDereferenceProcessInfo(ppi);

   {
      // Find another queue for mouse cursor.
      MSG msg;
      msg.message = WM_MOUSEMOVE;
      msg.wParam = UserGetMouseButtonsState();
      msg.lParam = MAKELPARAM(gpsi->ptCursor.x, gpsi->ptCursor.y);
      msg.pt = gpsi->ptCursor;
      co_MsqInsertMouseMessage(&msg, 0, 0, TRUE);
   }
}

NTSTATUS
UserThreadCreate(PETHREAD Thread)
{
    return STATUS_SUCCESS;
}

NTSTATUS
UserThreadDestroy(PETHREAD Thread)
{
    return STATUS_SUCCESS;
}

VOID
UserSyncWow64ClientInfo(PTHREADINFO pti)
{
#ifdef _WIN64
    PTEB Teb;
    PTEB32 Teb32;
    PCLIENTINFO Source;
    PCLIENTINFO32 Destination;
    LONG WowTebOffset;

    if (!PsGetCurrentProcessWow64Process()) return;

    Teb = NtCurrentTeb();
    if (!Teb) return;

    _SEH2_TRY
    {
        ProbeForRead(&Teb->WowTebOffset, sizeof(Teb->WowTebOffset), sizeof(LONG));
        WowTebOffset = *(volatile LONG *)&Teb->WowTebOffset;
        if (WowTebOffset <= 0) _SEH2_LEAVE;

        Source = pti->pClientInfo;
        Teb32 = (PTEB32)((PUCHAR)Teb + WowTebOffset);
        ProbeForWrite(Teb32, sizeof(*Teb32), sizeof(ULONG));
        Destination = (PCLIENTINFO32)Teb32->Win32ClientInfo;

        Teb32->Win32ThreadInfo = PtrToUlong(pti);
        Destination->dwExpWinVer = Source->dwExpWinVer;
        Destination->dwCompatFlags = Source->dwCompatFlags;
        Destination->dwCompatFlags2 = Source->dwCompatFlags2;
        Destination->dwTIFlags = Source->dwTIFlags;
        Destination->pDeskInfo = PtrToUlong(Source->pDeskInfo);
        Destination->ulClientDelta = (ULONG)Source->ulClientDelta;
        Destination->phkCurrent = PtrToUlong(Source->phkCurrent);
        Destination->fsHooks = Source->fsHooks;
        Destination->CallbackWnd.hWnd = PtrToUlong(Source->CallbackWnd.hWnd);
        Destination->CallbackWnd.pWnd = PtrToUlong(Source->CallbackWnd.pWnd);
        Destination->CallbackWnd.pActCtx = PtrToUlong(Source->CallbackWnd.pActCtx);
        Destination->dwHookCurrent = Source->dwHookCurrent;
        Destination->cInDDEMLCallback = Source->cInDDEMLCallback;
        Destination->pClientThreadInfo = PtrToUlong(Source->pClientThreadInfo);
        Destination->dwKeyCache = Source->dwKeyCache;
        RtlCopyMemory(Destination->afKeyState, Source->afKeyState, sizeof(Destination->afKeyState));
        Destination->dwAsyncKeyCache = Source->dwAsyncKeyCache;
        RtlCopyMemory(Destination->afAsyncKeyState, Source->afAsyncKeyState, sizeof(Destination->afAsyncKeyState));
        RtlCopyMemory(Destination->afAsyncKeyStateRecentDow, Source->afAsyncKeyStateRecentDow, sizeof(Destination->afAsyncKeyStateRecentDow));
        Destination->hKL = PtrToUlong(Source->hKL);
        Destination->CodePage = Source->CodePage;
        RtlCopyMemory(Destination->achDbcsCF, Source->achDbcsCF, sizeof(Destination->achDbcsCF));
        Destination->ppi = PtrToUlong(Source->ppi);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
#else
    UNREFERENCED_PARAMETER(pti);
#endif
}

static
BOOL
IntIsGuiImage(
    _In_ PEPROCESS Process)
{
    PIMAGE_NT_HEADERS pNtHeaders;
    BOOL bGui = FALSE;

    if (!Process->Peb || !Process->SectionBaseAddress)
        return FALSE;

    _SEH2_TRY
    {
        pNtHeaders = RtlImageNtHeader(Process->SectionBaseAddress);
        if (pNtHeaders)
            bGui = (pNtHeaders->OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        bGui = FALSE;
    }
    _SEH2_END;

    return bGui;
}

NTSTATUS NTAPI
InitThreadCallback(PETHREAD Thread)
{
    PEPROCESS Process;
    PCLIENTINFO pci;
    PTHREADINFO ptiCurrent;
    int i;
    NTSTATUS Status = STATUS_SUCCESS;
    PTEB pTeb;
    PPEB Peb;
    PRTL_USER_PROCESS_PARAMETERS ProcessParams = NULL;
    struct
    {
        ULONG WindowFlags;
        ULONG ShowWindowFlags;
        ULONG StartingX;
        ULONG StartingY;
        ULONG CountX;
        ULONG CountY;
        HANDLE StandardInput;
        HANDLE StandardOutput;
        USHORT DesktopInfoLength;
    } Startup;
    PKL pDefKL;
    BOOLEAN bFirstThread;

    Process = (PEPROCESS)PsGetThreadProcess(Thread);

    pTeb = NtCurrentTeb();
    ASSERT(pTeb);

    RtlZeroMemory(&Startup, sizeof(Startup));
    Peb = PsGetProcessPeb(Process);
    if (Peb)
    {
        _SEH2_TRY
        {
            ProbeForRead(&Peb->ProcessParameters, sizeof(Peb->ProcessParameters), sizeof(PVOID));
            ProcessParams = *(PRTL_USER_PROCESS_PARAMETERS volatile *)&Peb->ProcessParameters;
            if (ProcessParams)
            {
                ProbeForRead(ProcessParams, sizeof(*ProcessParams), sizeof(ULONG));
                Startup.WindowFlags = ProcessParams->WindowFlags;
                Startup.ShowWindowFlags = ProcessParams->ShowWindowFlags;
                Startup.StartingX = ProcessParams->StartingX;
                Startup.StartingY = ProcessParams->StartingY;
                Startup.CountX = ProcessParams->CountX;
                Startup.CountY = ProcessParams->CountY;
                Startup.StandardInput = ProcessParams->StandardInput;
                Startup.StandardOutput = ProcessParams->StandardOutput;
                Startup.DesktopInfoLength = ProcessParams->DesktopInfo.Length;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ProcessParams = NULL;
            RtlZeroMemory(&Startup, sizeof(Startup));
        }
        _SEH2_END;
    }

    /* Allocate a new Win32 thread info */
    Status = AllocW32Thread(Thread, &ptiCurrent);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserThread, "Failed to allocate pti for TID:0x%lx\n",
               HandleToUlong(Thread->Cid.UniqueThread));
        return Status;
    }

    /* Initialize the THREADINFO */
    ptiCurrent->pEThread = Thread;
    ptiCurrent->ppi = PsGetProcessWin32Process(Process);
    IntReferenceProcessInfo(ptiCurrent->ppi);
    pTeb->Win32ThreadInfo = ptiCurrent;
    ptiCurrent->pClientInfo = (PCLIENTINFO)pTeb->Win32ClientInfo;
    ptiCurrent->pcti = &ptiCurrent->cti;
    bFirstThread = !(ptiCurrent->ppi->W32PF_flags & W32PF_THREADCONNECTED);

    /* Mark the process as having threads */
    ptiCurrent->ppi->W32PF_flags |= W32PF_THREADCONNECTED;

    InitializeListHead(&ptiCurrent->WindowListHead);
    InitializeListHead(&ptiCurrent->W32CallbackListHead);
    InitializeListHead(&ptiCurrent->PostedMessagesListHead);
    InitializeListHead(&ptiCurrent->SentMessagesListHead);
    InitializeListHead(&ptiCurrent->PtiLink);
    for (i = 0; i < NB_HOOKS; i++)
    {
        InitializeListHead(&ptiCurrent->aphkStart[i]);
    }
    ptiCurrent->ptiSibling = ptiCurrent->ppi->ptiList;
    ptiCurrent->ppi->ptiList = ptiCurrent;
    ptiCurrent->ppi->cThreads++;

    ptiCurrent->hEventQueueClient = NULL;
    Status = ZwCreateEvent(&ptiCurrent->hEventQueueClient, EVENT_ALL_ACCESS,
                            NULL, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserThread, "Event creation failed, Status 0x%08x.\n", Status);
        goto error;
    }
    Status = ObReferenceObjectByHandle(ptiCurrent->hEventQueueClient, 0,
                                       *ExEventObjectType, UserMode,
                                       (PVOID*)&ptiCurrent->pEventQueueServer, NULL);
    if (!NT_SUCCESS(Status))
    {
        ERR_CH(UserThread, "Failed referencing the event object, Status 0x%08x.\n", Status);
        ObCloseHandle(ptiCurrent->hEventQueueClient, UserMode);
        ptiCurrent->hEventQueueClient = NULL;
        goto error;
    }

    ptiCurrent->pcti->timeLastRead = EngGetTickCount32();

    ptiCurrent->MessageQueue = MsqCreateMessageQueue(ptiCurrent);
    if (ptiCurrent->MessageQueue == NULL)
    {
        ERR_CH(UserThread, "Failed to allocate message loop\n");
        Status = STATUS_NO_MEMORY;
        goto error;
    }

    pDefKL = W32kGetDefaultKeyLayout();
    UserAssignmentLock((PVOID*)&(ptiCurrent->KeyboardLayout), pDefKL);

    ptiCurrent->TIF_flags &= ~TIF_INCLEANUP;

    // FIXME: Flag SYSTEM threads with... TIF_SYSTEMTHREAD !!

    /* CSRSS threads have some special features */
    {
        PUSER_SESSION Session = UserGetProcessSession(Process);

        if (!Session || !Session->CsrProcess || Session->CsrProcess == Process)
            ptiCurrent->TIF_flags = TIF_CSRSSTHREAD | TIF_DONTATTACHQUEUE;
    }

    /* A thread of a process that is in a job restricting the UI is restricted
       from the moment it appears, not from the next time the job is touched */
    if (ptiCurrent->ppi->W32PF_flags & W32PF_JOBRESTRICTED)
        ptiCurrent->TIF_flags |= TIF_JOBRESTRICTED;

    /* Initialize the CLIENTINFO */
    pci = (PCLIENTINFO)pTeb->Win32ClientInfo;
    RtlZeroMemory(pci, sizeof(*pci));
    pci->ppi = ptiCurrent->ppi;
    pci->fsHooks = ptiCurrent->fsHooks;
    pci->dwTIFlags = ptiCurrent->TIF_flags;
    if (pDefKL)
    {
        pci->hKL = pDefKL->hkl;
        pci->CodePage = pDefKL->CodePage;
    }

    /* Populate dwExpWinVer */
    if (Process->Peb)
        ptiCurrent->dwExpWinVer = RtlGetExpWinVer(Process->SectionBaseAddress);
    else
        ptiCurrent->dwExpWinVer = WINVER_WINNT4;
    pci->dwExpWinVer = ptiCurrent->dwExpWinVer;

    /* Need to pass the user Startup Information to the current process. */
    if ( ProcessParams )
    {
       if ( ptiCurrent->ppi->usi.cb == 0 )      // Not initialized yet.
       {
          if ( Startup.WindowFlags != 0 ) // Need window flags set.
          {
             ptiCurrent->ppi->usi.cb          = sizeof(USERSTARTUPINFO);
             ptiCurrent->ppi->usi.dwX         = Startup.StartingX;
             ptiCurrent->ppi->usi.dwY         = Startup.StartingY;
             ptiCurrent->ppi->usi.dwXSize     = Startup.CountX;
             ptiCurrent->ppi->usi.dwYSize     = Startup.CountY;
             ptiCurrent->ppi->usi.dwFlags     = Startup.WindowFlags;
             ptiCurrent->ppi->usi.wShowWindow = (WORD)Startup.ShowWindowFlags;
          }
       }

        if (bFirstThread)
        {
            if (!(Startup.WindowFlags & STARTF_FORCEOFFFEEDBACK) &&
                ((Startup.WindowFlags & STARTF_FORCEONFEEDBACK) ||
                 IntIsGuiImage(Process)))
            {
                IntCalcStartCursorHide(ptiCurrent->ppi, 5000);
            }

            /* Note: Only initialize once so it can be set back to 0 after being used */
            if (Startup.WindowFlags & STARTF_USEHOTKEY)
                ptiCurrent->ppi->dwHotkey = HandleToUlong(Startup.StandardInput);
            /* TODO:
            else if (ProcessParams->ShellInfo.Buffer)
                ..->dwHotkey = ParseShellInfo(ProcessParams->ShellInfo.Buffer, L"hotkey.");
            */

            if (Startup.WindowFlags & STARTF_SHELLPRIVATE)
            {
              /* We need to validate this handle because it can also be a HICON */
                HMONITOR hMonitor = (HMONITOR)Startup.StandardOutput;
                if (hMonitor && UserGetMonitorObject(hMonitor))
                    ptiCurrent->ppi->hMonitor = hMonitor;
            }
        }
    }

    /*
     * Assign a default window station and desktop to the process.
     * Do not try to open a desktop or window station before the very first
     * (interactive) window station has been created by Winlogon.
     */
    if (!(ptiCurrent->TIF_flags & (TIF_SYSTEMTHREAD | TIF_CSRSSTHREAD)) &&
        ptiCurrent->ppi->hdeskStartup == NULL &&
        UserGetInputWindowStation(Process) != NULL)
    {
        HWINSTA hWinSta = NULL;
        HDESK hDesk = NULL;
        UNICODE_STRING DesktopPath;
        PDESKTOP pdesk;

        /*
         * Inherit the thread desktop and process window station (if not yet inherited)
         * from the process startup info structure. See documentation of CreateProcess().
         */
        Status = STATUS_UNSUCCESSFUL;
        if (ProcessParams && Startup.DesktopInfoLength > 0)
        {
            Status = IntSafeCopyUnicodeStringTerminateNULL(&DesktopPath, &ProcessParams->DesktopInfo);
        }
        if (!NT_SUCCESS(Status))
        {
            RtlInitUnicodeString(&DesktopPath, NULL);
        }

        Status = IntResolveDesktop(Process,
                                   &DesktopPath,
                                   !!(Startup.WindowFlags & STARTF_INHERITDESKTOP),
                                   &hWinSta,
                                   &hDesk);

        if (DesktopPath.Buffer)
            ExFreePoolWithTag(DesktopPath.Buffer, TAG_STRING);

        if (!NT_SUCCESS(Status))
        {
            ERR_CH(UserThread, "Failed to assign default desktop and winsta to process\n");
            goto error;
        }

        if (!UserSetProcessWindowStation(hWinSta))
        {
            Status = STATUS_UNSUCCESSFUL;
            ERR_CH(UserThread, "Failed to set initial process winsta\n");
            goto error;
        }

        /* Validate the new desktop */
        Status = IntValidateDesktopHandle(hDesk, UserMode, 0, &pdesk);
        if (!NT_SUCCESS(Status))
        {
            ERR_CH(UserThread, "Failed to validate initial desktop handle\n");
            goto error;
        }
        Status = IntAdmitAssociation(pdesk, ptiCurrent->ppi->peProcess);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(pdesk);
            ERR_CH(UserThread, "The initial desktop does not belong to the process's session\n");
            goto error;
        }

        /* Store the parsed desktop as the initial desktop */
        ASSERT(ptiCurrent->ppi->hdeskStartup == NULL);
        ASSERT(!UserIsLogonProcess(PsGetProcessId(Process)));
        ptiCurrent->ppi->hdeskStartup = hDesk;
        ptiCurrent->ppi->rpdeskStartup = pdesk;
    }

    if (ptiCurrent->ppi->hdeskStartup != NULL)
    {
        if (!IntSetThreadDesktop(ptiCurrent->ppi->hdeskStartup, FALSE))
        {
            ERR_CH(UserThread, "Failed to set thread desktop\n");
            Status = STATUS_UNSUCCESSFUL;
            goto error;
        }
    }

    /* Mark the thread as fully initialized */
    ptiCurrent->TIF_flags |= TIF_GUITHREADINITIALIZED;

    if (!(ptiCurrent->ppi->W32PF_flags & (W32PF_ALLOWFOREGROUNDACTIVATE | W32PF_APPSTARTING)) &&
         (gptiForeground && gptiForeground->ppi == ptiCurrent->ppi ))
    {
        ptiCurrent->TIF_flags |= TIF_ALLOWFOREGROUNDACTIVATE;
    }
    ptiCurrent->pClientInfo->dwTIFlags = ptiCurrent->TIF_flags;
    UserSyncWow64ClientInfo(ptiCurrent);

    /* Create the default input context */
    if (IS_IMM_MODE())
    {
        (VOID)UserCreateInputContext(0);
    }

    /* Last things to do only if we are not a SYSTEM or CSRSS thread */
    if (!(ptiCurrent->TIF_flags & (TIF_SYSTEMTHREAD | TIF_CSRSSTHREAD)))
    {
        /* Callback to User32 Client Thread Setup */
        TRACE_CH(UserThread, "Call co_IntClientThreadSetup...\n");
        Status = co_IntClientThreadSetup();
        if (!NT_SUCCESS(Status))
        {
            WARN_CH(UserThread, "ClientThreadSetup failed with Status 0x%08lx\n", Status);
            goto error;
        }
        TRACE_CH(UserThread, "co_IntClientThreadSetup succeeded!\n");
    }
    else
    {
        TRACE_CH(UserThread, "co_IntClientThreadSetup cannot be called...\n");
    }

    TRACE_CH(UserThread, "UserCreateW32Thread pti 0x%p\n", ptiCurrent);
    return STATUS_SUCCESS;

error:
    WARN_CH(UserThread, "InitThreadCallback failed! Freeing pti 0x%p for TID:0x%lx\n",
           ptiCurrent, HandleToUlong(Thread->Cid.UniqueThread));
    ExitThreadCallback(Thread);
    return Status;
}

VOID
UserDisplayNotifyShutdown(PPROCESSINFO ppiCurrent);

NTSTATUS
NTAPI
ExitThreadCallback(PETHREAD Thread)
{
    PTHREADINFO *ppti;
    PPROCESSINFO ppiCurrent;
    PEPROCESS Process;
    PTHREADINFO ptiCurrent;
    PWINDOWLIST pwl, pwlNext;
    PLIST_ENTRY Entry;
    PUSER_SENT_MESSAGE Message;

    Process = (PEPROCESS)PsGetThreadProcess(Thread);

    /* Get the Win32 Thread */
    ptiCurrent = PsGetThreadWin32Thread(Thread);
    ASSERT(ptiCurrent);

    TRACE_CH(UserThread, "Destroying pti 0x%p eThread 0x%p\n", ptiCurrent, Thread);

    {
        PUSER_SESSION Session = UserGetCurrentSession();

        ASSERT(UserIsEnteredExclusive());
        if (Session && Session->DesktopThread == ptiCurrent)
            co_UserEndDesktopThread(ptiCurrent);
    }

    if (ptiRawInput == ptiCurrent)
    {
        ASSERT(UserIsEnteredExclusive());
        ASSERT(ptiCurrent->TIF_flags & TIF_SYSTEMTHREAD);
        ptiRawInput = NULL;
    }
    ptiCurrent->TIF_flags |= TIF_INCLEANUP;
    ptiCurrent->pClientInfo->dwTIFlags = ptiCurrent->TIF_flags;
    if (ptiCurrent == ptiRawInput)
        ptiRawInput = NULL;
    IntCompositionEndThreadPaints(ptiCurrent);

    ppiCurrent = ptiCurrent->ppi;
    ASSERT(ppiCurrent);

    IsRemoveAttachThread(ptiCurrent);

    co_UserEndDesktopThread(ptiCurrent);

    if (gpwlList)
    {
        for (pwl = gpwlList; pwl; pwl = pwlNext)
        {
            pwlNext = pwl->pNextList;
            if (pwl->pti == ptiCurrent)
                IntFreeHwndList(pwl);
        }
    }

    ptiCurrent->TIF_flags |= TIF_DONTATTACHQUEUE;
    ptiCurrent->pClientInfo->dwTIFlags = ptiCurrent->TIF_flags;

    if (UserGetProcessWindowStation())
        UserCloseClipboard();

    /* Decrement thread count and check if its 0 */
    ppiCurrent->cThreads--;

    if (ptiCurrent->TIF_flags & TIF_GUITHREADINITIALIZED)
    {
        /* Do now some process cleanup that requires a valid win32 thread */
        if (ptiCurrent->ppi->cThreads == 0)
        {
            /* Check if we have registered the user api hook */
            if (ptiCurrent->ppi == ppiUahServer)
            {
                /* Unregister the api hook */
                UserUnregisterUserApiHook();
            }

            /* Notify logon application to restart shell if needed */
            if (ptiCurrent->pDeskInfo)
            {
                if (ptiCurrent->pDeskInfo->ppiShellProcess == ppiCurrent)
                {
                    DWORD ExitCode = PsGetProcessExitStatus(Process);

                   TRACE_CH(UserProcess, "Shell process is exiting (%lu)\n", ExitCode);

                    UserPostMessageToSas(WM_LOGONNOTIFY,
                                         LN_SHELL_EXITED,
                                         ExitCode);

                    ptiCurrent->pDeskInfo->ppiShellProcess = NULL;
                }
            }
        }

        DceFreeThreadDCE(ptiCurrent);
        DestroyTimersForThread(ptiCurrent);
        KeSetEvent(ptiCurrent->pEventQueueServer, IO_NO_INCREMENT, FALSE);
        UnregisterThreadHotKeys(ptiCurrent);
        RawInputCleanupThread(ptiCurrent);

#if DBG
        UserTestPauseDesktopThreadExit(ptiCurrent);
#endif
        if (!UserDestroyObjectsForOwner(gHandleTable, ptiCurrent))
        {
            co_UserFinishDesktopThreadCleanup(ptiCurrent);
            UserDrainHolds(ptiCurrent, FALSE);
            DPRINT1("Failed to delete objects belonging to thread %p. This is VERY BAD!.\n", ptiCurrent);
            ASSERT(FALSE);
            return STATUS_UNSUCCESSFUL;
        }
        co_UserFinishDesktopThreadCleanup(ptiCurrent);
        UserAssignmentUnlock((PVOID*)&ptiCurrent->spDefaultImc);

        if (ppiCurrent && ppiCurrent->ptiList == ptiCurrent && !ptiCurrent->ptiSibling &&
            ppiCurrent->W32PF_flags & W32PF_CLASSESREGISTERED)
        {
            TRACE_CH(UserThread, "DestroyProcessClasses\n");
            /* no process windows should exist at this point, or the function will assert! */
            DestroyProcessClasses(ppiCurrent);
            ppiCurrent->W32PF_flags &= ~W32PF_CLASSESREGISTERED;
        }

        IntBlockInput(ptiCurrent, FALSE);
        IntCleanupThreadCallbacks(ptiCurrent);

        /* cleanup user object references stack */
        UserDrainHolds(ptiCurrent, TRUE);
    }

    for (Entry = usmList.Flink; Entry != &usmList; Entry = Entry->Flink)
    {
        Message = CONTAINING_RECORD(Entry, USER_SENT_MESSAGE, ListEntry);
        if (Message->ptiSender == ptiCurrent)
            Message->flags |= SMF_SENDERDIED;
    }

    if (ptiCurrent->cEnterCount)
    {
       KeSetKernelStackSwapEnable(TRUE);
       ptiCurrent->cEnterCount = 0;
    }

    MsqCleanupThreadCallbacks(ptiCurrent);

    /* Find the THREADINFO in the PROCESSINFO's list */
    ppti = &ppiCurrent->ptiList;
    while (*ppti != NULL && *ppti != ptiCurrent)
    {
        ppti = &((*ppti)->ptiSibling);
    }

    /* we must have found it */
    ASSERT(*ppti == ptiCurrent);

    /* Remove it from the list */
    *ppti = ptiCurrent->ptiSibling;

    if (!UserAssignmentUnlock((PVOID*)&(ptiCurrent->KeyboardLayout)))
        ptiCurrent->pClientInfo->hKL = NULL;

    if (gptiForeground == ptiCurrent)
    {
//       IntNotifyWinEvent(EVENT_OBJECT_FOCUS, NULL, OBJID_CLIENT, CHILDID_SELF, 0);
//       IntNotifyWinEvent(EVENT_SYSTEM_FOREGROUND, NULL, OBJID_WINDOW, CHILDID_SELF, 0);

       IntSetForegroundThread(NULL);
    }

    /* Restore display mode when we are the last thread, and we changed the display mode */
    if (ppiCurrent->cThreads == 0)
        UserDisplayNotifyShutdown(ppiCurrent);


    // Fixes CORE-6384 & CORE-7030.
/*    if (ptiLastInput == ptiCurrent)
    {
       if (!ppiCurrent->ptiList)
          ptiLastInput = gptiForeground;
       else
          ptiLastInput = ppiCurrent->ptiList;
       ERR_CH(UserThread, "DTI: ptiLastInput is Cleared!!\n");
    }
*/
    TRACE_CH(UserThread, "Freeing pti 0x%p\n", ptiCurrent);

    IntSetThreadDesktop(NULL, TRUE);

    if (ptiCurrent->hEventQueueClient != NULL)
    {
       ObCloseHandle(ptiCurrent->hEventQueueClient, UserMode);
       ObDereferenceObject(ptiCurrent->pEventQueueServer);
    }
    ptiCurrent->hEventQueueClient = NULL;

    ASSERT(ptiCurrent->cRefObjectCo == 0);

    /* The thread is dying */
    PsSetThreadWin32Thread(Thread /*ptiCurrent->pEThread*/, NULL, ptiCurrent);

    /* Dereference the THREADINFO */
    IntDereferenceThreadInfo(ptiCurrent);

    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
Win32kThreadCallback(PETHREAD Thread,
                     PSW32THREADCALLOUTTYPE Type)
{
    NTSTATUS Status;

    ASSERT(NtCurrentTeb());

#if DBG
    if (Type == PsW32ThreadCalloutInitialize)
        UserTestStationEntryPause(PsGetThreadProcess(Thread));
#endif
    UserEnterExclusive();

    if (Type == PsW32ThreadCalloutInitialize)
    {
        ASSERT(PsGetThreadWin32Thread(Thread) == NULL);
        Status = UserWaitForInteractiveStartup(PsGetThreadProcess(Thread));
        if (NT_SUCCESS(Status))
            Status = InitThreadCallback(Thread);
        ASSERT(NT_SUCCESS(Status) || PsGetThreadWin32Thread(Thread) == NULL);
    }
    else // if (Type == PsW32ThreadCalloutExit)
    {
        ASSERT(PsGetThreadWin32Thread(Thread) != NULL);
        Status = ExitThreadCallback(Thread);
    }

    UserLeave();

    return Status;
}

_Function_class_(DRIVER_UNLOAD)
VOID NTAPI
DriverUnload(IN PDRIVER_OBJECT DriverObject)
{
    // TODO: Do more cleanup!
#if DBG
    PVOID Survivor = InterlockedExchangePointer(&gDbgRetireSurvivor, NULL);
#endif

    for (;;)
    {
        USER_INTERACTIVE_RELEASE Release = { NULL, NULL };
        BOOLEAN Detached;

        UserEnterExclusive();
        Detached = UserDetachNextInteractive(&Release);
        UserLeave();
        if (!Detached)
            break;
        UserReleaseInteractive(&Release);
    }

    UserEnterExclusive();
    UserBeginSessionsEnd();
    IntReleaseSessionCursors();
    IntReleaseInputDesktop();
    DceEmptyCache();
    UserLeave();

    {
        static const EX_WIN32_RETIRE_CUTOFF Cutoff =
        {
            { NULL, IntRetireStationResources, IntRetireDesktopResources }
        };
#if DBG
        static const EX_WIN32_RETIRE_CUTOFF FaultCutoff = { { NULL, NULL, NULL } };
        NTSTATUS Status = ExCompleteWin32Retirement(
            UserTestStationHook(L"LiberNTWin32RetireFailCutoff", PsGetCurrentProcessSessionId()) ? &FaultCutoff : &Cutoff);
#else
        NTSTATUS Status = ExCompleteWin32Retirement(&Cutoff);
#endif

        if (!NT_SUCCESS(Status) && Status != STATUS_NOT_SUPPORTED && Status != STATUS_NOT_FOUND)
        {
            /* Objects still hold session resources: tearing USER and GDI down under them would free what they use */
            DPRINT1("Session retirement did not complete (0x%08lx); keeping the window manager's state\n", Status);
            return;
        }
    }
#if DBG
    if (Survivor != NULL)
        ObDereferenceObject(Survivor);
#endif

    GDIOBJ_vDeleteSessionObjects(GDIObjType_DC_TYPE);
    if (gpmdev != NULL)
    {
        MDEVOBJ_vDestroy(gpmdev);
        gpmdev = NULL;
    }
    if (gppdevDetached != NULL)
    {
        PDEVOBJ_vRelease(gppdevDetached);
        gppdevDetached = NULL;
    }
    EngpReleaseAllGraphicsDevices();
    GDIOBJ_vDeleteSessionObjects(GDIObjType_DEF_TYPE);
    FreeDcImpl();
    FreePaletteImpl();
    FreeFontSupport();
    IntCompositionUnload();
    UserReleaseSessions();
    IntWin32PowerManagementCleanup();
    MsqFreeImpl();
    GDIOBJ_vFreeHandleTable();
    FreeLDEVImpl();
    FreePDEVImpl();
    FreeDeviceImpl();
    WddmBridgeCleanup();
    FreeSafeSemaphoreImpl();
    FreeInputImpl();
    FreeTimerImpl();
    FreeSessionImpl();
    gpsi = NULL;
    UserDestroyGlobalHeap();
#if DBG
    UserTestSignalGlobal(L"LiberNTWin32kUnloaded");
    UserTestStationSignal(L"LiberNTWin32kUnloaded", PsGetCurrentProcessSessionId(), TRUE);
#endif
}

// Return on failure
#define NT_ROF(x) \
{ \
    Status = (x); \
    if (!NT_SUCCESS(Status)) \
    { \
        DPRINT1("Failed '%s' (0x%lx)\n", #x, Status); \
        return Status; \
    } \
}

// Lock & return on failure
#define USERLOCK_AND_ROF(x)         \
{                                   \
    UserEnterExclusive();           \
    Status = (x);                   \
    UserLeave();                    \
    if (!NT_SUCCESS(Status))        \
    { \
        DPRINT1("Failed '%s' (0x%lx)\n", #x, Status); \
        return Status; \
    } \
}



/*
 * This definition doesn't work
 */
CODE_SEG("INIT")
NTSTATUS
APIENTRY
DriverEntry(
    IN PDRIVER_OBJECT  DriverObject,
    IN PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;
    BOOLEAN Result;
    WIN32_CALLOUTS_FPNS CalloutData = {0};
    PVOID GlobalUserHeapBase = NULL;

    /*
     * Register user mode call interface
     * (system service table index = 1)
     */
    Result = KeAddSystemServiceTable(Win32kSSDT,
                                     NULL,
                                     Win32kNumberOfSysCalls,
                                     Win32kSSPT,
                                     1);
    if (Result == FALSE)
    {
        DPRINT1("Adding system services failed!\n");
        return STATUS_UNSUCCESSFUL;
    }

    hModuleWin = MmPageEntireDriver(DriverEntry);
    DPRINT("Win32k hInstance 0x%p!\n", hModuleWin);

    DriverObject->DriverUnload = DriverUnload;

    /* Register Object Manager Callbacks */
    CalloutData.ProcessCallout = Win32kProcessCallback;
    CalloutData.ThreadCallout = Win32kThreadCallback;
    CalloutData.GlobalAtomTableCallout = Win32kGlobalAtomTableCallout;
    CalloutData.PowerEventCallout = IntHandlePowerEvent;
    CalloutData.PowerStateCallout = IntHandlePowerState;
    CalloutData.JobCallout = Win32kJobCallout;
    CalloutData.BatchFlushRoutine = NtGdiFlushUserBatch;
    CalloutData.DesktopOpenProcedure = IntDesktopObjectOpen;
    CalloutData.DesktopOkToCloseProcedure = IntDesktopOkToClose;
    CalloutData.DesktopCloseProcedure = IntDesktopObjectClose;
    CalloutData.DesktopDeleteProcedure = IntDesktopObjectDelete;
    CalloutData.WindowStationOkToCloseProcedure = IntWinStaOkToClose;
    CalloutData.WindowStationDeleteProcedure = IntWinStaObjectDelete;
    CalloutData.WindowStationParseProcedure = IntWinStaObjectParse;
    CalloutData.WindowStationOpenProcedure = IntWinStaObjectOpen;

    /* Register our per-process and per-thread structures. */
    PsEstablishWin32Callouts(&CalloutData);

    /* Register service hook callbacks */
#if DBG && defined(KDBG)
    KdSystemDebugControl('CsoR', DbgPreServiceHook, ID_Win32PreServiceHook, 0, 0, 0, 0);
    KdSystemDebugControl('CsoR', DbgPostServiceHook, ID_Win32PostServiceHook, 0, 0, 0, 0);
#endif

    /* Create the global USER heap */
    GlobalUserHeap = UserCreateHeap(&GlobalUserHeapSection,
                                    &GlobalUserHeapBase,
                                    1 * 1024 * 1024); /* FIXME: 1 MB for now... */
    if (GlobalUserHeap == NULL)
    {
        DPRINT1("Failed to initialize the global heap!\n");
        return STATUS_UNSUCCESSFUL;
    }

    /* Init the global user lock */
    UserInitCrit();
    UserInitDomainLocks();

    /* Lock while we use the heap (UserHeapAlloc asserts on this) */
    UserEnterExclusive();

    /* Allocate global server info structure */
    gpsi = UserHeapAlloc(sizeof(*gpsi));
    UserLeave();
    if (!gpsi)
    {
        DPRINT1("Failed allocate server info structure!\n");
        return STATUS_UNSUCCESSFUL;
    }

    RtlZeroMemory(gpsi, sizeof(*gpsi));
    DPRINT("Global Server Data -> %p\n", gpsi);

    NT_ROF(InitGdiHandleTable());
    NT_ROF(InitPaletteImpl());

    /* Create stock objects, ie. precreated objects commonly
       used by win32 applications */
    CreateStockObjects();
    CreateSysColorObjects();

    NT_ROF(InitBrushImpl());
    NT_ROF(InitSafeSemaphoreImpl());
    NT_ROF(InitPDEVImpl());
    NT_ROF(InitLDEVImpl());
    NT_ROF(InitDeviceImpl(DriverObject));
    NT_ROF(InitDcImpl());
    USERLOCK_AND_ROF(InitUserImpl());
    NT_ROF(InitWindowStationImpl());
    NT_ROF(InitDesktopImpl());
    NT_ROF(InitInputImpl(DriverObject));
    NT_ROF(InitHidInputImpl(DriverObject));
    NT_ROF(InitTouchInputImpl(DriverObject));
    NT_ROF(InitKeyboardImpl());
    NT_ROF(MsqInitializeImpl());
    NT_ROF(InitTimerImpl());
    NT_ROF(InitDCEImpl());

    return STATUS_SUCCESS;
}

/* EOF */
