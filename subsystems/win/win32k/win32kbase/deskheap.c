/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Desktop heaps: kernel-written memory the processes on a desktop read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <pseh/pseh2.h>

#define W32K_TAG_DESKTOP_VIEW 'vK3W'

typedef struct _W32K_DESKTOP_ID_SESSION
{
    RTL_BITMAP W32kDesktopIds;
    ULONG W32kDesktopIdBits[W32K_MAX_DESKTOPS / 32];
} W32K_DESKTOP_ID_SESSION;

W32K_DEFINE_SESSION_PART(W32kDesktopIdSession, W32K_DESKTOP_ID_SESSION, NULL);

#define W32kDesktopIdSessionOf() W32K_BASE_SESSION(W32kDesktopIdSession, W32K_DESKTOP_ID_SESSION)
#define W32kDesktopIds (W32kDesktopIdSessionOf()->W32kDesktopIds)
#define W32kDesktopIdBits (W32kDesktopIdSessionOf()->W32kDesktopIdBits)

NTSTATUS
W32kInitializeDesktopHeaps(VOID)
{
    PAGED_CODE();

    RtlInitializeBitMap(&W32kDesktopIds, W32kDesktopIdBits, W32K_MAX_DESKTOPS);
    RtlClearAllBits(&W32kDesktopIds);
    RtlSetBits(&W32kDesktopIds, 0, 1);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
W32kCommitDesktopHeap(
    _In_ PVOID Base,
    _Inout_ PVOID *CommitAddress,
    _Inout_ PSIZE_T CommitSize)
{
    UNREFERENCED_PARAMETER(Base);
    UNREFERENCED_PARAMETER(CommitAddress);
    UNREFERENCED_PARAMETER(CommitSize);

    ASSERT(FALSE);
    return STATUS_NO_MEMORY;
}

NTSTATUS
W32kCreateDesktopHeap(
    _Inout_ PW32K_DESKTOP Desktop)
{
    RTL_HEAP_PARAMETERS Parameters;
    LARGE_INTEGER SectionSize;
    SIZE_T ViewSize = 0;
    ULONG Id;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Desktop->HeapSection == NULL);
    ASSERT(Desktop->DesktopId == 0);
    ASSERT(Desktop->HeapSize != 0);

    W32kEnterUserExclusive();
    Id = RtlFindClearBitsAndSet(&W32kDesktopIds, 1, 1);
    W32kLeaveUser();
    if (Id == MAXULONG)
        return STATUS_NO_MEMORY;
    ASSERT(Id != 0);
    ASSERT(Id < W32K_MAX_DESKTOPS);

    SectionSize.QuadPart = ROUND_TO_PAGES(Desktop->HeapSize);
    Status = MmCreateSection(&Desktop->HeapSection, SECTION_ALL_ACCESS, NULL, &SectionSize, PAGE_READWRITE,
                             SEC_COMMIT, NULL, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = MmMapViewInSessionSpace(Desktop->HeapSection, &Desktop->HeapBase, &ViewSize);
        if (!NT_SUCCESS(Status))
            Desktop->HeapBase = NULL;
    }

    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Length = sizeof(Parameters);
        Parameters.InitialCommit = ViewSize;
        Parameters.InitialReserve = ViewSize;
        Parameters.CommitRoutine = W32kCommitDesktopHeap;
        Desktop->Heap = RtlCreateHeap(HEAP_NO_SERIALIZE, Desktop->HeapBase, ViewSize, ViewSize, NULL, &Parameters);
        if (Desktop->Heap == NULL)
            Status = STATUS_NO_MEMORY;
    }

    if (!NT_SUCCESS(Status))
    {
        if (Desktop->HeapBase != NULL)
            MmUnmapViewInSessionSpace(Desktop->HeapBase);
        if (Desktop->HeapSection != NULL)
            ObDereferenceObject(Desktop->HeapSection);
        Desktop->HeapBase = NULL;
        Desktop->HeapSection = NULL;
        W32kEnterUserExclusive();
        RtlClearBits(&W32kDesktopIds, Id, 1);
        W32kLeaveUser();
        return Status;
    }

    ASSERT(Desktop->Heap == Desktop->HeapBase);
    Desktop->HeapSize = (ULONG)ViewSize;
    Desktop->DesktopId = Id;
    Desktop->Info = RtlAllocateHeap(Desktop->Heap, HEAP_ZERO_MEMORY, sizeof(W32K_DESKTOP_INFO));
    if (Desktop->Info == NULL)
    {
        W32kDestroyDesktopHeap(Desktop);
        return STATUS_NO_MEMORY;
    }
    return STATUS_SUCCESS;
}

