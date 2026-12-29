/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the shlwapi functions Windows 11 exports by name at a fixed ordinal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <docobj.h>
#include <intshcut.h>
#include <stdarg.h>

static HMODULE s_hShlwapi;
static WCHAR s_szUnique[64];

template <typename T>
static bool Get(T &fn, PCSTR pszName)
{
    fn = reinterpret_cast<T>(GetProcAddress(s_hShlwapi, pszName));
    if (!fn)
        skip("%s is not exported by name\n", pszName);
    return fn != NULL;
}

static void Test_Ordinals(void)
{
    static const struct { WORD wOrdinal; PCSTR pszName; } Exports[] =
    {
        { 1, "ParseURLA" },
        { 2, "ParseURLW" },
        { 151, "StrCmpNCA" },
        { 152, "StrCmpNCW" },
        { 153, "StrCmpNICA" },
        { 154, "StrCmpNICW" },
        { 163, "IUnknown_QueryStatus" },
        { 164, "IUnknown_Exec" },
        { 168, "ConnectToConnectionPoint" },
        { 172, "IUnknown_GetWindow" },
        { 185, "SHMessageBoxCheckA" },
        { 191, "SHMessageBoxCheckW" },
        { 203, "SHStripMneumonicA" },
        { 204, "SHIsChildOrSelf" },
        { 215, "SHAnsiToUnicode" },
        { 217, "SHUnicodeToAnsi" },
        { 218, "SHUnicodeToAnsiCP" },
        { 225, "SHStripMneumonicW" },
        { 236, "SHPinDllOfCLSID" },
        { 270, "GUIDFromStringW" },
        { 276, "WhichPlatform" },
        { 278, "SHCreateWorkerWindowW" },
        { 280, "SHRegGetIntW" },
        { 281, "SHPackDispParamsV" },
        { 353, "SHFormatDateTimeA" },
        { 354, "SHFormatDateTimeW" },
        { 432, "SHSendMessageBroadcastA" },
        { 433, "SHSendMessageBroadcastW" },
        { 446, "PathFileExistsAndAttributesW" },
        { 462, "UrlFixupW" },
        { 512, "IStream_ReadPidl" },
        { 513, "IStream_WritePidl" },
        { 596, "IStream_ReadStr" },
        { 597, "IStream_WriteStr" },
        { 615, "SHCreateThreadWithHandle" },
        { 630, "SHRegGetBoolValueFromHKCUHKLM" },
    };

    for (UINT i = 0; i < _countof(Exports); i++)
    {
        FARPROC pfnName = GetProcAddress(s_hShlwapi, Exports[i].pszName);
        FARPROC pfnOrdinal = GetProcAddress(s_hShlwapi, MAKEINTRESOURCEA(Exports[i].wOrdinal));

        ok(pfnName != NULL, "%s is not exported by name\n", Exports[i].pszName);
        ok(pfnName == pfnOrdinal, "%s is %p, ordinal %u is %p\n", Exports[i].pszName, pfnName,
           Exports[i].wOrdinal, pfnOrdinal);
    }
}

class CTestObject : public IOleWindow, public IOleCommandTarget
{
public:
    IID m_iid;
    LONG m_cRefs;
    DWORD m_nCmdID;

    CTestObject(REFIID riid) : m_iid(riid), m_cRefs(1), m_nCmdID(0) { }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = NULL;
        if (riid != m_iid)
            return E_NOINTERFACE;
        if (riid == IID_IOleWindow)
            *ppv = static_cast<IOleWindow *>(this);
        else
            *ppv = static_cast<IOleCommandTarget *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_cRefs; }
    STDMETHODIMP_(ULONG) Release() override { return --m_cRefs; }

    STDMETHODIMP GetWindow(HWND *phwnd) override
    {
        *phwnd = (HWND)UlongToHandle(0x1234);
        return S_OK;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL fEnterMode) override { return E_NOTIMPL; }

    STDMETHODIMP QueryStatus(const GUID *pguid, ULONG cCmds, OLECMD *prgCmds, OLECMDTEXT *pText) override
    {
        prgCmds[0].cmdf = cCmds;
        return S_FALSE;
    }
    STDMETHODIMP Exec(const GUID *pguid, DWORD nCmdID, DWORD nOpt, VARIANT *pvaIn, VARIANT *pvaOut) override
    {
        m_nCmdID = nCmdID;
        V_I4(pvaOut) = V_I4(pvaIn) + nOpt;
        return S_FALSE;
    }
};

