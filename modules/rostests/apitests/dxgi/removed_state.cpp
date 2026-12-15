/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver thread reports the removal of a device that another thread is calling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <apitest.h>
#include <windows.h>
#include <dxgi.h>
#include "../../../../dll/directx/wine/d3d11/nativeremoved.h"

static DWORD WINAPI ReportRemoval(void *Context)
{
    static_cast<NativeRemovedState *>(Context)->Set(DXGI_ERROR_DEVICE_HUNG);
    return 0;
}

START_TEST(removed_state)
{
    NativeRemovedState State;
    CRITICAL_SECTION DeviceLock;
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL), Late = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE Gone = CreateEventW(NULL, TRUE, FALSE, NULL), Thread;
    DWORD Cookie = 0, LateCookie = 0, GoneCookie = 0;

    ok_hex(State.Reason(), S_OK);
    State.Set(S_OK);
    ok_hex(State.Reason(), S_OK);
    ok_hex(State.Register(Event, &Cookie), S_OK);
    ok_hex(State.Register(Gone, &GoneCookie), S_OK);
    ok(Cookie != 0 && GoneCookie != 0 && Cookie != GoneCookie, "cookies %lu and %lu\n", Cookie, GoneCookie);
    State.Unregister(GoneCookie);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the event is set before the removal\n");

    InitializeCriticalSection(&DeviceLock);
    EnterCriticalSection(&DeviceLock);
    Thread = CreateThread(NULL, 0, ReportRemoval, &State, 0, NULL);
    ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
    if (Thread)
    {
        ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "the driver thread did not return\n");
        CloseHandle(Thread);
        ok_hex(State.Reason(), DXGI_ERROR_DEVICE_HUNG);
        ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the registered event is not set\n");
        ok(WaitForSingleObject(Gone, 0) == WAIT_TIMEOUT, "an unregistered event is set\n");
        State.Set(DXGI_ERROR_DEVICE_RESET);
        ok_hex(State.Reason(), DXGI_ERROR_DEVICE_HUNG);
        ok_hex(State.Register(Late, &LateCookie), S_OK);
        ok(WaitForSingleObject(Late, 0) == WAIT_OBJECT_0, "an event registered after the removal is not set\n");
    }
    LeaveCriticalSection(&DeviceLock);
    DeleteCriticalSection(&DeviceLock);

    ok(NativeRemovedState::IsRemoval(DXGI_ERROR_DEVICE_REMOVED), "DEVICE_REMOVED\n");
    ok(NativeRemovedState::IsRemoval(DXGI_ERROR_DRIVER_INTERNAL_ERROR), "DRIVER_INTERNAL_ERROR\n");
    ok(!NativeRemovedState::IsRemoval(E_OUTOFMEMORY), "E_OUTOFMEMORY\n");
    ok(!NativeRemovedState::IsRemoval(DXGI_ERROR_WAS_STILL_DRAWING), "WAS_STILL_DRAWING\n");
    CloseHandle(Event);
    CloseHandle(Late);
    CloseHandle(Gone);
}
