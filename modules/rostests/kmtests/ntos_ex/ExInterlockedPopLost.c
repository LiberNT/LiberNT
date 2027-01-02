/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a list pop that loses its entry while it reads the link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#ifdef _M_ARM64

#define INTERRUPTS_BEFORE_CHANGE 256

NTSYSAPI
NTSTATUS
NTAPI
ZwProtectVirtualMemory(
    _In_ HANDLE ProcessHandle,
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T RegionSize,
    _In_ ULONG NewProtect,
    _Out_ PULONG OldProtect);

static DECLSPEC_ALIGN(16) SLIST_HEADER Head;
static SLIST_ENTRY Other;
static volatile LONG Started;
static volatile LONG Finished;

static
ULONG_PTR
NTAPI
Interrupt(
    _In_ ULONG_PTR Argument)
{
    return Argument;
}

/* Every call interrupts the processor of the pop and lets it continue, so the pop has read the entry at the end */
static
VOID
NTAPI
ChangeHead(
    _In_ PVOID Context)
{
    ULONG Call;

    UNREFERENCED_PARAMETER(Context);

    KeSetSystemAffinityThread(1);
    while (!Started)
        YieldProcessor();

    for (Call = 0; Call < INTERRUPTS_BEFORE_CHANGE && !Finished; Call++)
        KeIpiGenericCall(Interrupt, 0);

    Head.Region = (ULONG_PTR)&Other;
    KeMemoryBarrier();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(ExInterlockedPopLost)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSLIST_ENTRY Entry = NULL;
    HANDLE Thread;
    SIZE_T Size = PAGE_SIZE;
    PVOID Page = NULL;
    NTSTATUS Status, Code = STATUS_SUCCESS;
    ULONG Old;

    if (skip(KeQueryActiveProcessorCount(NULL) > 1, "Needs two processors\n"))
        return;

    Status = ZwAllocateVirtualMemory(ZwCurrentProcess(), &Page, 0, &Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No memory\n"))
        return;

    InitializeSListHead(&Head);
    ok_eq_pointer(ExpInterlockedPushEntrySList(&Head, Page), NULL);
    Status = ZwProtectVirtualMemory(ZwCurrentProcess(), &Page, &Size, PAGE_NOACCESS, &Old);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Started = FALSE;
    Finished = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, &ObjectAttributes, ZwCurrentProcess(), NULL, ChangeHead, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!skip(NT_SUCCESS(Status), "No thread\n"))
    {
        KeSetSystemAffinityThread(2);
        InterlockedExchange(&Started, TRUE);

        _SEH2_TRY
        {
            Entry = ExpInterlockedPopEntrySList(&Head);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        InterlockedExchange(&Finished, TRUE);
        KeRevertToUserAffinityThread();
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);
        ok_eq_hex(Code, STATUS_SUCCESS);
        ok_eq_pointer(Entry, &Other);
        ok_eq_ulong(ExQueryDepthSList(&Head), 0);
    }

    Size = 0;
    ZwFreeVirtualMemory(ZwCurrentProcess(), &Page, &Size, MEM_RELEASE);
}

#else

START_TEST(ExInterlockedPopLost)
{
    skip(FALSE, "The recovery is checked on ARM64\n");
}

#endif
