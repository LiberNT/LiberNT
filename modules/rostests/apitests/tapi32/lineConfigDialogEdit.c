/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for lineConfigDialogEditA and lineConfigDialogEditW
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <tapi.h>

typedef LONG (WINAPI *EDITFUNC)(DWORD, HWND, const void *, const void *, DWORD, VARSTRING *);

#define NO_OUTPUT ((DWORD)-1)
#define BAD_WINDOW ((HWND)(ULONG_PTR)0xdead0)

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

START_TEST(lineConfigDialogEdit)
{
    HLINEAPP hFirst = NULL, hSecond = NULL;
    DWORD dwDevices = 0xdeadbeef;
    LONG lResult;

    TestBoth("before lineInitialize", LINEERR_UNINITIALIZED);

    lResult = lineInitialize(&hFirst, GetModuleHandleA(NULL), LineCallback, "tapi32_apitest", &dwDevices);
    ok(lResult == 0, "lineInitialize returned 0x%08lx\n", lResult);
    if (lResult)
        return;
    if (dwDevices)
    {
        skip("This computer has %lu line devices\n", dwDevices);
        lineShutdown(hFirst);
        return;
    }
    TestBoth("after lineInitialize", LINEERR_BADDEVICEID);

    lResult = lineInitialize(&hSecond, GetModuleHandleA(NULL), LineCallback, "tapi32_apitest", &dwDevices);
    ok(lResult == 0, "The second lineInitialize returned 0x%08lx\n", lResult);
    lResult = lineShutdown(hFirst);
    ok(lResult == 0, "lineShutdown returned 0x%08lx\n", lResult);
    TestBoth("with one application left", LINEERR_BADDEVICEID);

    lResult = lineShutdown(hSecond);
    ok(lResult == 0, "The second lineShutdown returned 0x%08lx\n", lResult);
    TestBoth("after lineShutdown", LINEERR_UNINITIALIZED);
}