static void Test_Objects(void)
{
    HRESULT (WINAPI *fnQueryStatus)(IUnknown *, REFGUID, ULONG, OLECMD *, OLECMDTEXT *);
    HRESULT (WINAPI *fnExec)(IUnknown *, REFGUID, DWORD, DWORD, VARIANT *, VARIANT *);
    HRESULT (WINAPI *fnGetWindow)(IUnknown *, HWND *);
    HRESULT (WINAPI *fnConnect)(IUnknown *, REFIID, BOOL, IUnknown *, DWORD *, IConnectionPoint **);
    CTestObject Window(IID_IOleWindow), Target(IID_IOleCommandTarget);
    IUnknown *punkWindow = static_cast<IOleWindow *>(&Window);
    IUnknown *punkTarget = static_cast<IOleCommandTarget *>(&Target);

    if (Get(fnQueryStatus, "IUnknown_QueryStatus"))
    {
        OLECMD Cmd = { 1, 0 };
        ok_hex(fnQueryStatus(NULL, GUID_NULL, 1, &Cmd, NULL), E_FAIL);
        ok_hex(fnQueryStatus(punkWindow, GUID_NULL, 1, &Cmd, NULL), E_NOINTERFACE);
        ok_hex(fnQueryStatus(punkTarget, GUID_NULL, 1, &Cmd, NULL), S_FALSE);
        ok_int(Cmd.cmdf, 1);
    }

    if (Get(fnExec, "IUnknown_Exec"))
    {
        VARIANT In, Out;
        V_VT(&In) = V_VT(&Out) = VT_I4;
        V_I4(&In) = 40;
        V_I4(&Out) = 0;
        ok_hex(fnExec(NULL, GUID_NULL, 7, 2, &In, &Out), E_FAIL);
        ok_hex(fnExec(punkWindow, GUID_NULL, 7, 2, &In, &Out), E_NOINTERFACE);
        ok_hex(fnExec(punkTarget, GUID_NULL, 7, 2, &In, &Out), S_FALSE);
        ok_int(Target.m_nCmdID, 7);
        ok_int(V_I4(&Out), 42);
    }

    if (Get(fnGetWindow, "IUnknown_GetWindow"))
    {
        HWND hWnd = (HWND)UlongToHandle(5);
        ok_hex(fnGetWindow(NULL, &hWnd), E_FAIL);
        ok(hWnd == NULL, "hWnd is %p\n", hWnd);
        hWnd = (HWND)UlongToHandle(5);
        ok_hex(fnGetWindow(punkTarget, &hWnd), E_NOINTERFACE);
        ok(hWnd == NULL, "hWnd is %p\n", hWnd);
        ok_hex(fnGetWindow(punkWindow, &hWnd), S_OK);
        ok(hWnd == (HWND)UlongToHandle(0x1234), "hWnd is %p\n", hWnd);
    }

    if (Get(fnConnect, "ConnectToConnectionPoint"))
    {
        DWORD dwCookie = 7;
        ok_hex(fnConnect(punkTarget, IID_IDispatch, TRUE, NULL, &dwCookie, NULL), E_FAIL);
        ok_hex(fnConnect(NULL, IID_IDispatch, TRUE, punkTarget, &dwCookie, NULL), E_FAIL);
        ok_hex(fnConnect(punkTarget, IID_IDispatch, TRUE, punkTarget, &dwCookie, NULL), E_NOINTERFACE);
        ok_int(dwCookie, 7);
    }

    ok_int(Window.m_cRefs, 1);
    ok_int(Target.m_cRefs, 1);
}

static void Test_Strings(void)
{
    int (WINAPI *fnCmpA)(PCSTR, PCSTR, int);
    int (WINAPI *fnCmpW)(PCWSTR, PCWSTR, int);
    HRESULT (WINAPI *fnParseA)(PCSTR, PARSEDURLA *);
    HRESULT (WINAPI *fnParseW)(PCWSTR, PARSEDURLW *);
    HRESULT (WINAPI *fnFixup)(PCWSTR, PWSTR, DWORD);

    if (Get(fnCmpA, "StrCmpNCA"))
    {
        ok_int(fnCmpA("abc", "abd", 2), 0);
        ok(fnCmpA("ABC", "abc", 3) < 0, "StrCmpNCA ignored the case\n");
    }
    if (Get(fnCmpA, "StrCmpNICA"))
    {
        ok_int(fnCmpA("ABC", "abd", 2), 0);
        ok(fnCmpA("Z", "b", 1) > 0, "StrCmpNICA did not ignore the case\n");
    }
    if (Get(fnCmpW, "StrCmpNCW"))
    {
        ok_int(fnCmpW(L"abc", L"abd", 2), 0);
        ok(fnCmpW(L"ABC", L"abc", 3) < 0, "StrCmpNCW ignored the case\n");
    }
    if (Get(fnCmpW, "StrCmpNICW"))
    {
        ok_int(fnCmpW(L"ABC", L"abd", 2), 0);
        ok(fnCmpW(L"Z", L"b", 1) > 0, "StrCmpNICW did not ignore the case\n");
    }

    if (Get(fnParseA, "ParseURLA"))
    {
        static const char szUrl[] = "http://www.x.org/a";
        PARSEDURLA Url = { sizeof(Url) };
        ok_hex(fnParseA(szUrl, &Url), S_OK);
        ok(Url.pszProtocol == szUrl && Url.cchProtocol == 4, "wrong protocol\n");
        ok(Url.pszSuffix == szUrl + 5 && Url.cchSuffix == 13, "wrong suffix\n");
        ok_int(Url.nScheme, URL_SCHEME_HTTP);
        ok_hex(fnParseA("foo", &Url), URL_E_INVALID_SYNTAX);
    }
    if (Get(fnParseW, "ParseURLW"))
    {
        static const WCHAR szUrl[] = L"http://www.x.org/a";
        PARSEDURLW Url = { sizeof(Url) };
        ok_hex(fnParseW(szUrl, &Url), S_OK);
        ok(Url.pszProtocol == szUrl && Url.cchProtocol == 4, "wrong protocol\n");
        ok(Url.pszSuffix == szUrl + 5 && Url.cchSuffix == 13, "wrong suffix\n");
        ok_int(Url.nScheme, URL_SCHEME_HTTP);
        ok_hex(fnParseW(L"foo", &Url), URL_E_INVALID_SYNTAX);
    }

    if (Get(fnFixup, "UrlFixupW"))
    {
        WCHAR szUrl[40];
        ok_hex(fnFixup(L"http:/www.x.org", szUrl, _countof(szUrl)), S_OK);
        ok_wstr(szUrl, L"http://www.x.org");
        ok_hex(fnFixup(L"www.x.org", szUrl, _countof(szUrl)), S_FALSE);
    }
}

