/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the imm32 exports that have no documentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <ole2.h>
#include <imm.h>
#include <immdev.h>
#include <ime.h>
#include <apitest.h>

#define EXPORT(n) ((void *)GetProcAddress(GetModuleHandleW(L"imm32.dll"), n))

static void TestCodePages(void)
{
    static const struct
    {
        LANGID Language;
        UINT CodePage;
    } Tests[] =
    {
        { 0x409, 1252 }, { 0x411, 932 }, { 0x412, 949 }, { 0x804, 936 }, { 0x404, 950 }, { 0x419, 1251 },
        { 0x408, 1253 }, { 0x401, 1256 }, { 0x40d, 1255 }, { 0x41e, 874 }, { 0x439, 65001 }, { 0x42a, 1258 }
    };
    UINT (WINAPI *LayoutCodePage)(LANGID) = EXPORT("GetKeyboardLayoutCP");
    DWORD Default = 0;
    UINT i;

    ok(LayoutCodePage != NULL, "GetKeyboardLayoutCP is missing\n");
    if (!LayoutCodePage)
        return;
    for (i = 0; i < _countof(Tests); i++)
        ok(LayoutCodePage(Tests[i].Language) == Tests[i].CodePage, "0x%x: code page %u, expected %u\n",
           Tests[i].Language, LayoutCodePage(Tests[i].Language), Tests[i].CodePage);
    GetLocaleInfoW(LOCALE_NEUTRAL, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER, (WCHAR *)&Default,
                   sizeof(Default) / sizeof(WCHAR));
    ok_int(LayoutCodePage(0), Default);
    ok_int(LayoutCodePage(0xffff), 0);
}

static void TestComponents(void)
{
    HIMCC Component = ImmCreateIMCC(1);

    ok_long(ImmGetIMCCSize(Component), 4);
    Component = ImmReSizeIMCC(Component, 2);
    ok_long(ImmGetIMCCSize(Component), 2);
    ok(ImmLockIMCC(Component) != NULL, "ImmLockIMCC failed\n");
    ok_long(ImmGetIMCCLockCount(Component), 1);
    ImmUnlockIMCC(Component);
    ok_long(ImmGetIMCCLockCount(Component), 0);
    ImmDestroyIMCC(Component);
}

static void TestUnsupported(void)
{
    static const char *const One[] = { "ImmIMPQueryIMEA", "ImmIMPQueryIMEW", "ImmWINNLSGetEnableStatus" };
    static const char *const Two[] =
    {
        "ImmIMPGetIMEA", "ImmIMPGetIMEW", "ImmIMPSetIMEA", "ImmIMPSetIMEW", "ImmWINNLSEnableIME"
    };
    BOOL (WINAPI *Function1)(void *);
    BOOL (WINAPI *Function2)(HWND, void *);
    LRESULT (WINAPI *Send)(HWND, LPARAM) = EXPORT("ImmSendIMEMessageExW");
    IMESTRUCT *Message;
    HGLOBAL Memory;
    UINT i;

    for (i = 0; i < _countof(One); i++)
    {
        Function1 = EXPORT(One[i]);
        ok(Function1 != NULL, "%s is missing\n", One[i]);
        SetLastError(0xbeef);
        ok(Function1 && !Function1(NULL) && GetLastError() == ERROR_CALL_NOT_IMPLEMENTED, "%s: error %lu\n", One[i],
           GetLastError());
    }
    for (i = 0; i < _countof(Two); i++)
    {
        Function2 = EXPORT(Two[i]);
        ok(Function2 != NULL, "%s is missing\n", Two[i]);
        SetLastError(0xbeef);
        ok(Function2 && !Function2(NULL, NULL) && GetLastError() == ERROR_CALL_NOT_IMPLEMENTED, "%s: error %lu\n",
           Two[i], GetLastError());
    }

    ok(Send != NULL, "ImmSendIMEMessageExW is missing\n");
    Memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT | GMEM_SHARE, sizeof(IMESTRUCT));
    if (Send)
    {
        ok_long((LONG)Send(NULL, (LPARAM)Memory), 0);
        Message = GlobalLock(Memory);
        ok_long((LONG)Message->wParam, IME_RS_INVALID);
        GlobalUnlock(Memory);
    }
    GlobalFree(Memory);
}

