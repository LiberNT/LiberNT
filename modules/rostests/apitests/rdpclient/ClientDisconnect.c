/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the message the Remote Desktop client shows when a connection ends with an error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <freerdp/error.h>
#include <ole2.h>
#include "dialog.h"
#include "disconnect.h"
#include "resource.h"

#define TEST_HOST L"rdpclient-test.invalid"

typedef struct CODE_CASE
{
    UINT32 Error;
    BOOL Connected;
    BOOL Show;
    UINT Reason;
    UINT Extended;
} CODE_CASE;

static const CODE_CASE CodeCases[] =
{
    { FREERDP_ERROR_SUCCESS, FALSE, FALSE, 0, 0 },
    { FREERDP_ERROR_SUCCESS, TRUE, FALSE, 0, 0 },
    { FREERDP_ERROR_CONNECT_CANCELLED, FALSE, FALSE, 0, 0 },
    { FREERDP_ERROR_AUTHENTICATION_FAILED, FALSE, FALSE, 0, 0 },
    { FREERDP_ERROR_TLS_CONNECT_FAILED, FALSE, FALSE, 0, 0 },
    { FREERDP_ERROR_RPC_INITIATED_DISCONNECT_BY_USER, TRUE, FALSE, 0, 0 },
    { FREERDP_ERROR_LOGOFF_BY_USER, TRUE, FALSE, 0, 0 },
    { FREERDP_ERROR_LOGOFF_BY_USER, FALSE, FALSE, 0, 0 },
    { FREERDP_ERROR_RPC_INITIATED_DISCONNECT, TRUE, TRUE, 0x904, 0x1 },
    { MAKE_FREERDP_ERROR(ERRINFO, 0xF), TRUE, TRUE, 0x904, 0xF },
    { MAKE_FREERDP_ERROR(ERRINFO, 0xF), FALSE, TRUE, 0x904, 0xF },
    { MAKE_FREERDP_ERROR(ERRINFO, 0x10F3), TRUE, TRUE, 0x904, 0x10F3 },
    { FREERDP_ERROR_DNS_NAME_NOT_FOUND, FALSE, TRUE, 0x104, 0 },
    { FREERDP_ERROR_DNS_ERROR, FALSE, TRUE, 0x104, 0 },
    { FREERDP_ERROR_CONNECT_TRANSPORT_FAILED, FALSE, TRUE, 0x204, 0 },
    { FREERDP_ERROR_CONNECT_FAILED, FALSE, TRUE, 0x204, 0 },
    { FREERDP_ERROR_CONNECT_TRANSPORT_FAILED, TRUE, TRUE, 0x904, 0 },
    { FREERDP_ERROR_CONNECT_FAILED, TRUE, TRUE, 0x904, 0 },
};

static void TestCodes(void)
{
    RDPCLIENT_DISCONNECT disconnect;
    UINT i;
    BOOL show;

    for (i = 0; i < ARRAYSIZE(CodeCases); ++i)
    {
        memset(&disconnect, 0xcc, sizeof(disconnect));
        show = RdpClientDisconnectCode(CodeCases[i].Error, CodeCases[i].Connected, &disconnect);
        ok(show == CodeCases[i].Show, "case %u: show %d\n", i, show);
        ok(disconnect.Reason == CodeCases[i].Reason, "case %u: reason 0x%x\n", i, disconnect.Reason);
        ok(disconnect.Extended == CodeCases[i].Extended, "case %u: extended 0x%x\n", i, disconnect.Extended);
    }
}

static void SetCode(RDPCLIENT_DISCONNECT *disconnect, UINT reason, UINT extended, const WCHAR *host)
{
    ZeroMemory(disconnect, sizeof(*disconnect));
    disconnect->Reason = reason;
    disconnect->Extended = extended;
    wcscpy(disconnect->Host, host);
}

