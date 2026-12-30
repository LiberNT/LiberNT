/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread is made in the process its caller may make threads in, with flags a caller may pass, and nothing is
 *              allocated in any other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "threadhost.h"

static PEPROCESS MadeFor(void) { return Made == 1 ? CONTAINING_RECORD(New.Thread.Tcb.Process, EPROCESS, Pcb) : NULL; }

/* A thread that was made holds its process, its creator holds nothing any more */
static void
CheckLeft(HANDLE Handle, NTSTATUS Status)
{
    LONG Expected = NT_SUCCESS(Status);

    HOST_CHECK(Handle == (Expected ? THREAD_HANDLE : NULL) && ThreadHandle() == Expected && AccessStates == 0);
    HOST_CHECK_MSG(Readied == (ULONG)Expected && ThreadReferences == 2 * Expected && ProcessReferences == Expected,
                   "%#x: readied %u, %d references on the thread and %d on the process", (unsigned)Status, (unsigned)Readied,
                   (int)ThreadReferences, (int)ProcessReferences);
    HOST_CHECK_MSG(Tebs == (ULONG)Expected && KernelStacks == (ULONG)Expected && Cids == (ULONG)Expected,
                   "%#x: %u thread blocks, %u kernel stacks and %u identifiers", (unsigned)Status, (unsigned)Tebs,
                   (unsigned)KernelStacks, (unsigned)Cids);
    HOST_CHECK_MSG(OpenHandles(TRUE) == 0, "%u kernel handles are left", (unsigned)OpenHandles(TRUE));
}

static NTSTATUS
Create(HANDLE Process, SIZE_T Reserve)
{
    HANDLE Handle = NULL;
    NTSTATUS Status = NtCreateThreadEx(&Handle, THREAD_ALL_ACCESS, NULL, Process, (PVOID)(ULONG_PTR)0x401000, NULL, 0, 0, 0,
                                       Reserve, NULL);

    CheckLeft(Handle, Status);
    return Status;
}

static NTSTATUS
CreateFromContext(HANDLE Process)
{
    HANDLE Handle = NULL;
    INITIAL_TEB InitialTeb = {0};
    CLIENT_ID ClientId;
    NTSTATUS Status = PspCreateWow64ThreadFromContext(&Handle, THREAD_ALL_ACCESS, NULL, Process, ExGetPreviousMode(), &ClientId,
                                                      0x77001000, 0x401000, 0, 0x30000, &InitialTeb, 0);

    CheckLeft(Handle, Status);
    return Status;
}

static void
Refused(HANDLE Process, SIZE_T Reserve, NTSTATUS Expected)
{
    NTSTATUS Status;

    ResetHost(PROCESS_QUERY_LIMITED_INFORMATION);
    Status = Create(Process, Reserve);
    HOST_CHECK_MSG(Status == Expected, "handle %p with a reserve of %#zx gives %#x, not %#x", Process, (size_t)Reserve,
                   (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(RegionCount == 0, "handle %p has %u stacks made before it is refused", Process, (unsigned)RegionCount);
}

static void
CheckFlags(void)
{
    static const ULONG Valid[] = { 0x01, 0x02, 0x04, 0x10, 0x20, 0x40, 0x77 };
    static const ULONG Invalid[] = { 0x80, 0x81, 0xFF, 0x100, 0x10000, 0x80000000, 0xFFFFFF80, 0xFFFFFFFF };
    HANDLE Handle;
    NTSTATUS Status;
    ULONG i, Mode;

    for (Mode = KernelMode; Mode <= UserMode; Mode++)
    {
        Creator.Tcb.PreviousMode = (CHAR)Mode;
        for (i = 0; i < RTL_NUMBER_OF(Valid); i++)
        {
            ResetHost(PROCESS_CREATE_THREAD);
            Handle = NULL;
            Status = NtCreateThreadEx(&Handle, THREAD_ALL_ACCESS, NULL, USER_HANDLE, (PVOID)(ULONG_PTR)0x401000, NULL,
                                      Valid[i], 0, 0, 0, NULL);
            CheckLeft(Handle, Status);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Held == (Valid[i] & THREAD_CREATE_FLAGS_CREATE_SUSPENDED) &&
                           New.Thread.HideFromDebugger == ((Valid[i] & THREAD_CREATE_FLAGS_HIDE_FROM_DEBUGGER) != 0),
                           "mode %u, flags %#x: %#x, held %u, hidden %u", (unsigned)Mode, (unsigned)Valid[i],
                           (unsigned)Status, (unsigned)Held, (unsigned)New.Thread.HideFromDebugger);
        }
        for (i = 0; i < RTL_NUMBER_OF(Invalid); i++)
        {
            ResetHost(PROCESS_CREATE_THREAD);
            Handle = NULL;
            Status = NtCreateThreadEx(&Handle, THREAD_ALL_ACCESS, NULL, USER_HANDLE, (PVOID)(ULONG_PTR)0x401000, NULL,
                                      Invalid[i], 0, 0, 0, NULL);
            HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER_7, "mode %u, flags %#x: %#x", (unsigned)Mode,
                           (unsigned)Invalid[i], (unsigned)Status);
            HOST_CHECK_MSG(Handle == NULL && Made == 0 && RegionCount == 0 && Lookups == 0,
                           "mode %u, flags %#x: %u threads, %u stacks", (unsigned)Mode, (unsigned)Invalid[i],
                           (unsigned)Made, (unsigned)RegionCount);
        }
    }

    Creator.Tcb.PreviousMode = UserMode;
    ResetHost(PROCESS_QUERY_LIMITED_INFORMATION);
    HOST_CHECK(NtCreateThreadEx((PHANDLE)1, THREAD_ALL_ACCESS, NULL, NULL, NULL, NULL, 0x80, 0, 0, 0, NULL) ==
               STATUS_INVALID_PARAMETER_7);
}

