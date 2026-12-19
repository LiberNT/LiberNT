/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.ApplicationModel.DesignMode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_ApplicationModel
#include <windows.applicationmodel.h>

static void CheckDesignMode(const char *State)
{
    IDesignModeStatics2 *Statics2 = NULL;
    IDesignModeStatics *Statics = NULL;
    boolean Value;
    HRESULT hr;
    UINT i;

    hr = GetFactory(L"Windows.ApplicationModel.DesignMode", &IID_IDesignModeStatics, (void **)&Statics);
    ok(hr == S_OK, "%s: got 0x%08lx\n", State, hr);
    if (FAILED(hr))
        return;
    hr = IDesignModeStatics_QueryInterface(Statics, &IID_IDesignModeStatics2, (void **)&Statics2);
    ok(hr == S_OK, "%s: got 0x%08lx\n", State, hr);

    for (i = 0; i < 4; i++)
    {
        Value = i & 1 ? 0xcc : TRUE;
        hr = IDesignModeStatics_get_DesignModeEnabled(Statics, &Value);
        ok(hr == S_OK, "%s: got 0x%08lx\n", State, hr);
        ok(Value == FALSE, "%s: got %u\n", State, Value);
        if (!Statics2)
            continue;
        Value = i & 1 ? 0xcc : TRUE;
        hr = IDesignModeStatics2_get_DesignMode2Enabled(Statics2, &Value);
        ok(hr == S_OK, "%s: got 0x%08lx\n", State, hr);
        ok(Value == FALSE, "%s: got %u\n", State, Value);
    }
    if (Statics2)
        IDesignModeStatics2_Release(Statics2);
    IDesignModeStatics_Release(Statics);
}

static DWORD WINAPI ThreadProc(void *Context)
{
    RoInitialize(RO_INIT_SINGLETHREADED);
    CheckDesignMode("single-threaded apartment");
    RoUninitialize();
    return 0;
}

START_TEST(DesignMode)
{
    HANDLE Thread;

    RoInitialize(RO_INIT_MULTITHREADED);
    CheckDesignMode("multithreaded apartment");
    Thread = CreateThread(NULL, 0, ThreadProc, NULL, 0, NULL);
    ok(Thread != NULL, "error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    RoUninitialize();
}