static void Test_StripMnemonic(void)
{
    static const struct { PCSTR pszIn, pszA; PCWSTR pszW; char ch; } Cases[] =
    {
        { "&File", "File", L"File", 'F' },
        { "Plain", "Plain", L"Plain", 'P' },
        { "", "", L"", 0 },
        { "&", "&", L"&", '&' },
        { "File&", "File&", L"File&", 'F' },
        { "Fi&&le", "Fi&le", L"Fi&le", 'F' },
        { "a&b&c", "abc", L"abc", 'c' },
        { "a&&&b", "a&b", L"a&b", 'b' },
        { "&&x&y", "&xy", L"&xy", 'y' },
        { "&x&", "x&", L"x&", 'x' },
        { "Open (&O)...", "Open (O)...", L"Open...", 'O' },
        { "a  (&b)", "a  (b)", L"a", 'b' },
        { "a (&b) (&c)d", "a (b) (c)d", L"ad", 'c' },
        { "(&&)", "(&)", L"(&)", '(' },
        { "(&FG)", "(FG)", L"(FG)", 'F' },
        { "(&F", "(F", L"(F", 'F' },
    };
    char (WINAPI *fnA)(PSTR);
    WCHAR (WINAPI *fnW)(PWSTR);
    bool bA = Get(fnA, "SHStripMneumonicA"), bW = Get(fnW, "SHStripMneumonicW");

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        char szA[20], chA;
        WCHAR szW[20], chW;

        lstrcpyA(szA, Cases[i].pszIn);
        MultiByteToWideChar(CP_ACP, 0, Cases[i].pszIn, -1, szW, _countof(szW));
        if (bA)
        {
            chA = fnA(szA);
            ok(chA == Cases[i].ch && !lstrcmpA(szA, Cases[i].pszA), "A(\"%s\") is '%c' \"%s\"\n",
               Cases[i].pszIn, chA, szA);
        }
        if (bW)
        {
            chW = fnW(szW);
            ok(chW == Cases[i].ch && !lstrcmpW(szW, Cases[i].pszW), "W(\"%s\") is '%C' \"%S\"\n",
               Cases[i].pszIn, chW, szW);
        }
    }
}

static void Test_Conversions(void)
{
    DWORD (WINAPI *fnToUnicode)(PCSTR, PWSTR, int);
    int (WINAPI *fnToAnsi)(PCWSTR, PSTR, int);
    int (WINAPI *fnToAnsiCP)(UINT, PCWSTR, PSTR, int);
    WCHAR szW[8];
    char szA[8];

    if (Get(fnToUnicode, "SHAnsiToUnicode"))
    {
        static const struct { PCSTR pszIn; int cch, ret; PCWSTR pszOut; } Cases[] =
        {
            { "abc", 7, 4, L"abc" }, { "abc", 4, 4, L"abc" }, { "abc", 3, 3, L"ab" }, { "abc", 1, 1, L"" },
            { "abc", 0, 0, L"#######" }, { "abc", -1, 0, L"" }, { "", 7, 1, L"" }, { NULL, 7, 1, L"" },
        };
        for (UINT i = 0; i < _countof(Cases); i++)
        {
            lstrcpyW(szW, L"#######");
            int ret = fnToUnicode(Cases[i].pszIn, szW, Cases[i].cch);
            szW[7] = 0;
            ok(ret == Cases[i].ret && !lstrcmpW(szW, Cases[i].pszOut), "%u: %d \"%S\"\n", i, ret, szW);
        }
        ok_int(fnToUnicode("abc", NULL, 0), 0);
    }

    if (Get(fnToAnsi, "SHUnicodeToAnsi"))
    {
        static const struct { PCWSTR pszIn; int cch, ret; PCSTR pszOut; } Cases[] =
        {
            { L"abc", 7, 4, "abc" }, { L"abc", 4, 4, "abc" }, { L"abc", 3, 3, "ab" }, { L"abc", 1, 1, "" },
            { L"abc", 0, 0, "#######" }, { L"", 7, 1, "" }, { NULL, 7, 1, "" },
        };
        for (UINT i = 0; i < _countof(Cases); i++)
        {
            lstrcpyA(szA, "#######");
            int ret = fnToAnsi(Cases[i].pszIn, szA, Cases[i].cch);
            szA[7] = 0;
            ok(ret == Cases[i].ret && !lstrcmpA(szA, Cases[i].pszOut), "%u: %d \"%s\"\n", i, ret, szA);
        }
    }

    if (Get(fnToAnsiCP, "SHUnicodeToAnsiCP"))
    {
        static const char szUtf8[] = "\xC3\xA9t\xC3\xA9";
        for (int cch = 1; cch < 8; cch++)
        {
            int cchExpected = min(cch, (int)sizeof(szUtf8));
            memset(szA, '#', sizeof(szA));
            int ret = fnToAnsiCP(CP_UTF8, L"\x00E9t\x00E9", szA, cch);
            ok(ret == cchExpected, "%d bytes: returned %d\n", cch, ret);
            ok(!memcmp(szA, szUtf8, cchExpected - 1) && !szA[cchExpected - 1] && szA[cchExpected] == '#',
               "%d bytes: wrong string\n", cch);
        }
        lstrcpyA(szA, "#######");
        ok_int(fnToAnsiCP(CP_ACP, L"abc", szA, -1), 0);
        ok_str(szA, "");
    }

    /* The size is in bytes, and a multibyte character can be cut in two */
    static const WCHAR szDate[] = L"2024\x5E74" L"3\x6708" L"5\x65E5 14:07";
    static const UINT CodePages[] = { CP_ACP, 932, CP_UTF8 };
    for (UINT i = 0; i < _countof(CodePages); i++)
    {
        char szFull[50], szBuffer[50];
        int cbFull = WideCharToMultiByte(CodePages[i], 0, szDate, -1, szFull, sizeof(szFull), NULL, NULL);

        if (!cbFull)
        {
            skip("code page %u is not installed\n", CodePages[i]);
            continue;
        }
        for (int cb = 1; cb <= cbFull + 1; cb++)
        {
            int cbExpected = min(cb, cbFull);
            if (fnToAnsiCP)
            {
                memset(szBuffer, '#', sizeof(szBuffer));
                int ret = fnToAnsiCP(CodePages[i], szDate, szBuffer, cb);
                ok(ret == cbExpected, "code page %u, %d bytes: returned %d\n", CodePages[i], cb, ret);
                ok(!memcmp(szBuffer, szFull, cbExpected - 1) && !szBuffer[cbExpected - 1] && szBuffer[cb] == '#',
                   "code page %u, %d bytes: wrong string\n", CodePages[i], cb);
            }
            if (fnToAnsi && CodePages[i] == CP_ACP)
            {
                memset(szBuffer, '#', sizeof(szBuffer));
                int ret = fnToAnsi(szDate, szBuffer, cb);
                ok(ret == cbExpected, "%d bytes: returned %d\n", cb, ret);
                ok(!memcmp(szBuffer, szFull, cbExpected - 1) && !szBuffer[cbExpected - 1] && szBuffer[cb] == '#',
                   "%d bytes: wrong string\n", cb);
            }
        }
    }
}