static void TestTextServices(HIMC Context)
{
    void (WINAPI *Enter)(void) = EXPORT("CtfImmEnterCoInitCountSkipMode");
    BOOL (WINAPI *Leave)(void) = EXPORT("CtfImmLeaveCoInitCountSkipMode");
    BOOL (WINAPI *Generate)(HIMC, BOOL) = EXPORT("CtfImmGenerateMessage");
    BOOL (WINAPI *GuidMap)(HIMC) = EXPORT("CtfImmIsGuidMapEnable");
    HRESULT (WINAPI *GuidAtom)(HIMC, BYTE, DWORD *) = EXPORT("CtfImmGetGuidAtom");
    UINT (WINAPI *FileName)(WCHAR *, UINT) = EXPORT("CtfImmGetIMEFileName");
    BOOL (WINAPI *ComStarted)(void) = EXPORT("CtfImmIsComStartedInThread");
    void (WINAPI *Uninitialize)(void) = EXPORT("CtfImmCoUninitialize");
    BOOL (WINAPI *SetActive)(HWND, HIMC, BOOL) = EXPORT("ImmSetActiveContext");
    APTTYPEQUALIFIER Qualifier;
    WCHAR Name[MAX_PATH], Short[4];
    APTTYPE Type;
    DWORD Atom = 5;

    ok(Enter && Leave && Generate && GuidMap && GuidAtom && FileName && ComStarted && Uninitialize && SetActive,
       "an export is missing\n");
    if (!Enter || !Leave || !Generate || !GuidMap || !GuidAtom || !FileName || !ComStarted || !Uninitialize ||
        !SetActive)
        return;

    Enter();
    ok_int(Leave(), FALSE);

    ok_int(Generate(Context, TRUE), TRUE);
    SetLastError(0xbeef);
    ok_int(Generate((HIMC)0x1234, TRUE), FALSE);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());
    ok_int(GuidMap(Context), FALSE);
    SetLastError(0xbeef);
    ok_int(GuidMap(NULL), FALSE);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());
    ok_long(GuidAtom(Context, 0, &Atom), E_FAIL);
    ok_long(Atom, 0);

    ok(FileName(Name, _countof(Name)) == wcslen(Name) && Name[0], "file name %ls\n", Name);
    ok_int(FileName(Short, _countof(Short)), 3);
    ok(!wcsncmp(Short, Name, 3) && !Short[3], "short file name %ls\n", Short);

    ok(SetActive(NULL, NULL, TRUE), "ImmSetActiveContext failed\n");
    ok_int(ComStarted(), TRUE);
    ok_int(Leave(), FALSE);
    Enter();
    Enter();
    ok_int(Leave(), TRUE);
    ok_int(Leave(), TRUE);
    ok_int(Leave(), FALSE);
    ok_long(CoGetApartmentType(&Type, &Qualifier), S_OK);
    Uninitialize();
    ok_int(ComStarted(), FALSE);
    ok_long(CoGetApartmentType(&Type, &Qualifier), CO_E_NOTINITIALIZED);
}

static void TestConsole(HWND Window)
{
    DWORD (WINAPI *Call)(HWND, UINT, WPARAM, LPARAM, UINT *) = EXPORT("ImmCallImeConsoleIME");
    BOOL (WINAPI *SetActive)(HWND, BOOL) = EXPORT("ImmSetActiveContextConsoleIME");
    UINT VirtualKey = 0x5555;

    ok(Call && SetActive, "an export is missing\n");
    if (!Call || !SetActive)
        return;
    ok_long(Call(Window, WM_CHAR, 'A', 1, &VirtualKey), 0);
    ok_long(VirtualKey, 0x5555);
    ok_long(Call(Window, WM_KEYDOWN, 'A', 1, &VirtualKey), 0);
    ok_long(VirtualKey, 'A');
    ok_int(SetActive(Window, TRUE), TRUE);
    SetLastError(0xbeef);
    ok_int(SetActive((HWND)0x1234, TRUE), FALSE);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());
}

static void TestDefaultWindow(HWND Window)
{
    ok(ImmGetDefaultIMEWnd(Window) != NULL, "the window has no default IME window\n");
    ok(ImmGetDefaultIMEWnd(NULL) == ImmGetDefaultIMEWnd(Window), "the thread has another default IME window\n");
}

static void TestHotKeys(void)
{
    BOOL (WINAPI *Set)(DWORD, UINT, UINT, HKL) = EXPORT("ImmSetHotKey");
    BOOL (WINAPI *Get)(DWORD, UINT *, UINT *, HKL *) = EXPORT("ImmGetHotKey");
    UINT Modifiers = 0, VirtualKey = 0;
    HKL Layout = NULL;

    ok(Set && Get, "an export is missing\n");
    if (!Set || !Get)
        return;
    ok(Get(IME_CHOTKEY_IME_NONIME_TOGGLE, &Modifiers, &VirtualKey, &Layout), "ImmGetHotKey failed\n");
    ok(VirtualKey == VK_SPACE && (Modifiers & MOD_CONTROL), "hot key 0x%x 0x%x\n", Modifiers, VirtualKey);
    SetLastError(0xbeef);
    ok(!Get(IME_CHOTKEY_IME_NONIME_TOGGLE + 0x0f, &Modifiers, &VirtualKey, &Layout), "an unset key exists\n");
    ok(GetLastError() == ERROR_HOTKEY_NOT_REGISTERED, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(!Set(IME_CHOTKEY_IME_NONIME_TOGGLE + 0x0f, 0, 0, NULL), "an unset key was removed\n");
    ok(GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(!Set(IME_CHOTKEY_IME_NONIME_TOGGLE + 0x0f, MOD_CONTROL, 'J', NULL), "a key without a side was set\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
}

START_TEST(PrivateImmExports)
{
    HWND Window = CreateWindowW(L"EDIT", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 50, NULL, NULL, NULL, NULL);
    HIMC Context = ImmGetContext(Window);

    ok(Window != NULL && Context != NULL, "there is no window with an input context\n");
    TestDefaultWindow(Window);
    TestCodePages();
    TestComponents();
    TestUnsupported();
    TestTextServices(Context);
    TestConsole(Window);
    TestHotKeys();
    ImmReleaseContext(Window, Context);
    DestroyWindow(Window);
}