VOID
W32kDestroyDesktopHeap(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PAGED_CODE();

    if (Desktop->HeapSection == NULL)
        return;

    ASSERT(Desktop->DesktopId != 0);
    Desktop->Info = NULL;
    RtlDestroyHeap(Desktop->Heap);
    MmUnmapViewInSessionSpace(Desktop->HeapBase);
    ObDereferenceObject(Desktop->HeapSection);
    Desktop->Heap = NULL;
    Desktop->HeapBase = NULL;
    Desktop->HeapSection = NULL;

    W32kEnterUserExclusive();
    ASSERT(RtlCheckBit(&W32kDesktopIds, Desktop->DesktopId));
    RtlClearBits(&W32kDesktopIds, Desktop->DesktopId, 1);
    W32kLeaveUser();
    Desktop->DesktopId = 0;
}

PVOID
NTAPI
W32kAllocateDesktopHeap(
    _In_ PW32K_DESKTOP Desktop,
    _In_ SIZE_T Size)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->Heap != NULL);

    return RtlAllocateHeap(Desktop->Heap, HEAP_ZERO_MEMORY, Size);
}

VOID
NTAPI
W32kFreeDesktopHeap(
    _In_ PW32K_DESKTOP Desktop,
    _In_ PVOID Block)
{
    BOOLEAN Freed;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->Heap != NULL);
    ASSERT(Block != NULL);

    Freed = RtlFreeHeap(Desktop->Heap, 0, Block);
    ASSERT(Freed);
}

ULONG
NTAPI
W32kDesktopHeapOffset(
    _In_ PW32K_DESKTOP Desktop,
    _In_ PVOID Block)
{
    ULONG_PTR Offset = (ULONG_PTR)Block - (ULONG_PTR)Desktop->HeapBase;

    ASSERT(Desktop->HeapBase != NULL);
    ASSERT((ULONG_PTR)Block > (ULONG_PTR)Desktop->HeapBase);
    ASSERT(Offset < Desktop->HeapSize);
    return (ULONG)Offset;
}

NTSTATUS
W32kMapDesktopView(
    _Inout_ PW32K_PROCESS W32Process,
    _In_ PW32K_DESKTOP Desktop,
    _Out_ PVOID *ClientBase)
{
    PW32K_DESKTOP_VIEW View;
    PLIST_ENTRY Entry;
    SIZE_T ViewSize = 0;
    PVOID Base = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->HeapSection != NULL);

    *ClientBase = NULL;
    for (Entry = W32Process->DesktopViews.Flink; Entry != &W32Process->DesktopViews; Entry = Entry->Flink)
    {
        View = CONTAINING_RECORD(Entry, W32K_DESKTOP_VIEW, Link);
        if (View->Desktop == Desktop)
        {
            *ClientBase = View->ClientBase;
            return STATUS_SUCCESS;
        }
    }

    View = ExAllocatePoolZero(PagedPool, sizeof(*View), W32K_TAG_DESKTOP_VIEW);
    if (View == NULL)
        return STATUS_NO_MEMORY;

    Status = MmMapViewOfSection(Desktop->HeapSection, W32Process->Process, &Base,
                                PsGetProcessWow64Process(W32Process->Process) != NULL ? 1 : 0, 0, NULL, &ViewSize,
                                ViewUnmap, 0, PAGE_READONLY);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(View, W32K_TAG_DESKTOP_VIEW);
        return Status;
    }
    ASSERT(ViewSize >= Desktop->HeapSize);

    ObReferenceObject(Desktop);
    View->Desktop = Desktop;
    View->ClientBase = Base;
    InsertTailList(&W32Process->DesktopViews, &View->Link);
    *ClientBase = Base;
    return STATUS_SUCCESS;
}

