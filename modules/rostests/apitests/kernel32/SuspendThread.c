/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Resume must release every pending suspend, including rapid reuse.
 */

#include <windows.h>
#include <wine/test.h>

#define WAITER_TIMEOUT_MS 250
#define SUSPEND_SETTLE_MS 32

static volatile LONG stop_worker, heartbeat;
static HANDLE ready;

static DWORD WINAPI worker(void *arg)
{
    SetEvent(ready);
    while (!InterlockedCompareExchange(&stop_worker, 0, 0))
    {
        InterlockedIncrement(&heartbeat);
        if ((heartbeat & 255) == 0) SwitchToThread();
    }
    return 123;
}

static HANDLE waiter_started, never_set;

static DWORD WINAPI waiter(void *arg)
{
    SetEvent(waiter_started);
    return WaitForSingleObject(never_set, WAITER_TIMEOUT_MS);
}

/* A suspension delivered into a wait must not end that wait */
static void test_suspend_waiting_thread(void)
{
    HANDLE thread;
    DWORD result, previous, exit_code = 0;

    waiter_started = CreateEventW(NULL, TRUE, FALSE, NULL);
    never_set = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(waiter_started != NULL && never_set != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (!waiter_started || !never_set) return;
    thread = CreateThread(NULL, 0, waiter, NULL, 0, NULL);
    ok(thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (!thread) return;
    result = WaitForSingleObject(waiter_started, 5000);
    ok(result == WAIT_OBJECT_0, "Waiter startup returned %#lx\n", result);
    Sleep(SUSPEND_SETTLE_MS);

    previous = SuspendThread(thread);
    ok(previous == 0, "Suspend of the waiter returned %lu\n", previous);
    Sleep(SUSPEND_SETTLE_MS);
    previous = ResumeThread(thread);
    ok(previous == 1, "Resume of the waiter returned %lu\n", previous);

    result = WaitForSingleObject(thread, 5000);
    ok(result == WAIT_OBJECT_0, "Waiter did not finish: %#lx\n", result);
    GetExitCodeThread(thread, &exit_code);
    ok(exit_code == WAIT_TIMEOUT, "The interrupted wait returned %#lx\n", exit_code);
    CloseHandle(thread);
    CloseHandle(never_set);
    CloseHandle(waiter_started);
}

typedef LONG (NTAPI *RTL_CREATE_USER_THREAD)(HANDLE, PVOID, BOOLEAN, ULONG, SIZE_T, SIZE_T,
                                             LPTHREAD_START_ROUTINE, PVOID, PHANDLE, PVOID);

static volatile LONG unstarted_ran;

static DWORD WINAPI unstarted(void *arg)
{
    InterlockedExchange(&unstarted_ran, 1);
    return 0;
}

/* A thread resumed before it ever ran still holds its first suspension, and a new suspension must stop it */
static void test_suspend_unstarted_thread(void)
{
    RTL_CREATE_USER_THREAD pRtlCreateUserThread;
    HANDLE thread = NULL;
    DWORD result, previous;
    DWORD_PTR process_mask = 0, system_mask, first = 0, old_affinity = 0, client_id[2];
    int old_priority = GetThreadPriority(GetCurrentThread());
    LONG status;

    pRtlCreateUserThread = (RTL_CREATE_USER_THREAD)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCreateUserThread");
    ok(pRtlCreateUserThread != NULL, "RtlCreateUserThread is missing\n");
    if (!pRtlCreateUserThread) return;

    /* Keep the new thread behind the caller on one CPU so that it cannot start before the suspension */
    if (GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask))
    {
        first = process_mask & (0-process_mask);
        ok(SetProcessAffinityMask(GetCurrentProcess(), first), "SetProcessAffinityMask failed %lu\n", GetLastError());
        old_affinity = SetThreadAffinityMask(GetCurrentThread(), first);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    status = pRtlCreateUserThread(GetCurrentProcess(), NULL, TRUE, 0, 0, 0, unstarted, NULL, &thread, client_id);
    ok(status == 0, "RtlCreateUserThread failed %#lx\n", status);
    if (status == 0)
    {
        previous = ResumeThread(thread);
        ok(previous == 1, "Resume of the unstarted thread returned %lu\n", previous);
        previous = SuspendThread(thread);
        ok(previous == 0, "Suspend of the unstarted thread returned %lu\n", previous);
    }

    SetThreadPriority(GetCurrentThread(), old_priority);
    if (first) SetProcessAffinityMask(GetCurrentProcess(), process_mask);
    if (old_affinity) SetThreadAffinityMask(GetCurrentThread(), old_affinity);
    if (status != 0) return;

    result = WaitForSingleObject(thread, 100);
    ok(result == WAIT_TIMEOUT, "The suspended thread ran to its end: %#lx\n", result);
    ok(unstarted_ran == 0, "The suspended thread ran\n");

    previous = ResumeThread(thread);
    ok(previous == 1, "Final resume of the unstarted thread returned %lu\n", previous);
    result = WaitForSingleObject(thread, 5000);
    ok(result == WAIT_OBJECT_0, "The resumed thread did not finish: %#lx\n", result);
    ok(unstarted_ran == 1, "The resumed thread did not run\n");
    CloseHandle(thread);
}

START_TEST(SuspendThread)
{
    HANDLE thread;
    DWORD result, previous, exit_code, i, round;
    DWORD_PTR process_mask, system_mask, old_affinity = 0, first, second;
    CONTEXT context;
    LONG before;

    ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(ready != NULL, "CreateEvent failed %lu\n", GetLastError());
    if (!ready) return;
    thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    ok(thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (!thread) { CloseHandle(ready); return; }
    result = WaitForSingleObject(ready, 5000);
    ok(result == WAIT_OBJECT_0, "Worker startup returned %#lx\n", result);

    /* Put the caller and target on different CPUs when possible, so resume can
     * race with delivery of the preceding suspend APC. Restore caller affinity. */
    if (GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask))
    {
        first = process_mask & (0-process_mask);
        second = process_mask & ~first;
        second &= 0-second;
        if (first && second)
        {
            old_affinity = SetThreadAffinityMask(GetCurrentThread(), first);
            SetThreadAffinityMask(thread, second);
        }
    }

    previous = SuspendThread(thread);
    ok(previous == 0, "First suspend returned %lu\n", previous);
    previous = SuspendThread(thread);
    ok(previous == 1, "Nested suspend returned %lu\n", previous);
    memset(&context, 0, sizeof(context));
    context.ContextFlags = CONTEXT_CONTROL;
    ok(GetThreadContext(thread, &context), "GetThreadContext failed %lu\n", GetLastError());
    before = InterlockedCompareExchange(&heartbeat, 0, 0);
    previous = ResumeThread(thread);
    ok(previous == 2, "Partial resume returned %lu\n", previous);
    Sleep(20);
    ok(heartbeat == before, "Worker ran while still suspended\n");
    previous = ResumeThread(thread);
    ok(previous == 1, "Final resume returned %lu\n", previous);

    for (round = 0; round < 16; ++round)
    {
        for (i = 0; i < 4096; ++i)
        {
            previous = SuspendThread(thread);
            ok(previous == 0, "Round %lu iteration %lu suspend returned %lu\n", round, i, previous);
            previous = ResumeThread(thread);
            ok(previous == 1, "Round %lu iteration %lu resume returned %lu\n", round, i, previous);
        }
        before = InterlockedCompareExchange(&heartbeat, 0, 0);
        for (i = 0; i < 100 && heartbeat == before; ++i) Sleep(10);
        ok(heartbeat != before, "Round %lu: worker stranded after balanced suspend/resume\n", round);
        if (heartbeat == before) break;
    }

    InterlockedExchange(&stop_worker, 1);
    result = WaitForSingleObject(thread, 3000);
    ok(result == WAIT_OBJECT_0, "Worker did not exit after all suspends were resumed: %#lx\n", result);
    if (result == WAIT_OBJECT_0)
    {
        GetExitCodeThread(thread, &exit_code);
        ok(exit_code == 123, "Worker exit code %lu\n", exit_code);
    }
    if (old_affinity) SetThreadAffinityMask(GetCurrentThread(), old_affinity);
    CloseHandle(thread);
    CloseHandle(ready);

    test_suspend_waiting_thread();
    test_suspend_unstarted_thread();
}