static void TestTexts(HINSTANCE instance)
{
    RDPCLIENT_DISCONNECT disconnect;
    WCHAR text[2048], other[2048], expected[256];
    LANGID language = PRIMARYLANGID(GetUserDefaultUILanguage());

    SetCode(&disconnect, 0x104, 0, TEST_HOST);
    ok(RdpClientDisconnectText(instance, &disconnect, text, ARRAYSIZE(text)), "no text for reason 0x104\n");
    ok(wcsstr(text, L"\"" TEST_HOST L"\"") && wcsstr(wcsstr(text, TEST_HOST) + 1, L"\"" TEST_HOST L"\""),
       "the host is not named twice: '%S'\n", text);

    SetCode(&disconnect, 0x904, 0x1234, L"");
    ok(RdpClientDisconnectText(instance, &disconnect, text, ARRAYSIZE(text)), "no text for code 0x1234\n");
    ok(wcsstr(text, L"0x1234") != NULL, "the protocol code is missing: '%S'\n", text);

    SetCode(&disconnect, 0x904, 0xF, L"");
    ok(RdpClientDisconnectText(instance, &disconnect, text, ARRAYSIZE(text)), "no text for code 0xF\n");
    SetCode(&disconnect, 0x904, 0, L"");
    ok(RdpClientDisconnectText(instance, &disconnect, other, ARRAYSIZE(other)), "no text for reason 0x904\n");
    ok(!wcscmp(text, other), "code 0xF does not fall back to the text of reason 0x904\n");

    SetCode(&disconnect, 0x904, 0x8000, L"");
    ok(RdpClientDisconnectText(instance, &disconnect, text, ARRAYSIZE(text)), "no text for code 0x8000\n");
    ok(!wcscmp(text, other), "code 0x8000 does not fall back to the text of reason 0x904\n");

    SetCode(&disconnect, 0x3, 0, L"");
    ok(!RdpClientDisconnectText(instance, &disconnect, text, ARRAYSIZE(text)), "a text for reason 0x3\n");
    SetCode(&disconnect, 0x904, 0, L"");
    ok(!RdpClientDisconnectText(instance, &disconnect, text, 8), "a truncated text was returned\n");

    SetCode(&disconnect, 0x204, 0, L"");
    disconnect.Time.wYear = 2027;
    disconnect.Time.wMonth = 1;
    disconnect.Time.wDay = 5;
    disconnect.Time.wHour = 1;
    disconnect.Time.wMinute = 5;
    disconnect.Time.wSecond = 24;
    ok(RdpClientDisconnectDetails(instance, &disconnect, text, ARRAYSIZE(text)), "no details\n");
    if (language == LANG_JAPANESE)
        wcscpy(expected, L"\x30a8\x30e9\x30fc \x30b3\x30fc\x30c9: 0x204\n"
                         L"\x62e1\x5f35\x30a8\x30e9\x30fc \x30b3\x30fc\x30c9: 0x0\n"
                         L"\x30bf\x30a4\x30e0\x30b9\x30bf\x30f3\x30d7 (UTC): 01/05/27 01:05:24 AM\n\n"
                         L"Ctrl+C\x3092\x62bc\x3057\x3066\x30b3\x30d4\x30fc\x3057\x307e\x3059\x3002");
    else
        wcscpy(expected, L"Error code: 0x204\nExtended error code: 0x0\nTimestamp (UTC): 01/05/27 01:05:24 AM\n\n"
                         L"Press Ctrl+C to copy.");
    ok(!wcscmp(text, expected), "details '%S', expected '%S'\n", text, expected);

    disconnect.Reason = 0x904;
    disconnect.Extended = 0xF;
    disconnect.Time.wYear = 2026;
    disconnect.Time.wMonth = 12;
    disconnect.Time.wDay = 21;
    disconnect.Time.wHour = 22;
    disconnect.Time.wMinute = 45;
    disconnect.Time.wSecond = 50;
    ok(RdpClientDisconnectDetails(instance, &disconnect, text, ARRAYSIZE(text)), "no details\n");
    ok(wcsstr(text, L": 0x904\n") && wcsstr(text, L": 0xf\n") && wcsstr(text, L"(UTC): 12/21/26 10:45:50 PM\n"),
       "details '%S'\n", text);
}

static IDispatch *CreateControl(DISPID *method)
{
    IDispatch *control = NULL;
    OLECHAR *name = L"GetErrorDescription";
    CLSID clsid;

    if (FAILED(CLSIDFromProgID(L"MsTscAx.MsTscAx", &clsid)) ||
        FAILED(CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&control)))
        return NULL;
    if (FAILED(IDispatch_GetIDsOfNames(control, &IID_NULL, &name, 1, LOCALE_USER_DEFAULT, method)))
    {
        IDispatch_Release(control);
        return NULL;
    }
    return control;
}

