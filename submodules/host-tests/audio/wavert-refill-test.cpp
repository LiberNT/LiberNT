/*
 * PROJECT:     LiberNT audio tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise WaveRT producer handoff, partial refills and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <initializer_list>
#include <vector>
#include <windows.h>
#include <hostcheck.h>

enum class Action { partial, full, spurious, timeout, stop, failure };
static CRITICAL_SECTION Lock;
static UINT32 Queued;
static DWORD Now, Error;
static unsigned Notifications, Step;
static std::vector<Action> Actions;
static std::vector<DWORD> Timeouts;

static const HANDLE Stop = (HANDLE)1, Producer = (HANDLE)2, Completion = (HANDLE)3;
static BOOL Held;

static UINT64 Clock100ns(void) { return (UINT64)Now * 10000; }

extern "C" {
DWORD WINAPI GetLastError(void) { return Error; }
void WINAPI SetLastError(DWORD error) { Error = error; }
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *lock)
{
    HOST_CHECK(lock == &Lock && Held);
    Held = false;
}
void WINAPI EnterCriticalSection(CRITICAL_SECTION *lock)
{
    HOST_CHECK(lock == &Lock && !Held);
    Held = true;
    Error = 1234;
}
BOOL WINAPI ResetEvent(HANDLE event)
{
    HOST_CHECK(Held && event == Producer);
    return TRUE;
}
BOOL WINAPI SetEvent(HANDLE event)
{
    HOST_CHECK(!Held && event == Completion);
    ++Notifications;
    return TRUE;
}
DWORD WINAPI WaitForMultipleObjects(DWORD count, const HANDLE *events, BOOL all, DWORD timeout)
{
    HOST_CHECK(!Held && Notifications == 1);
    HOST_CHECK(count == 2 && events[0] == Stop && events[1] == Producer && !all);
    HOST_CHECK(Step < Actions.size());
    Timeouts.push_back(timeout);
    switch (Actions[Step++])
    {
        case Action::partial: Queued = 200; Now += 3; return WAIT_OBJECT_0 + 1;
        case Action::full: Queued = 441; Now += 2; return WAIT_OBJECT_0 + 1;
        case Action::spurious: Now += 4; return WAIT_OBJECT_0 + 1;
        case Action::timeout: Now += timeout; return WAIT_TIMEOUT;
        case Action::stop: return WAIT_OBJECT_0;
        case Action::failure: Error = 6; return WAIT_FAILED;
    }
    HOST_CHECK(false);
    return WAIT_FAILED;
}

}

#include "dll/win32/audioses/reactos_wavert.h"

static DWORD Run(UINT32 initial, std::initializer_list<Action> actions)
{
    Held = true;
    Queued = initial;
    Now = Error = Notifications = Step = 0;
    Actions = actions;
    Timeouts.clear();
    DWORD result = reactos_wavert_wait_for_render_data(&Lock, Stop, Producer, Completion, &Queued, 441, 10,
                                                       Clock100ns);
    HOST_CHECK(Held && Notifications == 1);
    return result;
}

int main()
{
    HOST_CHECK(Run(441, {}) == WAIT_OBJECT_0 + 1 && Step == 0);
    HOST_CHECK(Run(0, {Action::full}) == WAIT_OBJECT_0 + 1 && Queued == 441);
    HOST_CHECK(Run(0, {Action::partial, Action::full}) == WAIT_OBJECT_0 + 1);
    HOST_CHECK(Queued == 441 && Step == 2);
    HOST_CHECK((Timeouts == std::vector<DWORD>{10, 7}));
    HOST_CHECK(Run(0, {Action::spurious, Action::spurious, Action::timeout}) == WAIT_TIMEOUT);
    HOST_CHECK((Timeouts == std::vector<DWORD>{10, 6, 2}));
    HOST_CHECK(Run(0, {Action::stop}) == WAIT_OBJECT_0 && Queued == 0);
    HOST_CHECK(Run(0, {Action::partial, Action::stop}) == WAIT_OBJECT_0 && Queued == 200);
    HOST_CHECK(Run(0, {Action::partial, Action::timeout}) == WAIT_TIMEOUT && Queued == 200);
    HOST_CHECK((Timeouts == std::vector<DWORD>{10, 7}));
    HOST_CHECK(Run(0, {Action::failure}) == WAIT_FAILED && Error == 6);
    return HOST_CHECK_DONE();
}