static void Test_Guid(void)
{
    /* Fields are stored on the way: a failure leaves the first cbStored bytes of the GUID */
    static const struct { PCWSTR psz; BOOL ret; UINT cbStored; } Cases[] =
    {
        { L"{00021401-0000-0000-C000-000000000046}", TRUE, 16 },
        { L"{00021401-0000-0000-c000-000000000046}", TRUE, 16 },
        { L"{00021401-0000-0000-C000-000000000046}x", TRUE, 16 },
        { L"{00021401-0000-0000-C000-000000000046} and more text", TRUE, 16 },
        { L" {00021401-0000-0000-C000-000000000046}", FALSE, 0 },
        { L"00021401-0000-0000-C000-000000000046", FALSE, 0 },
        { L"", FALSE, 0 },
        { L"{", FALSE, 0 },
        { L"Shell.Application", FALSE, 0 },
        { L"{ 0021401-0000-0000-C000-000000000046}", FALSE, 0 },
        { L"{+0021401-0000-0000-C000-000000000046}", FALSE, 0 },
        { L"{0x021401-0000-0000-C000-000000000046}", FALSE, 0 },
        { L"{0002140", FALSE, 0 },
        { L"{00021401", FALSE, 4 },
        { L"{00021401x0000-0000-C000-000000000046}", FALSE, 4 },
        { L"{00021401-", FALSE, 4 },
        { L"{00021401-0000", FALSE, 4 },
        { L"{00021401-0000-", FALSE, 6 },
        { L"{00021401-0000-0000", FALSE, 6 },
        { L"{00021401-0000-0000-", FALSE, 8 },
        { L"{00021401-0000-0000-C0", FALSE, 9 },
        { L"{00021401-0000-0000-C000", FALSE, 9 },
        { L"{00021401-0000-0000-C000-", FALSE, 10 },
        { L"{00021401-0000-0000-C000-0000g0000046}", FALSE, 12 },
        { L"{00021401-0000-0000-C000-000000000046", FALSE, 15 },
        { L"{00021401-0000-0000-C000-00000000004g}", FALSE, 15 },
    };
    BOOL (WINAPI *fnFromString)(PCWSTR, GUID *);
    BOOL (WINAPI *fnFromStringA)(PCSTR, GUID *);
    HMODULE (WINAPI *fnPin)(REFCLSID);
    bool bW = Get(fnFromString, "GUIDFromStringW");

    fnFromStringA = reinterpret_cast<decltype(fnFromStringA)>(GetProcAddress(s_hShlwapi, MAKEINTRESOURCEA(269)));
    ok(fnFromStringA != NULL, "ordinal 269 is not exported\n");

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        GUID Expected, guid;
        memset(&Expected, 0x5A, sizeof(Expected));
        memcpy(&Expected, &CLSID_ShellLink, Cases[i].cbStored);

        if (bW)
        {
            memset(&guid, 0x5A, sizeof(guid));
            BOOL ret = fnFromString(Cases[i].psz, &guid);
            ok(ret == Cases[i].ret, "%u: returned %d\n", i, ret);
            ok(guid == Expected, "%u: got %s\n", i, wine_dbgstr_guid(&guid));
        }
        if (fnFromStringA)
        {
            char sz[80];
            WideCharToMultiByte(CP_ACP, 0, Cases[i].psz, -1, sz, sizeof(sz), NULL, NULL);
            memset(&guid, 0x5A, sizeof(guid));
            BOOL ret = fnFromStringA(sz, &guid);
            ok(ret == Cases[i].ret, "%u: A returned %d\n", i, ret);
            ok(guid == Expected, "%u: A got %s\n", i, wine_dbgstr_guid(&guid));
        }
    }

    if (Get(fnPin, "SHPinDllOfCLSID"))
    {
        ok(fnPin(CLSID_ShellLink) != NULL, "the shell link DLL was not loaded\n");
        ok(fnPin(GUID_NULL) == NULL, "GUID_NULL loaded a DLL\n");
    }
}