int
main(void)
{
    ULONG Swap, Wow, Total;

    Creator.Tcb.PreviousMode = UserMode;
    Refused(USER_HANDLE, 0, STATUS_ACCESS_DENIED);
    Refused(USER_HANDLE, LARGE_RESERVE, STATUS_ACCESS_DENIED);
    Refused(SYSTEM_HANDLE, 0, STATUS_INVALID_HANDLE);
    Refused(SYSTEM_HANDLE, LARGE_RESERVE, STATUS_INVALID_HANDLE);
    Refused(EVENT_HANDLE, 0, STATUS_OBJECT_TYPE_MISMATCH);
    Refused(EVENT_HANDLE, LARGE_RESERVE, STATUS_OBJECT_TYPE_MISMATCH);
    Refused(NULL, 0, STATUS_INVALID_HANDLE);

    for (Wow = 0; Wow < 2; Wow++)
    {
        ResetHost(PROCESS_CREATE_THREAD);
        First.WoW64Process = Wow ? &Wow64 : NULL;
        HOST_CHECK(Create(USER_HANDLE, 0) == STATUS_SUCCESS);
        HOST_CHECK(MadeFor() == &First && LiveRegions(&First) == 1 + Wow && CpuAreaProcess == (Wow ? &First : NULL));
        HOST_CHECK_MSG(Teb.ReservedPad1 == 1 && Teb32.ReservedPad1 == Wow, "stacks to free with the thread: %u and %u",
                       (unsigned)Teb.ReservedPad1, (unsigned)Teb32.ReservedPad1);
        Total = Lookups;

        ResetHost(PROCESS_CREATE_THREAD);
        HOST_CHECK(Create(USER_HANDLE, LARGE_RESERVE) == STATUS_NO_MEMORY && RegionCount == 0);

        ResetHost(PROCESS_CREATE_THREAD);
        First.WoW64Process = Wow ? &Wow64 : NULL;
        First.ProcessExiting = TRUE;
        HOST_CHECK(Create(USER_HANDLE, 0) == STATUS_PROCESS_IS_TERMINATING);
        HOST_CHECK(RegionCount == 1 + Wow && LiveRegions(&First) == 0);

        for (Swap = 1; Swap < Total; Swap++)
        {
            ResetHost(PROCESS_CREATE_THREAD);
            First.WoW64Process = Wow ? &Wow64 : NULL;
            SwapAfter = Swap;
            Create(USER_HANDLE, 0);
            HOST_CHECK_MSG(MadeFor() == &First && LiveRegions(&First) == 1 + Wow,
                           "handle changed after %u lookups: %u stacks in the process, thread made: %u", (unsigned)Swap,
                           (unsigned)LiveRegions(&First), (unsigned)Made);
            HOST_CHECK_MSG(LiveRegions(&Second) == 0 && CpuAreaProcess != &Second,
                           "handle changed after %u lookups: %u stacks in the other process", (unsigned)Swap,
                           (unsigned)LiveRegions(&Second));
        }
    }

    ResetHost(PROCESS_CREATE_THREAD);
    First.WoW64Process = &Wow64;
    WriteStatus = STATUS_ACCESS_VIOLATION;
    HOST_CHECK(Create(USER_HANDLE, 0) == STATUS_ACCESS_VIOLATION && RegionCount == 2 && LiveRegions(&First) == 0);

    ResetHost(PROCESS_QUERY_LIMITED_INFORMATION);
    First.WoW64Process = &Wow64;
    HOST_CHECK(CreateFromContext(USER_HANDLE) == STATUS_ACCESS_DENIED && RegionCount == 0);
    ResetHost(PROCESS_CREATE_THREAD);
    HOST_CHECK(CreateFromContext(USER_HANDLE) == STATUS_INVALID_PARAMETER && RegionCount == 0);
    ResetHost(PROCESS_CREATE_THREAD);
    First.WoW64Process = &Wow64;
    HOST_CHECK(CreateFromContext(USER_HANDLE) == STATUS_SUCCESS && MadeFor() == &First && LiveRegions(&First) == 1);
    Total = Lookups;
    ResetHost(PROCESS_CREATE_THREAD);
    First.WoW64Process = &Wow64;
    First.ProcessExiting = TRUE;
    HOST_CHECK(CreateFromContext(USER_HANDLE) == STATUS_PROCESS_IS_TERMINATING && LiveRegions(&First) == 0);
    for (Swap = 1; Swap < Total; Swap++)
    {
        ResetHost(PROCESS_CREATE_THREAD);
        First.WoW64Process = &Wow64;
        SwapAfter = Swap;
        CreateFromContext(USER_HANDLE);
        HOST_CHECK_MSG(MadeFor() == &First && LiveRegions(&First) == 1 && LiveRegions(&Second) == 0,
                       "32-bit state, handle changed after %u lookups: %u and %u stacks, thread made: %u", (unsigned)Swap,
                       (unsigned)LiveRegions(&First), (unsigned)LiveRegions(&Second), (unsigned)Made);
    }
    CheckFlags();
    return HOST_CHECK_DONE();
}
