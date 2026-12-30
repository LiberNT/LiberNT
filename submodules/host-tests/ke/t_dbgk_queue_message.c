/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A queued debug event is not read after the debugger has taken and freed it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/dbgk/dbgobject.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static PDEBUG_OBJECT Debugger;
static int Answered, WaitedUnsignaled, LeftReferences;

/* A freed event becomes inaccessible, so reading it afterwards faults */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    void *Block = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    return Block == MAP_FAILED ? NULL : Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    mprotect(P, getpagesize(), PROT_NONE);
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    return ++LeftReferences;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return --LeftReferences;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    if (!((PKEVENT)Object)->Header.SignalState)
        WaitedUnsignaled++;
    return STATUS_SUCCESS;
}

VOID FASTCALL ExAcquireFastMutex(PFAST_MUTEX FastMutex)
{
}

/* The debugger takes the first queued event as soon as the queue's mutex is released */
VOID FASTCALL ExReleaseFastMutex(PFAST_MUTEX FastMutex)
{
    PLIST_ENTRY Entry;
    PDEBUG_EVENT Event;

    if (!Debugger || FastMutex != &Debugger->Mutex || IsListEmpty(&Debugger->EventList))
        return;
    Entry = RemoveHeadList(&Debugger->EventList);
    Event = CONTAINING_RECORD(Entry, DEBUG_EVENT, EventList);
    Answered++;
    if (Event->Flags & DEBUG_EVENT_NOWAIT)
    {
        DbgkpFreeDebugEvent(Event);
        return;
    }
    Event->Status = 0x10001;
    KeSetEvent(&Event->ContinueEvent, IO_NO_INCREMENT, FALSE);
}

static int Child(int Case)
{
    static DEBUG_OBJECT Object;
    static EPROCESS Process;
    static ETHREAD Thread;
    DBGKM_MSG Message;
    NTSTATUS Status;

    RtlZeroMemory(&Message, sizeof(Message));
    Message.ApiNumber = 1;
    InitializeListHead(&Object.EventList);
    Process.DebugPort = &Object;
    Debugger = &Object;
    if (Case == 0)
        Status = DbgkpQueueMessage(&Process, &Thread, &Message, 0, &Object);
    else if (Case == 1)
        Status = DbgkpQueueMessage(&Process, &Thread, &Message, DEBUG_EVENT_NOWAIT | DEBUG_EVENT_RELEASE, NULL);
    else
        Status = DbgkpQueueMessage(&Process, &Thread, &Message, 0, NULL);
    if (Answered != 1 || WaitedUnsignaled || LeftReferences != 0)
        return 2;
    return Status == (Case == 2 ? 0x10001 : STATUS_SUCCESS) ? 0 : 3;
}

static VOID Run(int Case, const char *Crash, const char *Wrong)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Case));
    waitpid(Pid, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status), "%s", Crash);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s (%d)", Wrong, WEXITSTATUS(Status));
}

int main(void)
{
    Run(0, "a catch-up event the debugger had already taken and freed was read again",
        "a catch-up event was not handed to the debugger once with its references given back");
    Run(1, "a no-wait event the debugger had already taken and freed was read again",
        "a no-wait event was not handed to the debugger once with its references given back");
    Run(2, "a waiting event crashed", "a waiting event did not return the debugger's answer");
    return HOST_CHECK_DONE();
}