static UINT s_uMsg;
static UINT s_cMessages;

static LRESULT CALLBACK BroadcastProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == s_uMsg && wParam == 3 && lParam == 4)
        s_cMessages++;
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static void Test_Windows(void)
{
    HWND (WINAPI *fnWorker)(WNDPROC, HWND, DWORD, DWORD, HMENU, LONG_PTR);
    BOOL (WINAPI *fnChild)(HWND, HWND);
    DWORD (WINAPI *fnSend)(UINT, WPARAM, LPARAM);
    WCHAR szClass[20] = L"";

    s_uMsg = RegisterWindowMessageW(s_szUnique);
    if (!Get(fnWorker, "SHCreateWorkerWindowW"))
        return;

    HWND hWnd = fnWorker(BroadcastProc, NULL, WS_EX_TOOLWINDOW, WS_POPUP, NULL, 0x4321);
    HWND hChild = fnWorker(NULL, hWnd, 0, WS_CHILD, (HMENU)UlongToHandle(77), 9);
    ok(hWnd && hChild, "no window: %p %p\n", hWnd, hChild);
    GetClassNameW(hWnd, szClass, _countof(szClass));
    ok_wstr(szClass, L"WorkerW");
    ok_int((int)GetWindowLongPtrW(hWnd, 0), 0x4321);
    ok(GetWindowLongPtrW(hWnd, GWLP_WNDPROC) == (LONG_PTR)BroadcastProc, "wrong window procedure\n");
    ok_int(GetDlgCtrlID(hChild), 77);
    ok(GetParent(hChild) == hWnd, "wrong parent\n");

    if (Get(fnChild, "SHIsChildOrSelf"))
    {
        ok_int(fnChild(hWnd, hChild), S_OK);
        ok_int(fnChild(hWnd, hWnd), S_OK);
        ok_int(fnChild(hChild, hWnd), S_FALSE);
        ok_int(fnChild(NULL, hWnd), S_FALSE);
    }
    if (Get(fnSend, "SHSendMessageBroadcastA"))
    {
        s_cMessages = 0;
        fnSend(s_uMsg, 3, 4);
        ok_int(s_cMessages, 1);
    }
    if (Get(fnSend, "SHSendMessageBroadcastW"))
    {
        s_cMessages = 0;
        fnSend(s_uMsg, 3, 4);
        ok_int(s_cMessages, 1);
    }
    DestroyWindow(hWnd);
}

static bool SetValue(HKEY hKey, PCWSTR pszName, DWORD dwType, const void *pvData, DWORD cbData)
{
    LONG lError = RegSetValueExW(hKey, pszName, 0, dwType, (const BYTE *)pvData, cbData);
    ok(lError == ERROR_SUCCESS, "writing a value of type %lu returned %ld\n", dwType, lError);
    return lError == ERROR_SUCCESS;
}

