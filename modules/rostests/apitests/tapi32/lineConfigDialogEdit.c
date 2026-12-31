/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for lineConfigDialogEditA/W, lineInitializeExA/W and lineShutdown
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <tapi.h>

typedef LONG (WINAPI *EDITFUNC)(DWORD, HWND, const void *, const void *, DWORD, VARSTRING *);

#define NO_OUTPUT ((DWORD)-1)
#define BAD_WINDOW ((HWND)(ULONG_PTR)0xdead0)
#define FORGED_HANDLE ((HLINEAPP)(ULONG_PTR)0xdeadbeef)

static void CALLBACK LineCallback(DWORD hDevice, DWORD dwMessage, DWORD_PTR dwInstance,
                                  DWORD_PTR dwParam1, DWORD_PTR dwParam2, DWORD_PTR dwParam3)
{
}

static void TestEdit(const char *pszName, BOOL bUnicode, const char *pszState, LONG lStateError)
{
    static const BYTE Config[16];
    const struct
    {
        const char *pszCase;
        DWORD dwDeviceID;
        HWND hwndOwner;
        const void *pConfig;
        DWORD dwSize;
        DWORD dwTotalSize;
        LONG lExpected;
    } Tests[] =
    {
        { "device 0", 0, NULL, Config, sizeof(Config), 512, lStateError },
        { "device 0xffff", 0xffff, NULL, Config, sizeof(Config), 512, lStateError },
        { "owner window", 0, GetDesktopWindow(), Config, sizeof(Config), 512, lStateError },
        { "no input", 0, NULL, NULL, 0, 512, lStateError },
        { "input size 0", 0, NULL, Config, 0, 512, lStateError },
        { "smallest output", 0, NULL, Config, sizeof(Config), sizeof(VARSTRING), lStateError },
        { "output too small", 0, NULL, Config, sizeof(Config), sizeof(VARSTRING) - 1, LINEERR_STRUCTURETOOSMALL },
        { "output size 0", 0xffff, NULL, Config, sizeof(Config), 0, LINEERR_STRUCTURETOOSMALL },
        { "NULL output", 0, NULL, Config, sizeof(Config), NO_OUTPUT, LINEERR_INVALPOINTER },
        { "NULL input", 0, NULL, NULL, sizeof(Config), 512, LINEERR_INVALPOINTER },
        { "NULL input, output size 0", 0, NULL, NULL, sizeof(Config), 0, LINEERR_INVALPOINTER },
        { "bad window", 0, BAD_WINDOW, Config, sizeof(Config), 512, LINEERR_INVALPARAM },
        { "bad window, NULL input", 0, BAD_WINDOW, NULL, sizeof(Config), 512, LINEERR_INVALPOINTER },
        { "bad window, NULL output", 0, BAD_WINDOW, Config, sizeof(Config), NO_OUTPUT, LINEERR_INVALPOINTER },
        { "bad window, output size 0", 0, BAD_WINDOW, Config, sizeof(Config), 0, LINEERR_STRUCTURETOOSMALL },
    };
    EDITFUNC pEdit = (EDITFUNC)GetProcAddress(GetModuleHandleA("tapi32.dll"), pszName);
    UINT i;

    ok(pEdit != NULL, "%s is not exported\n", pszName);
    if (!pEdit)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        union
        {
            VARSTRING VarString;
            BYTE Bytes[512];
        } Output, Expected;
        LONG lResult;

        memset(&Output, 0xcc, sizeof(Output));
        Output.VarString.dwTotalSize = Tests[i].dwTotalSize;
        Expected = Output;

        lResult = pEdit(Tests[i].dwDeviceID, Tests[i].hwndOwner,
                        bUnicode ? (const void *)L"tapi/line" : (const void *)"tapi/line",
                        Tests[i].pConfig, Tests[i].dwSize,
                        Tests[i].dwTotalSize == NO_OUTPUT ? NULL : &Output.VarString);
        ok(lResult == Tests[i].lExpected, "%s, %s, %s: got 0x%08lx, expected 0x%08lx\n",
           pszName, pszState, Tests[i].pszCase, lResult, Tests[i].lExpected);
        ok(!memcmp(&Output, &Expected, sizeof(Output)), "%s, %s, %s: the output changed\n",
           pszName, pszState, Tests[i].pszCase);
    }
}