static BOOL Describe(IDispatch *control, DISPID method, UINT reason, UINT extended, WCHAR *text, size_t count)
{
    VARIANT arguments[2], result;
    DISPPARAMS parameters = { arguments, NULL, 2, 0 };
    HRESULT hr;

    V_VT(&arguments[1]) = VT_UI4;
    V_UI4(&arguments[1]) = reason;
    V_VT(&arguments[0]) = VT_UI4;
    V_UI4(&arguments[0]) = extended;
    VariantInit(&result);
    hr = IDispatch_Invoke(control, method, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &parameters, &result,
                          NULL, NULL);
    text[0] = L'\0';
    if (FAILED(hr) || V_VT(&result) != VT_BSTR || !V_BSTR(&result) || wcslen(V_BSTR(&result)) >= count)
    {
        VariantClear(&result);
        return FALSE;
    }
    wcscpy(text, V_BSTR(&result));
    VariantClear(&result);
    return TRUE;
}

static void Compare(HINSTANCE instance, IDispatch *control, DISPID method, UINT reason, UINT extended,
                    UINT *mismatches)
{
    RDPCLIENT_DISCONNECT disconnect;
    WCHAR own[2048], windows[2048];
    BOOL described;

    SetCode(&disconnect, reason, extended, L"");
    described = Describe(control, method, reason, extended, windows, ARRAYSIZE(windows));
    if (described && RdpClientDisconnectText(instance, &disconnect, own, ARRAYSIZE(own)) && !wcscmp(own, windows))
        return;
    if (++*mismatches <= 8)
        ok(FALSE, "reason 0x%x code 0x%x: '%S', Remote Desktop Connection shows '%S'\n", reason, extended, own,
           described ? windows : L"(nothing)");
}