static void Test_Registry(void)
{
    static const struct { PCWSTR psz; BOOL ret; } Bools[] =
    {
        { L"1", TRUE }, { L"YES", TRUE }, { L"yes", TRUE }, { L"True", TRUE },
        { L"0", FALSE }, { L"no", FALSE }, { L"FALSE", FALSE },
        { L"", 5 }, { L"y", 5 }, { L"2", 5 }, { L"01", 5 }, { L" 1", 5 }, { L"yes ", 5 },
        { L"yesyesyesyesyesyesyesyesyesyesyes", 5 },
    };
    static const struct { PCWSTR psz; int ret; } Ints[] =
    {
        { L"17", 17 }, { L"12z", 12 }, { L"0x10", 0 }, { L"-5", 99 }, { L"abc", 99 }, { L"", 99 },
    };
    BOOL (WINAPI *fnBool)(PCWSTR, PCWSTR, BOOL);
    int (WINAPI *fnInt)(HKEY, PCWSTR, int);
    ULONGLONG ullValue;
    DWORD dwValue, dwDisposition;
    WCHAR szKey[80];
    HKEY hKey;

    wsprintfW(szKey, L"Software\\%s", s_szUnique);
    LONG lError = RegCreateKeyExW(HKEY_CURRENT_USER, szKey, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, &dwDisposition);
    ok_long(lError, ERROR_SUCCESS);
    if (lError != ERROR_SUCCESS)
        return;
    ok_long(dwDisposition, REG_CREATED_NEW_KEY);
    if (dwDisposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(hKey);
        return;
    }

    if (Get(fnInt, "SHRegGetIntW"))
    {
        for (UINT i = 0; i < _countof(Ints); i++)
        {
            if (!SetValue(hKey, L"v", REG_SZ, Ints[i].psz, (lstrlenW(Ints[i].psz) + 1) * sizeof(WCHAR)))
                continue;
            int ret = fnInt(hKey, L"v", 99);
            ok(ret == Ints[i].ret, "\"%S\": %d\n", Ints[i].psz, ret);
        }
        ok_int(fnInt(hKey, L"missing", 99), 99);
    }

    if (Get(fnBool, "SHRegGetBoolValueFromHKCUHKLM"))
    {
        for (UINT i = 0; i < _countof(Bools); i++)
        {
            if (!SetValue(hKey, L"v", REG_SZ, Bools[i].psz, (lstrlenW(Bools[i].psz) + 1) * sizeof(WCHAR)))
                continue;
            int ret = fnBool(szKey, L"v", 5);
            ok(ret == Bools[i].ret, "\"%S\": %d\n", Bools[i].psz, ret);
        }
        if (SetValue(hKey, L"v", REG_EXPAND_SZ, L"1", sizeof(L"1")))
            ok_int(fnBool(szKey, L"v", 5), TRUE);
        if (SetValue(hKey, L"v", REG_MULTI_SZ, L"1\0", sizeof(L"1\0")))
            ok_int(fnBool(szKey, L"v", 5), 5);
        dwValue = 42;
        if (SetValue(hKey, L"v", REG_DWORD, &dwValue, sizeof(dwValue)))
            ok_int(fnBool(szKey, L"v", 5), TRUE);
        if (SetValue(hKey, L"v", REG_BINARY, &dwValue, sizeof(dwValue)))
            ok_int(fnBool(szKey, L"v", 5), TRUE);
        dwValue = 0;
        if (SetValue(hKey, L"v", REG_BINARY, &dwValue, sizeof(dwValue)))
            ok_int(fnBool(szKey, L"v", 5), FALSE);
        if (SetValue(hKey, L"v", REG_DWORD, &dwValue, sizeof(dwValue)))
            ok_int(fnBool(szKey, L"v", 5), FALSE);
        ullValue = 42;
        if (SetValue(hKey, L"v", REG_QWORD, &ullValue, sizeof(ullValue)))
            ok_int(fnBool(szKey, L"v", 5), TRUE);
        ullValue = 1ULL << 32;
        if (SetValue(hKey, L"v", REG_QWORD, &ullValue, sizeof(ullValue)))
            ok_int(fnBool(szKey, L"v", 5), TRUE);
        ok_int(fnBool(szKey, L"missing", 5), 5);
    }

    RegCloseKey(hKey);
    ok_long(RegDeleteKeyW(HKEY_CURRENT_USER, szKey), ERROR_SUCCESS);
}

static HRESULT WINAPIV PackParams(DISPPARAMS *pParams, VARIANTARG *pArgs, UINT cArgs, ...)
{
    HRESULT (WINAPI *fnPack)(DISPPARAMS *, VARIANTARG *, UINT, va_list);
    HRESULT hr = E_NOTIMPL;
    va_list va;

    if (Get(fnPack, "SHPackDispParamsV"))
    {
        va_start(va, cArgs);
        hr = fnPack(pParams, pArgs, cArgs, va);
        va_end(va);
    }
    return hr;
}

static void Test_PackParams(void)
{
    DISPPARAMS Params;
    VARIANTARG Args[3];
    int iValue = 0;
    HRESULT hr = PackParams(&Params, Args, 3, VT_I4, 11, VT_BOOL, VARIANT_TRUE, VT_BYREF | VT_I4, &iValue);

    if (hr == E_NOTIMPL)
        return;
    ok_hex(hr, S_OK);
    ok(Params.rgvarg == Args && Params.cArgs == 3 && !Params.cNamedArgs && !Params.rgdispidNamedArgs, "wrong DISPPARAMS\n");
    ok(V_VT(&Args[2]) == VT_I4 && V_I4(&Args[2]) == 11, "wrong VT_I4\n");
    ok(V_VT(&Args[1]) == VT_BOOL && V_BOOL(&Args[1]) == VARIANT_TRUE, "wrong VT_BOOL\n");
    ok(V_VT(&Args[0]) == (VT_BYREF | VT_I4) && V_BYREF(&Args[0]) == &iValue, "wrong VT_BYREF\n");
}