static void TestBoth(const char *pszState, LONG lStateError)
{
    TestEdit("lineConfigDialogEditA", FALSE, pszState, lStateError);
    TestEdit("lineConfigDialogEditW", TRUE, pszState, lStateError);
}

static void TestShutdown(HLINEAPP hLineApp, const char *pszCase, LONG lExpected)
{
    LONG lResult = lineShutdown(hLineApp);

    ok(lResult == lExpected, "lineShutdown, %s: got 0x%08lx, expected 0x%08lx\n",
       pszCase, lResult, lExpected);
}

static HLINEAPP Initialize(const char *pszCase, DWORD *pdwDevices)
{
    HLINEAPP hLineApp = NULL;
    LONG lResult = lineInitialize(&hLineApp, GetModuleHandleA(NULL), LineCallback,
                                  "tapi32_apitest", pdwDevices);

    ok(lResult == 0, "lineInitialize, %s: got 0x%08lx\n", pszCase, lResult);
    ok(hLineApp != NULL, "lineInitialize, %s: no handle\n", pszCase);
    return hLineApp;
}

typedef struct
{
    HANDLE hStart;
    HLINEAPP hLineApp;
    LONG lResult;
} SHUTDOWN_THREAD;

static DWORD WINAPI ShutdownThread(void *pParameter)
{
    SHUTDOWN_THREAD *pThread = pParameter;

    WaitForSingleObject(pThread->hStart, INFINITE);
    pThread->lResult = lineShutdown(pThread->hLineApp);
    return 0;
}

static void TestParallelShutdown(HLINEAPP hLineApp)
{
    SHUTDOWN_THREAD Threads[8];
    HANDLE hThreads[ARRAYSIZE(Threads)];
    HANDLE hStart = CreateEventA(NULL, TRUE, FALSE, NULL);
    UINT i, uStarted, uClosed = 0, uRefused = 0;

    ok(hStart != NULL, "CreateEventA failed: %lu\n", GetLastError());
    if (!hStart)
        return;

    for (uStarted = 0; uStarted < ARRAYSIZE(Threads); uStarted++)
    {
        Threads[uStarted].hStart = hStart;
        Threads[uStarted].hLineApp = hLineApp;
        hThreads[uStarted] = CreateThread(NULL, 0, ShutdownThread, &Threads[uStarted], 0, NULL);
        if (!hThreads[uStarted])
            break;
    }
    ok(uStarted == ARRAYSIZE(Threads), "Only %u threads started\n", uStarted);

    SetEvent(hStart);
    for (i = 0; i < uStarted; i++)
    {
        WaitForSingleObject(hThreads[i], INFINITE);
        CloseHandle(hThreads[i]);
        if (Threads[i].lResult == 0)
            uClosed++;
        else if (Threads[i].lResult == LINEERR_INVALAPPHANDLE)
            uRefused++;
    }
    CloseHandle(hStart);

    ok(uClosed == 1, "%u parallel shutdowns succeeded, expected 1\n", uClosed);
    ok(uRefused == uStarted - 1, "%u parallel shutdowns were refused, expected %u\n",
       uRefused, uStarted - 1);
}

static LONG InitializeEx(BOOL bUnicode, HLINEAPP *phLineApp, LINECALLBACK pCallback,
                         DWORD *pdwDevices, DWORD *pdwVersion, LINEINITIALIZEEXPARAMS *pParams)
{
    if (bUnicode)
        return lineInitializeExW(phLineApp, GetModuleHandleA(NULL), pCallback, L"tapi32_apitest",
                                 pdwDevices, pdwVersion, pParams);
    return lineInitializeExA(phLineApp, GetModuleHandleA(NULL), pCallback, "tapi32_apitest",
                             pdwDevices, pdwVersion, pParams);
}

