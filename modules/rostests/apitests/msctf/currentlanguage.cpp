/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the language that ITfInputProcessorProfiles::GetCurrentLanguage returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const LANGID s_Languages[] = { 0x0409, 0x0411 };

static LANGID LayoutLanguage(void)
{
    return LOWORD(HandleToUlong(GetKeyboardLayout(0)));
}

static BOOL IsForegroundProcess(void)
{
    DWORD dwProcessId = 0;

    GetWindowThreadProcessId(GetForegroundWindow(), &dwProcessId);
    return dwProcessId == GetCurrentProcessId();
}

static void DispatchPending(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static void WaitAndDispatch(HANDLE hObject)
{
    while (MsgWaitForMultipleObjects(1, &hObject, FALSE, 30000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        DispatchPending();
}

static BOOL IsLayoutLoaded(LANGID langid)
{
    HKL ahkl[64];
    int i, c = GetKeyboardLayoutList(_countof(ahkl), ahkl);

    for (i = 0; i < c; i++)
    {
        if (LOWORD(HandleToUlong(ahkl[i])) == langid)
            return TRUE;
    }
    return FALSE;
}

static ITfInputProcessorProfiles *CreateProfiles(void)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfiles, (void **)&pProfiles);

    ok_hr(hr, S_OK);
    return pProfiles;
}

static void CheckLanguage(ITfInputProcessorProfiles *pProfiles, LANGID langid, const char *pszName)
{
    LANGID langCurrent = 0;

    ok_hr(pProfiles->GetCurrentLanguage(&langCurrent), S_OK);
    ok(langCurrent == langid, "%s: current language 0x%04x, expected 0x%04x\n", pszName, langCurrent, langid);
}

static void TestBackgroundProcess(LANGID langLast)
{
    ITfInputProcessorProfiles *pProfiles = CreateProfiles();
    LANGID langStart = LayoutLanguage();
    UINT i;

    ok(!IsForegroundProcess(), "the process has the foreground\n");
    ok(langStart == langLast, "the thread starts with 0x%04x, not 0x%04x\n", langStart, langLast);
    if (!pProfiles)
        return;
    CheckLanguage(pProfiles, langLast, "background process");
    for (i = 0; i < _countof(s_Languages); i++)
    {
        ActivateKeyboardLayout(LoadKeyboardLayoutW(s_Languages[i] == 0x0409 ? L"00000409" : L"00000411", 0), 0);
        ok(LayoutLanguage() == s_Languages[i], "layout 0x%04x\n", LayoutLanguage());
        CheckLanguage(pProfiles, langLast, "background process, another layout");
    }
    pProfiles->Release();
}

static DWORD WINAPI ThreadProc(LPVOID pParam)
{
    HKL *phkl = (HKL *)pParam;
    ITfInputProcessorProfiles *pProfiles;
    UINT i;

    CoInitialize(NULL);
    pProfiles = CreateProfiles();
    if (pProfiles)
    {
        for (i = 0; i < _countof(s_Languages); i++)
        {
            ActivateKeyboardLayout(phkl[i], 0);
            CheckLanguage(pProfiles, s_Languages[i], "second thread");
        }
        pProfiles->Release();
    }
    CoUninitialize();
    return 0;
}

static void RunChild(LANGID langid)
{
    WCHAR szPath[MAX_PATH], szCommand[MAX_PATH + 64];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    BOOL fRet;

    GetModuleFileNameW(NULL, szPath, _countof(szPath));
    StringCchPrintfW(szCommand, _countof(szCommand), L"\"%s\" currentlanguage %04x", szPath, langid);
    fRet = CreateProcessW(szPath, szCommand, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    ok(fRet, "CreateProcessW failed, error %lu\n", GetLastError());
    if (!fRet)
        return;
    WaitAndDispatch(pi.hProcess);
    winetest_wait_child_process(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static void TestForegroundProcess(void)
{
    ITfInputProcessorProfiles *pProfiles = CreateProfiles();
    HKL hklOld = GetKeyboardLayout(0), ahkl[_countof(s_Languages)];
    BOOL afLoaded[_countof(s_Languages)];
    HANDLE hThread;
    HWND hWnd;
    UINT i;

    if (!pProfiles)
        return;
    for (i = 0; i < _countof(s_Languages); i++)
        afLoaded[i] = IsLayoutLoaded(s_Languages[i]);
    ahkl[0] = LoadKeyboardLayoutW(L"00000409", 0);
    ahkl[1] = LoadKeyboardLayoutW(L"00000411", 0);
    ok(ahkl[0] && ahkl[1], "LoadKeyboardLayoutW failed\n");

    hWnd = CreateWindowW(L"STATIC", L"currentlanguage", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 200, 100,
                         NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowW failed\n");
    SetForegroundWindow(hWnd);
    SetFocus(hWnd);
    DispatchPending();

    if (GetForegroundWindow() == hWnd)
    {
        for (i = 0; i < _countof(s_Languages); i++)
        {
            ActivateKeyboardLayout(ahkl[i], 0);
            CheckLanguage(pProfiles, s_Languages[i], "foreground process");
            RunChild(s_Languages[i]);
        }

        hThread = CreateThread(NULL, 0, ThreadProc, static_cast<LPVOID>(ahkl), 0, NULL);
        ok(hThread != NULL, "CreateThread failed\n");
        WaitAndDispatch(hThread);
        CloseHandle(hThread);
        CheckLanguage(pProfiles, LayoutLanguage(), "after the second thread");

        ActivateKeyboardLayout(hklOld, 0);
        DispatchPending();
    }
    else
    {
        skip("the window is not in the foreground\n");
    }
    DestroyWindow(hWnd);
    for (i = 0; i < _countof(s_Languages); i++)
    {
        if (!afLoaded[i])
            UnloadKeyboardLayout(ahkl[i]);
    }
    pProfiles->Release();
}

START_TEST(currentlanguage)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    CoInitialize(NULL);
    if (argc >= 3)
        TestBackgroundProcess((LANGID)strtoul(argv[2], NULL, 16));
    else
        TestForegroundProcess();
    CoUninitialize();
}