static void Test_DateTime(void)
{
    INT (WINAPI *fnW)(const FILETIME *, DWORD *, PWSTR, UINT);
    INT (WINAPI *fnA)(const FILETIME *, DWORD *, PSTR, UINT);
    SYSTEMTIME st = { 2024, 3, 2, 5, 14, 7, 9, 0 };
    static const struct { DWORD dwDate, dwTime, dwFlags; PCWSTR pszSeparator; } Cases[] =
    {
        { DATE_SHORTDATE, TIME_NOSECONDS, FDTF_SHORTDATE | FDTF_SHORTTIME, L" " },
        { DATE_LONGDATE, 0, FDTF_LONGDATE | FDTF_LONGTIME, L", " },
    };
    WCHAR szDate[80], szTime[80], szExpected[164], szBuffer[170];
    char szBufferA[500], szExpectedA[492];
    FILETIME ft;

    SystemTimeToFileTime(&st, &ft);
    LocalFileTimeToFileTime(&ft, &ft);
    FileTimeToSystemTime(&ft, &st);
    SystemTimeToTzSpecificLocalTime(NULL, &st, &st);

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        DWORD dwFlags = Cases[i].dwFlags | FDTF_NOAUTOREADINGORDER;
        int cchDate = GetDateFormatW(LOCALE_USER_DEFAULT, Cases[i].dwDate, &st, NULL, szDate, _countof(szDate)) - 1;
        int cchTime = GetTimeFormatW(LOCALE_USER_DEFAULT, Cases[i].dwTime, &st, NULL, szTime, _countof(szTime)) - 1;
        int cchSeparator = lstrlenW(Cases[i].pszSeparator);
        int cchFull = cchDate + cchSeparator + cchTime;

        if (Get(fnW, "SHFormatDateTimeW"))
        {
            for (int cch = 1; cch <= cchFull + 2; cch++)
            {
                /* Each part is written only when it fits */
                szExpected[0] = 0;
                if (cchDate < cch)
                    lstrcpyW(szExpected, szDate);
                PCWSTR pszSeparator = szExpected[0] ? Cases[i].pszSeparator : L" ";
                if (lstrlenW(szExpected) + lstrlenW(pszSeparator) < cch)
                    lstrcatW(szExpected, pszSeparator);
                if (lstrlenW(szExpected) + cchTime < cch)
                    lstrcatW(szExpected, szTime);

                for (UINT j = 0; j < _countof(szBuffer); j++)
                    szBuffer[j] = L'#';
                int ret = fnW(&ft, &dwFlags, szBuffer + 2, cch);
                bool bInside = szBuffer[0] == L'#' && szBuffer[1] == L'#' && szBuffer[2 + cch] == L'#' &&
                               szBuffer[3 + cch] == L'#';
                szBuffer[2 + cch] = 0;
                ok(bInside, "%u, %d characters: wrote outside the buffer\n", i, cch);
                ok(ret == lstrlenW(szExpected) && !lstrcmpW(szBuffer + 2, szExpected),
                   "%u, %d characters: returned %d \"%S\", expected \"%S\"\n", i, cch, ret, szBuffer + 2, szExpected);
            }
        }

        if (Get(fnA, "SHFormatDateTimeA"))
        {
            lstrcpyW(szExpected, szDate);
            lstrcatW(szExpected, Cases[i].pszSeparator);
            lstrcatW(szExpected, szTime);
            int cbFull = WideCharToMultiByte(CP_ACP, 0, szExpected, -1, szExpectedA, sizeof(szExpectedA), NULL, NULL);
            ok(cbFull > 0, "%u: the date was not converted\n", i);

            /* The whole string is converted, then cut to the size in bytes */
            for (int cb = 1; cbFull && cb <= cbFull + 2; cb++)
            {
                int cbExpected = min(cb, cbFull);
                memset(szBufferA, '#', sizeof(szBufferA));
                int ret = fnA(&ft, &dwFlags, szBufferA + 2, cb);
                ok(szBufferA[0] == '#' && szBufferA[1] == '#' && szBufferA[2 + cb] == '#' && szBufferA[3 + cb] == '#',
                   "%u, %d bytes: A wrote outside the buffer\n", i, cb);
                ok(ret == cbExpected, "%u, %d bytes: A returned %d, expected %d\n", i, cb, ret, cbExpected);
                ok(!memcmp(szBufferA + 2, szExpectedA, cbExpected - 1) && !szBufferA[2 + cbExpected - 1],
                   "%u, %d bytes: wrong string from A\n", i, cb);
            }
        }
    }
}