static void TestInitializeEx(BOOL bUnicode)
{
    const char *pszName = bUnicode ? "lineInitializeExW" : "lineInitializeExA";
    HLINEAPP hLineApp;
    DWORD dwDevices, dwVersion = 0x00020000;
    LINEINITIALIZEEXPARAMS Params;
    LONG lResult;
    UINT i;

    memset(&Params, 0, sizeof(Params));
    Params.dwTotalSize = sizeof(Params);
    Params.dwOptions = LINEINITIALIZEEXOPTION_USEEVENT;

    for (i = 0; i < 4; i++)
    {
        hLineApp = FORGED_HANDLE;
        dwDevices = 0xdeadbeef;
        lResult = InitializeEx(bUnicode, i == 0 ? NULL : &hLineApp, NULL,
                               i == 1 ? NULL : &dwDevices, i == 2 ? NULL : &dwVersion,
                               i == 3 ? NULL : &Params);
        ok(lResult == LINEERR_INVALPOINTER, "%s, NULL case %u: got 0x%08lx\n", pszName, i, lResult);
        ok(hLineApp == FORGED_HANDLE, "%s, NULL case %u: got handle %p\n", pszName, i, hLineApp);
        ok(dwDevices == 0xdeadbeef, "%s, NULL case %u: got %lu devices\n", pszName, i, dwDevices);
        TestShutdown(NULL, "after a refused lineInitializeEx", LINEERR_UNINITIALIZED);
    }

    for (i = 0; i < 2; i++)
    {
        hLineApp = FORGED_HANDLE;
        dwDevices = 0xdeadbeef;
        lResult = InitializeEx(bUnicode, &hLineApp, i ? LineCallback : NULL,
                               &dwDevices, &dwVersion, i ? NULL : &Params);
        ok(lResult == 0, "%s, case %u: got 0x%08lx\n", pszName, i, lResult);
        ok(dwDevices == 0, "%s, case %u: got %lu devices\n", pszName, i, dwDevices);

        TestBoth(pszName, LINEERR_BADDEVICEID);
        TestShutdown(hLineApp, pszName, 0);
        TestShutdown(hLineApp, "second time after lineInitializeEx", LINEERR_UNINITIALIZED);
        TestBoth("after lineInitializeEx and lineShutdown", LINEERR_UNINITIALIZED);
    }
}

START_TEST(lineConfigDialogEdit)
{
    HLINEAPP hFirst, hSecond, hThird;
    DWORD dwDevices = 0xdeadbeef;

    TestBoth("before lineInitialize", LINEERR_UNINITIALIZED);
    TestShutdown(NULL, "NULL before lineInitialize", LINEERR_UNINITIALIZED);
    TestShutdown(FORGED_HANDLE, "forged before lineInitialize", LINEERR_UNINITIALIZED);

    hFirst = Initialize("first", &dwDevices);
    if (!hFirst)
        return;
    if (dwDevices)
    {
        skip("This computer has %lu line devices\n", dwDevices);
        lineShutdown(hFirst);
        return;
    }
    TestBoth("after lineInitialize", LINEERR_BADDEVICEID);
    TestShutdown(NULL, "NULL", LINEERR_INVALAPPHANDLE);
    TestShutdown(FORGED_HANDLE, "forged", LINEERR_INVALAPPHANDLE);
    TestBoth("after refused shutdowns", LINEERR_BADDEVICEID);

    hSecond = Initialize("second", &dwDevices);
    ok(hSecond != hFirst, "Two applications share the handle %p\n", hFirst);
    TestShutdown(hFirst, "first", 0);
    TestBoth("with the second application left", LINEERR_BADDEVICEID);
    TestShutdown(hFirst, "first again", LINEERR_INVALAPPHANDLE);
    TestBoth("after the repeated shutdown", LINEERR_BADDEVICEID);

    hThird = Initialize("third", &dwDevices);
    ok(hThird != hFirst, "The closed handle %p was reused\n", hFirst);
    TestShutdown(hFirst, "first after a new lineInitialize", LINEERR_INVALAPPHANDLE);
    TestParallelShutdown(hThird);
    TestBoth("after the parallel shutdowns", LINEERR_BADDEVICEID);

    TestShutdown(hSecond, "second", 0);
    TestBoth("after the last lineShutdown", LINEERR_UNINITIALIZED);
    TestShutdown(hSecond, "second again", LINEERR_UNINITIALIZED);

    TestInitializeEx(FALSE);
    TestInitializeEx(TRUE);
}
