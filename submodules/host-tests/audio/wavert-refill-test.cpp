/*
 * PROJECT:     LiberNT audio tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise WaveRT producer handoff, partial refills and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <vector>

using DWORD = std::uint32_t;
using UINT32 = std::uint32_t;
using UINT64 = std::uint64_t;
using HANDLE = unsigned;
using BOOL = int;
struct CRITICAL_SECTION { bool held; };
constexpr BOOL TRUE = 1, FALSE = 0;
constexpr DWORD WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258, WAIT_FAILED = 0xffffffff;

enum class Action { partial, full, spurious, timeout, stop, failure };
static CRITICAL_SECTION Lock;
static UINT32 Queued;
static DWORD Now, Error;
static unsigned Notifications, Step;
static std::vector<Action> Actions;
static std::vector<DWORD> Timeouts;

static UINT64 Clock100ns() { return (UINT64)Now * 10000; }
static constexpr UINT32 min(UINT32 a, UINT32 b) { return a < b ? a : b; }
static DWORD GetLastError() { return Error; }
static void SetLastError(DWORD error) { Error = error; }
static void LeaveCriticalSection(CRITICAL_SECTION *lock)
{
    assert(lock == &Lock && lock->held);
    lock->held = false;
}
static void EnterCriticalSection(CRITICAL_SECTION *lock)
{
    assert(lock == &Lock && !lock->held);
    lock->held = true;
    Error = 1234;
}
static BOOL ResetEvent(HANDLE event)
{
    assert(Lock.held && event == 2);
    return TRUE;
}
static BOOL SetEvent(HANDLE event)
{
    assert(!Lock.held && event == 3);
    ++Notifications;
    return TRUE;
}
static DWORD WaitForMultipleObjects(DWORD count, const HANDLE *events, BOOL all, DWORD timeout)
{
    assert(!Lock.held && Notifications == 1);
    assert(count == 2 && events[0] == 1 && events[1] == 2 && !all);
    assert(Step < Actions.size());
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
    assert(false);
    return WAIT_FAILED;
}

#include "../../../dll/win32/audioses/reactos_wavert.h"

static DWORD Run(UINT32 initial, std::initializer_list<Action> actions)
{
    Lock.held = true;
    Queued = initial;
    Now = Error = Notifications = Step = 0;
    Actions = actions;
    Timeouts.clear();
    DWORD result = reactos_wavert_wait_for_render_data(&Lock, 1, 2, 3, &Queued, 441, 10,
                                                       Clock100ns);
    assert(Lock.held && Notifications == 1);
    return result;
}

int main()
{
    assert(Run(441, {}) == WAIT_OBJECT_0 + 1 && Step == 0);
    assert(Run(0, {Action::full}) == WAIT_OBJECT_0 + 1 && Queued == 441);
    assert(Run(0, {Action::partial, Action::full}) == WAIT_OBJECT_0 + 1);
    assert(Queued == 441 && Step == 2);
    assert((Timeouts == std::vector<DWORD>{10, 7}));
    assert(Run(0, {Action::spurious, Action::spurious, Action::timeout}) == WAIT_TIMEOUT);
    assert((Timeouts == std::vector<DWORD>{10, 6, 2}));
    assert(Run(0, {Action::stop}) == WAIT_OBJECT_0 && Queued == 0);
    assert(Run(0, {Action::partial, Action::stop}) == WAIT_OBJECT_0 && Queued == 200);
    assert(Run(0, {Action::partial, Action::timeout}) == WAIT_TIMEOUT && Queued == 200);
    assert((Timeouts == std::vector<DWORD>{10, 7}));
    assert(Run(0, {Action::failure}) == WAIT_FAILED && Error == 6);
}