static void TestWindowsTexts(HINSTANCE instance)
{
    static const UINT reasons[] = { 0x104, 0x204, 0x904 };
    IDispatch *control;
    DISPID method;
    UINT i, extended, mismatches = 0;

    control = CreateControl(&method);
    if (!control)
    {
        skip("The Remote Desktop ActiveX control is not available\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(reasons); ++i)
        Compare(instance, control, method, reasons[i], 0, &mismatches);
    for (extended = 1; extended <= 0xFFFF; ++extended)
        Compare(instance, control, method, 0x904, extended, &mismatches);
    ok(mismatches == 0, "%u texts differ from Remote Desktop Connection\n", mismatches);
    IDispatch_Release(control);
}

static HRESULT CALLBACK DialogCallback(HWND window, UINT notification, WPARAM wParam, LPARAM lParam, LONG_PTR data)
{
    WCHAR *title = (WCHAR *)data;

    if (notification == TDN_CREATED)
    {
        GetWindowTextW(window, title, 256);
        PostMessageW(window, TDM_CLICK_BUTTON, IDOK, 0);
    }
    return S_OK;
}

static void TestDialog(HINSTANCE instance)
{
    RDPCLIENT_DISCONNECT disconnect;
    RDPCLIENT_DISCONNECT_DIALOG *dialog;
    WCHAR title[256] = L"", expected[256];
    int button = 0;
    HRESULT hr;

    dialog = HeapAlloc(GetProcessHeap(), 0, sizeof(*dialog));
    if (!dialog)
    {
        skip("Out of memory\n");
        return;
    }
    SetCode(&disconnect, 0x204, 0, L"");
    GetSystemTime(&disconnect.Time);
    ok(RdpClientDisconnectDialog(instance, NULL, &disconnect, dialog), "the dialog was not prepared\n");
    ok(dialog->Config.cbSize == sizeof(dialog->Config), "cbSize %u\n", dialog->Config.cbSize);
    ok(dialog->Config.hwndParent == NULL, "owner %p\n", dialog->Config.hwndParent);
    ok(dialog->Config.dwFlags == TDF_EXPAND_FOOTER_AREA, "flags 0x%x\n", dialog->Config.dwFlags);
    ok(dialog->Config.dwCommonButtons == TDCBF_OK_BUTTON, "buttons 0x%x\n", dialog->Config.dwCommonButtons);
    ok(dialog->Config.pszMainIcon == TD_ERROR_ICON, "icon %p\n", dialog->Config.pszMainIcon);
    ok(dialog->Config.pszMainInstruction == NULL, "main instruction %p\n", dialog->Config.pszMainInstruction);
    ok(dialog->Config.pszContent == dialog->Content, "content %p\n", dialog->Config.pszContent);
    ok(dialog->Config.pszExpandedInformation == dialog->Details, "details %p\n",
       dialog->Config.pszExpandedInformation);
    ok(dialog->Config.pszExpandedControlText == NULL, "expanded control text %p\n",
       dialog->Config.pszExpandedControlText);
    ok(dialog->Config.pszCollapsedControlText == NULL, "collapsed control text %p\n",
       dialog->Config.pszCollapsedControlText);
    ok(LoadStringW(instance, IDS_TITLE, expected, ARRAYSIZE(expected)) > 0, "no title string\n");
    ok(!wcscmp(dialog->Title, expected), "title '%S'\n", dialog->Title);

    dialog->Config.pfCallback = DialogCallback;
    dialog->Config.lpCallbackData = (LONG_PTR)title;
    hr = TaskDialogIndirect(&dialog->Config, &button, NULL, NULL);
    ok(hr == S_OK, "TaskDialogIndirect returned 0x%08lx\n", hr);
    ok(button == IDOK, "button %d\n", button);
    ok(!wcscmp(title, expected), "window title '%S'\n", title);

    SetCode(&disconnect, 0x3, 0, L"");
    ok(!RdpClientDisconnectDialog(instance, NULL, &disconnect, dialog), "a dialog for reason 0x3\n");
    HeapFree(GetProcessHeap(), 0, dialog);
}

typedef struct OWNER_SEEN
{
    HHOOK Hook;
    HWND Owner;
    BOOL Seen;
    BOOL Visible;
} OWNER_SEEN;

static OWNER_SEEN OwnerSeen;

static LRESULT CALLBACK OwnerHook(int code, WPARAM wParam, LPARAM lParam)
{
    HWND window = (HWND)wParam;
    HWND owner;

    if (code == HCBT_ACTIVATE && !OwnerSeen.Seen)
    {
        owner = GetWindow(window, GW_OWNER);
        if (owner && GetDlgItem(owner, IDC_COMPUTER))
        {
            OwnerSeen.Seen = TRUE;
            OwnerSeen.Owner = owner;
            OwnerSeen.Visible = IsWindowVisible(owner);
            PostMessageW(window, TDM_CLICK_BUTTON, IDOK, 0);
            PostMessageW(owner, WM_COMMAND, IDCANCEL, 0);
        }
    }
    return CallNextHookEx(OwnerSeen.Hook, code, wParam, lParam);
}

static void TestDialogOwner(HINSTANCE instance)
{
    RDPCLIENT_DISCONNECT disconnect;
    WCHAR path[MAX_PATH] = L"";
    rdpFile *file = freerdp_client_rdp_file_new();
    INT_PTR result;

    if (!file)
    {
        skip("No connection file\n");
        return;
    }
    SetCode(&disconnect, 0x204, 0, L"");
    GetSystemTime(&disconnect.Time);
    ZeroMemory(&OwnerSeen, sizeof(OwnerSeen));
    OwnerSeen.Hook = SetWindowsHookExW(WH_CBT, OwnerHook, NULL, GetCurrentThreadId());
    ok(OwnerSeen.Hook != NULL, "SetWindowsHookExW failed with %lu\n", GetLastError());
    result = RdpClientConnectDialog(instance, &file, path, ARRAYSIZE(path), &disconnect);
    if (OwnerSeen.Hook)
        UnhookWindowsHookEx(OwnerSeen.Hook);
    ok(result == IDCANCEL, "the connection dialog returned %Id\n", result);
    ok(OwnerSeen.Seen, "no message was shown over the connection dialog\n");
    ok(OwnerSeen.Visible, "the message was shown before the connection dialog\n");
    freerdp_client_rdp_file_free(file);
}

START_TEST(ClientDisconnect)
{
    HINSTANCE instance = GetModuleHandleW(NULL);

    CoInitialize(NULL);
    TestCodes();
    TestTexts(instance);
    TestWindowsTexts(instance);
    TestDialog(instance);
    TestDialogOwner(instance);
    CoUninitialize();
}
