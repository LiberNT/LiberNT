/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Giving up a reference does not touch the object once another thread may have deleted it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/streaming/ks/avstream.h"

static LONG HookedDecrement(volatile LONG *Target);
#undef InterlockedDecrement
#define InterlockedDecrement(Target) HookedDecrement(Target)
#include "drivers/streaming/ks/com.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define PAGE 4096

static PKSP_BASE_UNKNOWN Object;
static ULONG Deletes, Closes;
static BOOLEAN OtherReleases, Unmap;

/* Another thread gives up the last reference right after this one has given up its own */
static LONG HookedDecrement(volatile LONG *Target)
{
    LONG References = __atomic_sub_fetch(Target, 1, __ATOMIC_SEQ_CST);

    if (OtherReleases)
    {
        OtherReleases = FALSE;
        HOST_CHECK(KspBaseNonDelegatedRelease(Object) == 0);
    }
    return References;
}

static PVOID KSP_THISCALL Delete(PKSP_BASE_UNKNOWN This, ULONG Flags)
{
    HOST_CHECK(This == Object && Flags == 1 && This->References == 1);
    Deletes++;
    if (Unmap)
        mprotect(This, PAGE, PROT_NONE);
    return This;
}

static const KSP_NONDELEGATED_TABLE Table =
{
    KspBaseNonDelegatedQueryInterface, KspBaseNonDelegatedAddRef, KspBaseNonDelegatedRelease, Delete
};

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == (HANDLE)0x44 && Deletes == 1);
    Closes++;
    return STATUS_SUCCESS;
}

static VOID SetUp(const GUID *ClassId, ULONG References)
{
    Object = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ClassId)
        KspBaseConstructClass(Object, ClassId, NULL);
    else
        KspBaseConstruct(Object, NULL);
    Object->NonDelegated = &Table;
    Deletes = Closes = 0;
    while (References--)
        KspBaseNonDelegatedAddRef(Object);
}

static int ReleaseTogether(void)
{
    HostCheckFailures = 0;
    SetUp(NULL, 2);
    OtherReleases = Unmap = TRUE;
    HOST_CHECK(KspBaseNonDelegatedRelease(Object) == 1 && Deletes == 1);
    return HostCheckFailures != 0;
}

int main(void)
{
    static const GUID ClassId = { 0x12345678, 0x1234, 0x5678, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    PKSP_COM_CLASS Class = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Class), KSP_COM_TAG);
    int Status = -1;
    pid_t Child;

    SetUp(NULL, 2);
    HOST_CHECK(KspBaseNonDelegatedRelease(Object) == 1 && Deletes == 0);
    HOST_CHECK(KspBaseIndirectedRelease(&Object->Indirected) == 0 && Deletes == 1 && Closes == 0);

    /* The class of the object goes after the object */
    Class->ClassId = ClassId;
    Class->Handle = (HANDLE)0x44;
    ExInterlockedInsertTailList(&KspClasses, &Class->ListEntry, &KspClassesLock);
    SetUp(&ClassId, 1);
    HOST_CHECK(KspBaseNonDelegatedRelease(Object) == 0 && Deletes == 1 && Closes == 1 && IsListEmpty(&KspClasses));

    fflush(NULL);
    Child = fork();
    if (Child == 0)
        _exit(ReleaseTogether());
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(!WIFSIGNALED(Status), "signal %d: the object was read after its last reference was gone", WTERMSIG(Status));
    HOST_CHECK(!WIFSIGNALED(Status) && WEXITSTATUS(Status) == 0);
    return HOST_CHECK_DONE();
}