VOID
W32kUnmapDesktopViews(
    _Inout_ PW32K_PROCESS W32Process)
{
    PW32K_DESKTOP_VIEW View;
    LIST_ENTRY Views;

    PAGED_CODE();

    InitializeListHead(&Views);
    W32kEnterUserExclusive();
    while (!IsListEmpty(&W32Process->DesktopViews))
        InsertTailList(&Views, RemoveHeadList(&W32Process->DesktopViews));
    W32kLeaveUser();

    while (!IsListEmpty(&Views))
    {
        View = CONTAINING_RECORD(RemoveHeadList(&Views), W32K_DESKTOP_VIEW, Link);
        MmUnmapViewOfSection(W32Process->Process, View->ClientBase);
        ObDereferenceObject(View->Desktop);
        ExFreePoolWithTag(View, W32K_TAG_DESKTOP_VIEW);
    }
}

/* The views keep their desktop, so a closed one goes only once no process maps it any more */
VOID
W32kUnmapViewsOfDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_DESKTOP_VIEW View;
    PW32K_PROCESS W32Process;
    PEPROCESS Process;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Desktop->Closed);
    ASSERT(Desktop->FullState == NULL);

    do
    {
        View = NULL;
        Process = NULL;
        W32kEnterUserExclusive();
        for (W32Process = W32kNextSessionProcess(NULL); W32Process != NULL && View == NULL;
             W32Process = W32kNextSessionProcess(W32Process))
        {
            for (Entry = W32Process->DesktopViews.Flink; Entry != &W32Process->DesktopViews; Entry = Entry->Flink)
            {
                if (CONTAINING_RECORD(Entry, W32K_DESKTOP_VIEW, Link)->Desktop != Desktop)
                    continue;
                View = CONTAINING_RECORD(Entry, W32K_DESKTOP_VIEW, Link);
                Process = W32Process->Process;
                ObReferenceObject(Process);
                RemoveEntryList(&View->Link);
                break;
            }
        }
        W32kLeaveUser();
        if (View == NULL)
            break;

        ASSERT(Process != NULL);
        if (NT_SUCCESS(PsAcquireProcessExitSynchronization(Process)))
        {
            MmUnmapViewOfSection(Process, View->ClientBase);
            PsReleaseProcessExitSynchronization(Process);
        }
        ObDereferenceObject(Process);
        ObDereferenceObject(View->Desktop);
        ExFreePoolWithTag(View, W32K_TAG_DESKTOP_VIEW);
    } while (TRUE);
}

/* In the address space of the thread's process */
VOID
W32kPublishThreadFlags(
    _In_ PW32K_THREAD W32Thread)
{
    PTEB Teb = PsGetThreadTeb(W32Thread->Thread);
    ULONG Flags;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Teb == NULL)
        return;
    Flags = W32kHasJobRestrictions(W32Thread->Process->Process) ? W32K_CLIENT_JOB_RESTRICTED : 0;
    _SEH2_TRY
    {
        ((PW32K_CLIENT_HEADER)Teb->Win32ClientInfo)->ThreadFlags = Flags;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

VOID
W32kPublishClientInfo(
    _In_ PW32K_THREAD W32Thread)
{
    W32K_CLIENT_INFO Info;
    PVOID DesktopHeap = NULL;
    PTEB Teb;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread->Thread == PsGetCurrentThread());

    Teb = PsGetThreadTeb(W32Thread->Thread);
    if (Teb == NULL)
        return;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Version = W32K_CONTRACT_VERSION;
    Info.UserHandles = (ULONG_PTR)W32Thread->Process->UserHandles;
    if (W32Thread->Desktop != NULL &&
        NT_SUCCESS(W32kMapDesktopView(W32Thread->Process, W32Thread->Desktop, &DesktopHeap)))
    {
        Info.DesktopId = W32Thread->Desktop->DesktopId;
        Info.DesktopHeap = (ULONG_PTR)DesktopHeap;
        Info.DesktopHeapSize = W32Thread->Desktop->HeapSize;
        Info.DesktopInfoOffset = W32kDesktopHeapOffset(W32Thread->Desktop, W32Thread->Desktop->Info);
    }

    _SEH2_TRY
    {
        RtlCopyMemory((PUCHAR)Teb->Win32ClientInfo + W32K_CLIENT_INFO_OFFSET, &Info, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    W32kPublishThreadFlags(W32Thread);
}
