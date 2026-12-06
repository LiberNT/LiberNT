#include <kmt_test.h>

void __cdecl __tsan_read4(PVOID Address);
void __cdecl __tsan_write4(PVOID Address);
ULONGLONG __cdecl __ksan_last_race(const void *Address);

typedef struct
{
    KEVENT Ready;
    KAFFINITY Affinity;
    volatile LONG Stop;
    ULONG Sample;
} RACE_TEST;

static VOID NTAPI
RaceReader(PVOID Context)
{
    RACE_TEST *Test = Context;
    KeSetSystemAffinityThread(Test->Affinity);
    KeSetEvent(&Test->Ready, IO_NO_INCREMENT, FALSE);
    while (!InterlockedCompareExchange(&Test->Stop, 0, 0))
    {
        for (ULONG Index = 0; Index < 128; ++Index)
            __tsan_read4(&Test->Sample);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(KernelRaceSampling)
{
    KAFFINITY Available = KeQueryActiveProcessors();
    KAFFINITY First = Available & (0 - Available);
    Available &= ~First;
    if (skip(Available != 0, "Two processors are required\n"))
        return;
    RACE_TEST *Test = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Test), 'tScK');
    ok(Test != NULL, "Could not allocate probe\n");
    if (!Test)
        return;
    Test->Stop = 0;
    Test->Affinity = Available & (0 - Available);
    KeInitializeEvent(&Test->Ready, NotificationEvent, FALSE);
    OBJECT_ATTRIBUTES Attributes;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    HANDLE Thread;
    NTSTATUS Status = PsCreateSystemThread(&Thread, SYNCHRONIZE, &Attributes, NULL, NULL, RaceReader, Test);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        KeWaitForSingleObject(&Test->Ready, Executive, KernelMode, FALSE, NULL);
        KeSetSystemAffinityThread(First);
        ULONGLONG Before = __ksan_last_race(&Test->Sample);
        ULONGLONG Deadline = KeQueryInterruptTime() + 10000000;
        BOOLEAN Found = FALSE;
        do
        {
            for (ULONG Index = 0; Index < 128; ++Index)
                __tsan_write4(&Test->Sample);
            Found = __ksan_last_race(&Test->Sample) > Before;
        } while (!Found && KeQueryInterruptTime() < Deadline);
        InterlockedExchange(&Test->Stop, 1);
        KeRevertToUserAffinityThread();
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);
        ok(Found, "No overlapping cross-CPU read/write sample for %p\n", &Test->Sample);
    }
    ExFreePoolWithTag(Test, 'tScK');
}