static void Test_Misc(void)
{
    BOOL (WINAPI *fnAttributes)(PCWSTR, DWORD *);
    UINT (WINAPI *fnPlatform)(void);
    int (WINAPI *fnCheckA)(HWND, PCSTR, PCSTR, UINT, int, PCSTR);
    int (WINAPI *fnCheckW)(HWND, PCWSTR, PCWSTR, UINT, int, PCWSTR);
    static const WCHAR szDialogs[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DontShowMeThisDialogAgain";
    WCHAR szPath[MAX_PATH];
    char szUniqueA[_countof(s_szUnique)];
    DWORD dwDisposition, cSubKeys, cValues;
    HKEY hKey;

    if (Get(fnAttributes, "PathFileExistsAndAttributesW"))
    {
        DWORD dwAttributes = 0;
        GetWindowsDirectoryW(szPath, _countof(szPath));
        ok_int(fnAttributes(szPath, &dwAttributes), TRUE);
        ok(dwAttributes != INVALID_FILE_ATTRIBUTES && (dwAttributes & FILE_ATTRIBUTE_DIRECTORY),
           "attributes 0x%lx\n", dwAttributes);
        lstrcatW(szPath, L"\\missing file");
        ok_int(fnAttributes(szPath, &dwAttributes), FALSE);
        ok_hex(dwAttributes, INVALID_FILE_ATTRIBUTES);
        dwAttributes = 0;
        ok_int(fnAttributes(NULL, &dwAttributes), FALSE);
        ok_hex(dwAttributes, INVALID_FILE_ATTRIBUTES);
    }

    if (Get(fnPlatform, "WhichPlatform"))
        ok_int(fnPlatform(), 2);

    /* A stored "no" makes the message box return its default answer without being shown */
    if (Get(fnCheckA, "SHMessageBoxCheckA") && Get(fnCheckW, "SHMessageBoxCheckW"))
    {
        LONG lError = RegCreateKeyExW(HKEY_CURRENT_USER, szDialogs, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, &dwDisposition);
        ok_long(lError, ERROR_SUCCESS);
        if (lError != ERROR_SUCCESS)
            return;

        if (SetValue(hKey, s_szUnique, REG_SZ, L"no", sizeof(L"no")))
        {
            WideCharToMultiByte(CP_ACP, 0, s_szUnique, -1, szUniqueA, sizeof(szUniqueA), NULL, NULL);
            ok_int(fnCheckA(NULL, "text", "title", MB_OK, 1234, szUniqueA), 1234);
            ok_int(fnCheckW(NULL, L"text", L"title", MB_OK, 1235, s_szUnique), 1235);
            ok_long(RegDeleteValueW(hKey, s_szUnique), ERROR_SUCCESS);
        }

        bool bEmpty = !RegQueryInfoKeyW(hKey, NULL, NULL, NULL, &cSubKeys, NULL, NULL, &cValues, NULL, NULL, NULL, NULL) &&
                      !cSubKeys && !cValues;
        RegCloseKey(hKey);
        if (dwDisposition == REG_CREATED_NEW_KEY && bEmpty)
            RegDeleteKeyW(HKEY_CURRENT_USER, szDialogs);
    }
}

static DWORD WINAPI ThreadProc(void *pData)
{
    return PtrToUlong(pData);
}

static void Test_StreamsAndThreads(void)
{
    HRESULT (WINAPI *fnWriteStr)(IStream *, PCWSTR);
    HRESULT (WINAPI *fnReadStr)(IStream *, PWSTR *);
    HRESULT (WINAPI *fnWritePidl)(IStream *, LPCITEMIDLIST);
    HRESULT (WINAPI *fnReadPidl)(IStream *, LPITEMIDLIST *);
    BOOL (WINAPI *fnThread)(LPTHREAD_START_ROUTINE, void *, DWORD, LPTHREAD_START_ROUTINE, HANDLE *);
    static const BYTE Pidl[] = { 5, 0, 1, 2, 3, 0, 0 };
    LARGE_INTEGER Zero = { { 0 } };
    IStream *pStream = SHCreateMemStream(NULL, 0);

    if (Get(fnWriteStr, "IStream_WriteStr") && Get(fnReadStr, "IStream_ReadStr"))
    {
        PWSTR psz = NULL;
        ok_hex(fnWriteStr(pStream, L"abc"), S_OK);
        pStream->Seek(Zero, STREAM_SEEK_SET, NULL);
        ok_hex(fnReadStr(pStream, &psz), S_OK);
        ok(psz && !lstrcmpW(psz, L"abc"), "read \"%S\"\n", psz);
        CoTaskMemFree(psz);
    }

    pStream->Seek(Zero, STREAM_SEEK_SET, NULL);
    if (Get(fnWritePidl, "IStream_WritePidl") && Get(fnReadPidl, "IStream_ReadPidl"))
    {
        LPITEMIDLIST pidl = NULL;
        ok_hex(fnWritePidl(pStream, (LPCITEMIDLIST)Pidl), S_OK);
        pStream->Seek(Zero, STREAM_SEEK_SET, NULL);
        ok_hex(fnReadPidl(pStream, &pidl), S_OK);
        ok(pidl && !memcmp(pidl, Pidl, sizeof(Pidl)), "wrong item ID list\n");
        CoTaskMemFree(pidl);
    }
    pStream->Release();

    if (Get(fnThread, "SHCreateThreadWithHandle"))
    {
        HANDLE hThread = NULL;
        DWORD dwCode = 0;
        ok_int(fnThread(ThreadProc, UlongToPtr(0x1234), 0, NULL, &hThread), TRUE);
        ok(hThread != NULL, "no thread handle\n");
        WaitForSingleObject(hThread, INFINITE);
        GetExitCodeThread(hThread, &dwCode);
        ok_hex(dwCode, 0x1234);
        CloseHandle(hThread);
    }
}

START_TEST(NamedExports)
{
    HRESULT hr = CoInitialize(NULL);
    GUID guid;

    /* Names of this run only, in the registry and for the window message */
    HRESULT hrGuid = CoCreateGuid(&guid);
    ok_hex(hrGuid, S_OK);
    if (FAILED(hrGuid))
        return;
    lstrcpyW(s_szUnique, L"NamedExports");
    StringFromGUID2(guid, s_szUnique + lstrlenW(s_szUnique), _countof(s_szUnique) - lstrlenW(s_szUnique));

    s_hShlwapi = GetModuleHandleW(L"shlwapi.dll");
    Test_Ordinals();
    Test_Strings();
    Test_StripMnemonic();
    Test_Conversions();
    Test_Guid();
    Test_Objects();
    Test_Windows();
    Test_Registry();
    Test_PackParams();
    Test_DateTime();
    Test_Misc();
    Test_StreamsAndThreads();
    if (SUCCEEDED(hr))
        CoUninitialize();
}
