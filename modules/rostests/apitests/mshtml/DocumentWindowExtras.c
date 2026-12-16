/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument window and document extras: modal dialogs, frame windows, cache date, security
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <olectl.h>
#include <docobj.h>
#include <shlwapi.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <mshtmhst.h>
#include <activscp.h>
#include <urlmon.h>
#include <wininet.h>
#include <strsafe.h>

#define DIALOG_CLASS L"Internet Explorer_TridentDlgFrame"

static const CLSID CLSID_FakeHttp = { 0x0c3f2a61, 0x5b7e, 0x4d28, { 0x8e, 0x14, 0x6a, 0x2d, 0x93, 0x51, 0xc0, 0x7b } };
static const CLSID CLSID_FakeHttps = { 0x0c3f2a62, 0x5b7e, 0x4d28, { 0x8e, 0x14, 0x6a, 0x2d, 0x93, 0x51, 0xc0, 0x7b } };

static const CHAR ParentPage[] = "<html><head><title>parent</title></head><body>parent</body></html>";
static const CHAR DialogPage[] =
    "<html><head><title>dialog</title></head><body><script>"
    "returnValue = typeof dialogArguments == \"number\" ? dialogArguments * 2 : typeof dialogArguments + \":\" + dialogArguments;"
    "window.close();</script></body></html>";
static const CHAR FramePage[] =
    "<html><head><title>frames</title></head><body>"
    "<iframe name=first src=\"http://www.lntweb.test/child.html\"></iframe>"
    "<iframe id=second src=\"about:blank\" width=120 height=60></iframe></body></html>";
static const CHAR IndexPage[] =
    "<html><head><title>index</title></head><body><iframe src=\"about:blank\"></iframe><iframe src=\"about:blank\"></iframe>"
    "<script>document.title = [frames.length === 2, window.length === 2, frames[2] === undefined, window[2] === undefined,"
    "typeof frames[1], frames[0] === frames[0], window[0] === frames[0]].join();</script></body></html>";
static const CHAR ChildPage[] = "<html><head><title>child</title></head><body>child</body></html>";
static const CHAR CachedPage[] = "<html><head><title>cached</title></head><body>cached</body></html>";
static const CHAR SecurePage[] = "<html><head><title>secure</title></head><body>secure</body></html>";
static const CHAR Certificate[] = "Subject:\r\nwww.lntweb.test\r\nIssuer:\r\nLiberNT test authority\r\n";

static HWND g_LateWindow;
static DWORD g_LateThread;
static LONG g_LatePages;

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static LONG ReadyState(IUnknown *Document)
{
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    VARIANT Value;
    LONG State = -1;

    if (FAILED(IUnknown_QueryInterface(Document, &IID_IDispatch, (VOID **)&Dispatch)))
        return -1;
    VariantInit(&Value);
    if (SUCCEEDED(IDispatch_Invoke(Dispatch, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                                   &NoArgs, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4)
        State = V_I4(&Value);
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
    return State;
}

static VOID WaitComplete(IUnknown *Document)
{
    for (;;)
    {
        Pump();
        if (ReadyState(Document) == READYSTATE_COMPLETE)
            return;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static IHTMLDocument2 *CreateDocument(VOID)
{
    IHTMLDocument2 *Document = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    return Document;
}

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
    {
        IStream_Write(Stream, Text, (ULONG)strlen(Text), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

static VOID LoadUrl(IHTMLDocument2 *Document, LPCWSTR Url)
{
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    HRESULT hr;

    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker(%ls) returned %08lx\n", Url, hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    ok(Persist != NULL, "no IPersistMoniker\n");
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load(%ls) returned %08lx\n", Url, hr);
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

static HRESULT Exec(IHTMLDocument2 *Document, LPCWSTR Code)
{
    IHTMLWindow2 *Window = NULL;
    BSTR Text, Language;
    VARIANT Result;
    HRESULT hr;

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    if (FAILED(hr) || !Window)
        return hr;
    Text = SysAllocString(Code);
    Language = SysAllocString(L"javascript");
    VariantInit(&Result);
    hr = IHTMLWindow2_execScript(Window, Text, Language, &Result);
    VariantClear(&Result);
    SysFreeString(Text);
    SysFreeString(Language);
    IHTMLWindow2_Release(Window);
    return hr;
}

static BOOL TitleIs(IHTMLDocument2 *Document, LPCWSTR Expected)
{
    BSTR Title = NULL;
    BOOL Same;

    if (FAILED(IHTMLDocument2_get_title(Document, &Title)))
        return FALSE;
    Same = Title && !wcscmp(Title, Expected);
    if (!Same)
        trace("title is \"%ls\", expected \"%ls\"\n", Title ? Title : L"(null)", Expected);
    SysFreeString(Title);
    return Same;
}

static BOOL SameObject(IUnknown *Left, IUnknown *Right)
{
    IUnknown *A = NULL, *B = NULL;
    BOOL Same;

    if (!Left || !Right)
        return Left == Right;
    IUnknown_QueryInterface(Left, &IID_IUnknown, (VOID **)&A);
    IUnknown_QueryInterface(Right, &IID_IUnknown, (VOID **)&B);
    Same = A && A == B;
    if (A)
        IUnknown_Release(A);
    if (B)
        IUnknown_Release(B);
    return Same;
}

static BOOL LocalTime(WORD Year, WORD Month, WORD Day, WORD Hour, WORD Minute, WORD Second, FILETIME *Time)
{
    SYSTEMTIME System = { Year, Month, 0, Day, Hour, Minute, Second, 0 };
    FILETIME Local;

    return SystemTimeToFileTime(&System, &Local) && LocalFileTimeToFileTime(&Local, Time);
}

static BOOL WriteTempPage(LPCWSTR Name, const CHAR *Text, WCHAR *Path, WCHAR *Url, DWORD UrlLength)
{
    HANDLE File;
    DWORD Written;

    GetTempPathW(MAX_PATH, Path);
    StringCchCatW(Path, MAX_PATH, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls\n", Path);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
    return SUCCEEDED(UrlCreateFromPathW(Path, Url, &UrlLength, 0));
}


typedef struct
{
    IUnknown IUnknown_inner;
    IInternetProtocol IInternetProtocol;
    IWinInetInfo IWinInetInfo;
    IUnknown *Outer;
    LONG Refs;
    BOOL Secure;
    const CHAR *Data;
    ULONG Size;
    ULONG Offset;
} FAKE_PROTOCOL;

static HRESULT WINAPI InnerQI(IUnknown *iface, REFIID Iid, VOID **Object)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IUnknown_inner);

    if (IsEqualIID(Iid, &IID_IUnknown))
        *Object = &This->IUnknown_inner;
    else if (IsEqualIID(Iid, &IID_IInternetProtocolRoot) || IsEqualIID(Iid, &IID_IInternetProtocol))
        *Object = &This->IInternetProtocol;
    else if (IsEqualIID(Iid, &IID_IWinInetInfo))
        *Object = &This->IWinInetInfo;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*Object);
    return S_OK;
}
static ULONG WINAPI InnerAddRef(IUnknown *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, FAKE_PROTOCOL, IUnknown_inner)->Refs);
}
static ULONG WINAPI InnerRelease(IUnknown *iface)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IUnknown_inner);
    LONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
        HeapFree(GetProcessHeap(), 0, This);
    return Refs;
}

static const IUnknownVtbl InnerVtbl = { InnerQI, InnerAddRef, InnerRelease };

static HRESULT WINAPI ProtocolQI(IInternetProtocol *iface, REFIID Iid, VOID **Object)
{
    return IUnknown_QueryInterface(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol)->Outer, Iid, Object);
}
static ULONG WINAPI ProtocolAddRef(IInternetProtocol *iface)
{
    return IUnknown_AddRef(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol)->Outer);
}
static ULONG WINAPI ProtocolRelease(IInternetProtocol *iface)
{
    return IUnknown_Release(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol)->Outer);
}
static VOID ReportPage(FAKE_PROTOCOL *This, IInternetProtocolSink *Sink)
{
    IInternetProtocolSink_ReportProgress(Sink, BINDSTATUS_MIMETYPEAVAILABLE, L"text/html");
    IInternetProtocolSink_ReportData(Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION | BSCF_DATAFULLYAVAILABLE,
                                     This->Size, This->Size);
    IInternetProtocolSink_ReportResult(Sink, S_OK, 0, NULL);
}

static LRESULT CALLBACK LateProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message != WM_APP)
        return DefWindowProcW(Window, Message, WParam, LParam);
    ReportPage((FAKE_PROTOCOL *)WParam, (IInternetProtocolSink *)LParam);
    IInternetProtocolSink_Release((IInternetProtocolSink *)LParam);
    IUnknown_Release(&((FAKE_PROTOCOL *)WParam)->IUnknown_inner);
    g_LatePages++;
    return 0;
}

static HRESULT WINAPI ProtocolStart(IInternetProtocol *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *BindInfo, DWORD Flags, HANDLE_PTR Reserved)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);

    This->Secure = !_wcsnicmp(Url, L"https:", 6);
    This->Data = wcsstr(Url, L"child.html") ? ChildPage : wcsstr(Url, L"cached.html") ? CachedPage :
                 wcsstr(Url, L"late.html") ? DialogPage : SecurePage;
    This->Size = (ULONG)strlen(This->Data);
    This->Offset = 0;
    if (This->Data == DialogPage)
    {
        IInternetProtocolSink_AddRef(Sink);
        IUnknown_AddRef(&This->IUnknown_inner);
        PostThreadMessageW(g_LateThread, WM_QUIT, 7, 0);
        PostMessageW(g_LateWindow, WM_APP, (WPARAM)This, (LPARAM)Sink);
        return S_OK;
    }
    ReportPage(This, Sink);
    return S_OK;
}
static HRESULT WINAPI ProtocolContinue(IInternetProtocol *iface, PROTOCOLDATA *Data) { return S_OK; }
static HRESULT WINAPI ProtocolAbort(IInternetProtocol *iface, HRESULT Reason, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolTerminate(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolRead(IInternetProtocol *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);
    ULONG Count = min(Size, This->Size - This->Offset);

    memcpy(Buffer, This->Data + This->Offset, Count);
    This->Offset += Count;
    if (Read)
        *Read = Count;
    return Count ? S_OK : S_FALSE;
}
static HRESULT WINAPI ProtocolSeek(IInternetProtocol *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolLock(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolUnlock(IInternetProtocol *iface) { return S_OK; }

static const IInternetProtocolVtbl ProtocolVtbl = {
    ProtocolQI, ProtocolAddRef, ProtocolRelease, ProtocolStart, ProtocolContinue, ProtocolAbort, ProtocolTerminate,
    ProtocolSuspend, ProtocolResume, ProtocolRead, ProtocolSeek, ProtocolLock, ProtocolUnlock
};

static HRESULT WINAPI InfoQI(IWinInetInfo *iface, REFIID Iid, VOID **Object)
{
    return IUnknown_QueryInterface(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IWinInetInfo)->Outer, Iid, Object);
}
static ULONG WINAPI InfoAddRef(IWinInetInfo *iface)
{
    return IUnknown_AddRef(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IWinInetInfo)->Outer);
}
static ULONG WINAPI InfoRelease(IWinInetInfo *iface)
{
    return IUnknown_Release(CONTAINING_RECORD(iface, FAKE_PROTOCOL, IWinInetInfo)->Outer);
}
static HRESULT WINAPI InfoQueryOption(IWinInetInfo *iface, DWORD Option, LPVOID Buffer, DWORD *Size)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IWinInetInfo);
    DWORD Length = (DWORD)strlen(Certificate);

    if (Option != INTERNET_OPTION_SECURITY_CERTIFICATE || !This->Secure || !Size)
        return E_FAIL;
    if (!Buffer || *Size <= Length)
    {
        *Size = Length + 1;
        return E_OUTOFMEMORY;
    }
    memcpy(Buffer, Certificate, Length + 1);
    *Size = Length;
    return S_OK;
}

static const IWinInetInfoVtbl InfoVtbl = { InfoQI, InfoAddRef, InfoRelease, InfoQueryOption };

static HRESULT WINAPI FactoryQI(IClassFactory *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI FactoryAddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI FactoryRelease(IClassFactory *iface) { return 1; }
static HRESULT WINAPI FactoryCreate(IClassFactory *iface, IUnknown *Outer, REFIID Iid, VOID **Object)
{
    FAKE_PROTOCOL *Protocol;
    HRESULT hr;

    *Object = NULL;
    if (Outer && !IsEqualIID(Iid, &IID_IUnknown))
        return CLASS_E_NOAGGREGATION;
    Protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Protocol));
    if (!Protocol)
        return E_OUTOFMEMORY;
    Protocol->IUnknown_inner.lpVtbl = &InnerVtbl;
    Protocol->IInternetProtocol.lpVtbl = &ProtocolVtbl;
    Protocol->IWinInetInfo.lpVtbl = &InfoVtbl;
    Protocol->Outer = Outer ? Outer : &Protocol->IUnknown_inner;
    Protocol->Refs = 1;
    if (Outer)
    {
        *Object = &Protocol->IUnknown_inner;
        return S_OK;
    }
    hr = IUnknown_QueryInterface(&Protocol->IUnknown_inner, Iid, Object);
    IUnknown_Release(&Protocol->IUnknown_inner);
    return hr;
}
static HRESULT WINAPI FactoryLock(IClassFactory *iface, BOOL Lock) { return S_OK; }

static const IClassFactoryVtbl FactoryVtbl = { FactoryQI, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock };
static IClassFactory g_Factory = { &FactoryVtbl };

static IInternetSession *RegisterFakeProtocols(VOID)
{
    IInternetSession *Session = NULL;
    HRESULT hr;

    hr = CoInternetGetSession(0, &Session, 0);
    ok(hr == S_OK && Session, "CoInternetGetSession returned %08lx\n", hr);
    if (!Session)
        return NULL;
    hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_FakeHttp, L"http", 0, NULL, 0);
    ok(hr == S_OK, "RegisterNameSpace(http) returned %08lx\n", hr);
    hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_FakeHttps, L"https", 0, NULL, 0);
    ok(hr == S_OK, "RegisterNameSpace(https) returned %08lx\n", hr);
    return Session;
}

static VOID UnregisterFakeProtocols(IInternetSession *Session)
{
    if (!Session)
        return;
    IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"http");
    IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"https");
    IInternetSession_Release(Session);
}


static struct
{
    LONG Shown;
    RECT Client;
    RECT Window;
    HWND Owner;
    BOOL OwnerEnabled;
} g_Modal;

static LRESULT CALLBACK ModalHook(INT Code, WPARAM WParam, LPARAM LParam)
{
    CWPRETSTRUCT *Info = (CWPRETSTRUCT *)LParam;
    WCHAR Class[64];

    if (Code == HC_ACTION && Info->message == WM_SHOWWINDOW && Info->wParam &&
        GetClassNameW(Info->hwnd, Class, ARRAYSIZE(Class)) && !wcscmp(Class, DIALOG_CLASS))
    {
        g_Modal.Shown++;
        GetClientRect(Info->hwnd, &g_Modal.Client);
        GetWindowRect(Info->hwnd, &g_Modal.Window);
        g_Modal.Owner = GetWindow(Info->hwnd, GW_OWNER);
        g_Modal.OwnerEnabled = g_Modal.Owner && IsWindowEnabled(g_Modal.Owner);
    }
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static HRESULT ShowModal(IHTMLWindow2 *Window, LPCWSTR Url, VARIANT *Argument, LPCWSTR Options, VARIANT *Result)
{
    BSTR Dialog = SysAllocString(Url);
    VARIANT Features;
    HRESULT hr;

    V_VT(&Features) = VT_BSTR;
    V_BSTR(&Features) = SysAllocString(Options);
    ZeroMemory(&g_Modal, sizeof(g_Modal));
    VariantInit(Result);
    hr = IHTMLWindow2_showModalDialog(Window, Dialog, Argument, &Features, Result);
    VariantClear(&Features);
    SysFreeString(Dialog);
    return hr;
}

static VOID TestModalDialog(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLWindow2 *Window = NULL;
    WCHAR Path[MAX_PATH], Url[MAX_PATH + 16];
    VARIANT Argument, Result;
    HHOOK Hook;
    HRESULT hr;

    if (!Document)
        return;
    if (!WriteTempPage(L"lntdialog.htm", DialogPage, Path, Url, ARRAYSIZE(Url)))
        goto Done;
    LoadText(Document, ParentPage);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;
    Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, ModalHook, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx returned NULL\n");

    V_VT(&Argument) = VT_BSTR;
    V_BSTR(&Argument) = SysAllocString(L"hello");
    hr = ShowModal(Window, Url, &Argument, L"dialogWidth:300px; dialogHeight:200px; dialogLeft:37px; dialogTop:41px", &Result);
    VariantClear(&Argument);
    /* Not confirmed on Windows 11: no Wine implementation; MS docs: the dialog's returnValue is returned */
    ok(hr == S_OK && V_VT(&Result) == VT_BSTR && V_BSTR(&Result) && !wcscmp(V_BSTR(&Result), L"string:hello"),
       "showModalDialog(string) %08lx vt %d \"%ls\"\n", hr, V_VT(&Result),
       V_VT(&Result) == VT_BSTR && V_BSTR(&Result) ? V_BSTR(&Result) : L"");
    VariantClear(&Result);
    /* Not confirmed on Windows 11: the dialog window class name of Internet Explorer is assumed */
    ok(g_Modal.Shown == 1, "the dialog window was shown %ld times\n", g_Modal.Shown);
    /* Not confirmed on Windows 11: MS docs: IE7 and later size the content area from dialogWidth and dialogHeight */
    ok(g_Modal.Client.right == 300 && g_Modal.Client.bottom == 200, "dialog content area %ldx%ld\n", g_Modal.Client.right,
       g_Modal.Client.bottom);
    ok(g_Modal.Window.left == 37 && g_Modal.Window.top == 41, "dialog position %ld,%ld\n", g_Modal.Window.left,
       g_Modal.Window.top);
    /* Not confirmed on Windows 11: MS docs: the user cannot switch windows until the dialog box is closed */
    ok(g_Modal.Owner != NULL && !g_Modal.OwnerEnabled, "dialog owner %p enabled %d while shown\n", g_Modal.Owner,
       g_Modal.OwnerEnabled);
    ok(g_Modal.Owner != NULL && IsWindowEnabled(g_Modal.Owner), "the dialog owner stays disabled after the dialog\n");

    V_VT(&Argument) = VT_I4;
    V_I4(&Argument) = 21;
    hr = ShowModal(Window, Url, &Argument, L"dialogWidth:4in; dialogHeight:1in", &Result);
    ok(hr == S_OK && SUCCEEDED(VariantChangeType(&Result, &Result, 0, VT_I4)) && V_VT(&Result) == VT_I4 &&
       V_I4(&Result) == 42, "showModalDialog(21) %08lx vt %d\n", hr, V_VT(&Result));
    VariantClear(&Result);
    /* Not confirmed on Windows 11: MS docs: inch units, and the minimum dialogHeight is 100 pixels */
    ok(g_Modal.Shown == 1 && g_Modal.Client.right == 384 && g_Modal.Client.bottom == 100, "dialog content area %ldx%ld\n",
       g_Modal.Client.right, g_Modal.Client.bottom);

    if (Hook)
        UnhookWindowsHookEx(Hook);
    IHTMLWindow2_Release(Window);
Done:
    IHTMLDocument2_Release(Document);
    DeleteFileW(Path);
}


static VOID TestQuitDuringFetch(VOID)
{
    WNDCLASSW Class = { 0, LateProc };
    IInternetSession *Session = RegisterFakeProtocols();
    IHTMLDocument2 *Document = CreateDocument();
    IHTMLWindow2 *Window = NULL;
    VARIANT Argument, Result;
    INT Quits = 0, Code = 0;
    MSG Message;

    Class.lpszClassName = L"LntLatePage";
    Class.hInstance = GetModuleHandleW(NULL);
    RegisterClassW(&Class);
    g_LateWindow = CreateWindowExW(0, Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    g_LateThread = GetCurrentThreadId();
    ok(g_LateWindow != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (!Document || !Session || !g_LateWindow)
        goto Done;
    LoadText(Document, ParentPage);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;
    V_VT(&Argument) = VT_I4;
    V_I4(&Argument) = 1;
    ShowModal(Window, L"http://www.lntweb.test/late.html", &Argument, L"dialogWidth:300px", &Result);
    VariantClear(&Result);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        if (Message.message == WM_QUIT)
        {
            Quits++;
            Code = (INT)Message.wParam;
            continue;
        }
        DispatchMessageW(&Message);
    }
    ok(g_LatePages == 1, "the page was sent %ld times\n", g_LatePages);
    ok(Quits == 1 && Code == 7, "%d WM_QUIT with code %d left after the download of the dialog\n", Quits, Code);
    IHTMLWindow2_Release(Window);
Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    UnregisterFakeProtocols(Session);
    if (g_LateWindow)
        DestroyWindow(g_LateWindow);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

static IHTMLDocument2 *FrameDocument(IHTMLWindow2 *Window, VARIANT *Index)
{
    IHTMLDocument2 *Document = NULL;
    IHTMLWindow2 *Frame = NULL;
    VARIANT Item;
    HRESULT hr;

    VariantInit(&Item);
    hr = IHTMLWindow2_item(Window, Index, &Item);
    ok(hr == S_OK && V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "item returned %08lx vt %d\n", hr, V_VT(&Item));
    if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
        IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_IHTMLWindow2, (VOID **)&Frame);
    VariantClear(&Item);
    ok(Frame != NULL, "the frame is no IHTMLWindow2\n");
    if (!Frame)
        return NULL;
    hr = IHTMLWindow2_get_document(Frame, &Document);
    /* Not confirmed on Windows 11: Wine htmlwindow.c:HTMLWindow2_item answers the frame's own window */
    ok(hr == S_OK && Document != NULL, "frame get_document %08lx %p\n", hr, Document);
    IHTMLWindow2_Release(Frame);
    return Document;
}

static BOOL FrameSize(IHTMLDocument2 *Document, LONG Width, LONG Height)
{
    IOleWindow *OleWindow = NULL;
    HWND View = NULL, Parent;
    WCHAR Class[64] = L"";
    RECT Rect = { 0 };

    IHTMLDocument2_QueryInterface(Document, &IID_IOleWindow, (VOID **)&OleWindow);
    if (OleWindow)
    {
        IOleWindow_GetWindow(OleWindow, &View);
        IOleWindow_Release(OleWindow);
    }
    if (!View)
        return FALSE;
    GetWindowRect(View, &Rect);
    Parent = GetParent(View);
    if (Parent)
        GetClassNameW(Parent, Class, ARRAYSIZE(Class));
    trace("frame view %ldx%ld in a \"%ls\" window\n", Rect.right - Rect.left, Rect.bottom - Rect.top, Class);
    return Rect.right - Rect.left == Width && Rect.bottom - Rect.top == Height &&
           !wcscmp(Class, L"Internet Explorer_Server");
}

static VOID TestFrames(VOID)
{
    IInternetSession *Session = RegisterFakeProtocols();
    IHTMLDocument2 *Document = CreateDocument(), *First = NULL, *Second = NULL;
    IHTMLWindow2 *Window = NULL;
    IUnknown *Enumerator = NULL;
    IEnumVARIANT *Items = NULL;
    VARIANT Index, Got[2];
    ULONG Fetched = 0;
    BSTR Url = NULL;
    HRESULT hr;

    if (!Document)
        goto Done;
    LoadText(Document, FramePage);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;

    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    First = FrameDocument(Window, &Index);
    if (First)
    {
        WaitComplete((IUnknown *)First);
        ok(!SameObject((IUnknown *)First, (IUnknown *)Document), "the frame document is the parent document\n");
        ok(TitleIs(First, L"child"), "the frame did not load its src\n");
    }

    hr = IHTMLWindow2_get__newEnum(Window, &Enumerator);
    ok(hr == S_OK && Enumerator, "get__newEnum returned %08lx\n", hr);
    if (Enumerator)
        IUnknown_QueryInterface(Enumerator, &IID_IEnumVARIANT, (VOID **)&Items);
    if (Items)
    {
        hr = IEnumVARIANT_Next(Items, 2, Got, &Fetched);
        ok(hr == S_OK && Fetched == 2 && V_VT(&Got[1]) == VT_DISPATCH, "_newEnum Next %08lx, %lu items\n", hr, Fetched);
        if (Fetched == 2 && V_VT(&Got[1]) == VT_DISPATCH)
        {
            IHTMLWindow2 *Frame = NULL;

            IDispatch_QueryInterface(V_DISPATCH(&Got[1]), &IID_IHTMLWindow2, (VOID **)&Frame);
            if (Frame)
            {
                IHTMLWindow2_get_document(Frame, &Second);
                IHTMLWindow2_Release(Frame);
            }
        }
        while (Fetched)
            VariantClear(&Got[--Fetched]);
        IEnumVARIANT_Release(Items);
    }
    if (Enumerator)
        IUnknown_Release(Enumerator);
    ok(Second != NULL, "the second frame has no document\n");
    if (Second)
    {
        WaitComplete((IUnknown *)Second);
        IHTMLDocument2_get_URL(Second, &Url);
        ok(Url && !wcscmp(Url, L"about:blank"), "second frame URL \"%ls\"\n", Url ? Url : L"(null)");
        SysFreeString(Url);
    }

    hr = Exec(Document, L"scrollTo(0, 0)");
    ok(hr == S_OK, "scrollTo returned %08lx\n", hr);
    /* Not confirmed on Windows 11: HTML rendering: an iframe defaults to 300x150 and maps width and height */
    ok(First && FrameSize(First, 300, 150), "the first frame is not shown at its 300x150 box\n");
    ok(Second && FrameSize(Second, 120, 60), "the second frame is not shown at its 120x60 box\n");

    if (Second)
        IHTMLDocument2_Release(Second);
    if (First)
        IHTMLDocument2_Release(First);
    IHTMLWindow2_Release(Window);
Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    UnregisterFakeProtocols(Session);
}


static VOID TestCacheDate(VOID)
{
    static const WCHAR Url[] = L"http://www.lntweb.test/cached.html";
    IInternetSession *Session = RegisterFakeProtocols();
    INTERNET_CACHE_ENTRY_INFOW Info;
    IHTMLDocument2 *Document = NULL;
    WCHAR File[MAX_PATH] = L"";
    FILETIME Zero = { 0 };
    HANDLE Handle;
    DWORD Written;
    BSTR Value = NULL;
    HRESULT hr;

    ok(CreateUrlCacheEntryW(Url, 0, L"html", File, 0), "CreateUrlCacheEntryW failed: %lu\n", GetLastError());
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "cannot create the cache file %ls\n", File);
    if (Handle == INVALID_HANDLE_VALUE)
        goto Done;
    WriteFile(Handle, CachedPage, (DWORD)strlen(CachedPage), &Written, NULL);
    CloseHandle(Handle);
    ok(CommitUrlCacheEntryW(Url, File, Zero, Zero, NORMAL_CACHE_ENTRY, NULL, 0, NULL, NULL),
       "CommitUrlCacheEntryW failed: %lu\n", GetLastError());
    ZeroMemory(&Info, sizeof(Info));
    Info.dwStructSize = sizeof(Info);
    ok(LocalTime(2003, 4, 5, 12, 0, 0, &Info.LastSyncTime), "cannot build the sync time\n");
    ok(SetUrlCacheEntryInfoW(Url, &Info, CACHE_ENTRY_SYNCTIME_FC), "SetUrlCacheEntryInfoW failed: %lu\n", GetLastError());

    Document = CreateDocument();
    if (!Document)
        goto Done;
    LoadUrl(Document, Url);
    ok(TitleIs(Document, L"cached"), "the fake http page did not load\n");
    hr = IHTMLDocument2_get_fileUpdatedDate(Document, &Value);
    /* Not confirmed on Windows 11: no Wine implementation; the last synchronisation time of the cache entry */
    ok(hr == S_OK && Value && !wcscmp(Value, L"04/05/2003"), "fileUpdatedDate %08lx \"%ls\"\n", hr,
       Value ? Value : L"(null)");
    SysFreeString(Value);
    IHTMLDocument2_Release(Document);
Done:
    DeleteUrlCacheEntryW(Url);
    UnregisterFakeProtocols(Session);
}

static VOID TestSecurity(VOID)
{
    IInternetSession *Session = RegisterFakeProtocols();
    IHTMLDocument2 *Document = CreateDocument();
    WCHAR Expected[256];
    BSTR Value = NULL;
    HRESULT hr;

    if (!Document)
        goto Done;
    LoadUrl(Document, L"https://www.lntweb.test/secure.html");
    ok(TitleIs(Document, L"secure"), "the fake https page did not load\n");
    MultiByteToWideChar(CP_ACP, 0, Certificate, -1, Expected, ARRAYSIZE(Expected));
    hr = IHTMLDocument2_get_security(Document, &Value);
    /* Not confirmed on Windows 11: no Wine implementation; the binding's INTERNET_OPTION_SECURITY_CERTIFICATE text */
    ok(hr == S_OK && Value && !wcscmp(Value, Expected), "security %08lx \"%ls\"\n", hr, Value ? Value : L"(null)");
    SysFreeString(Value);
    IHTMLDocument2_Release(Document);
Done:
    UnregisterFakeProtocols(Session);
}

static VOID TestDocumentNode(VOID)
{
    IHTMLDocument2 *Document = CreateDocument(), *Node = NULL, *Again = NULL;
    IServiceProvider *Services = NULL;
    IOleCommandTarget *Command = NULL;
    IActiveScriptSite *Site = NULL;
    IHTMLWindow2 *Window = NULL;
    IUnknown *Item = NULL;
    ITypeInfo *Info = NULL;
    VARIANT Out;
    BSTR State = NULL;
    HRESULT hr;

    if (!Document)
        return;
    LoadText(Document, ParentPage);
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow %08lx\n", hr);
    if (!Window)
        goto Done;
    hr = IHTMLWindow2_get_document(Window, &Node);
    ok(hr == S_OK && Node, "get_document %08lx\n", hr);
    if (!Node)
        goto Done;
    /* Wine htmldoc.c test_doc_load: the window's document node is not the document object */
    ok(!SameObject((IUnknown *)Node, (IUnknown *)Document), "window.document is the document object\n");
    hr = IHTMLWindow2_get_document(Window, &Again);
    ok(hr == S_OK && Again && SameObject((IUnknown *)Again, (IUnknown *)Node), "a second get_document %08lx differs\n", hr);
    if (Again)
        IHTMLDocument2_Release(Again);
    ok(ReadyState((IUnknown *)Node) == READYSTATE_COMPLETE, "the node readyState is %ld\n", ReadyState((IUnknown *)Node));

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IServiceProvider, (VOID **)&Services);
    ok(hr == S_OK, "document IServiceProvider %08lx\n", hr);
    if (Services)
    {
        hr = IServiceProvider_QueryService(Services, &IID_IActiveScriptSite, &IID_IOleCommandTarget, (VOID **)&Command);
        /* Wine htmldoc.c test_HTMLDocument_StreamLoad: the document object has no script site */
        ok(hr == E_NOINTERFACE && !Command, "document QueryService(IActiveScriptSite) %08lx\n", hr);
        if (Command)
            IOleCommandTarget_Release(Command);
        Command = NULL;
        IServiceProvider_Release(Services);
        Services = NULL;
    }
    hr = IHTMLDocument2_QueryInterface(Node, &IID_IServiceProvider, (VOID **)&Services);
    ok(hr == S_OK, "node IServiceProvider %08lx\n", hr);
    if (Services)
    {
        hr = IServiceProvider_QueryService(Services, &IID_IActiveScriptSite, &IID_IOleCommandTarget, (VOID **)&Command);
        ok(hr == S_OK && Command, "node QueryService(IActiveScriptSite) %08lx\n", hr);
        IServiceProvider_Release(Services);
    }
    if (Command)
    {
        hr = IOleCommandTarget_QueryInterface(Command, &IID_IActiveScriptSite, (VOID **)&Site);
        ok(hr == S_OK && Site, "the script site command target has no IActiveScriptSite %08lx\n", hr);
        VariantInit(&Out);
        hr = IOleCommandTarget_Exec(Command, &CGID_ScriptSite, CMDID_SCRIPTSITE_SECURITY_WINDOW, 0, NULL, &Out);
        /* Not confirmed on Windows 11: Wine script.c OleCommandTarget_Exec answers the outer window */
        ok(hr == S_OK && V_VT(&Out) == VT_DISPATCH && SameObject((IUnknown *)V_DISPATCH(&Out), (IUnknown *)Window),
           "CMDID_SCRIPTSITE_SECURITY_WINDOW %08lx vt %d\n", hr, V_VT(&Out));
        VariantClear(&Out);
        IOleCommandTarget_Release(Command);
    }
    if (Site)
    {
        hr = IActiveScriptSite_GetItemInfo(Site, L"window", SCRIPTINFO_IUNKNOWN | SCRIPTINFO_ITYPEINFO, &Item, &Info);
        /* Not confirmed on Windows 11: IActiveScriptSite::GetItemInfo documentation */
        ok(hr == S_OK && Item && Info && SameObject(Item, (IUnknown *)Window), "GetItemInfo(window) %08lx\n", hr);
        if (Item)
            IUnknown_Release(Item);
        if (Info)
            ITypeInfo_Release(Info);
        Item = NULL;
        hr = IActiveScriptSite_GetItemInfo(Site, L"nothing", SCRIPTINFO_IUNKNOWN, &Item, NULL);
        ok(hr == TYPE_E_ELEMENTNOTFOUND && !Item, "GetItemInfo(nothing) %08lx\n", hr);
        hr = IActiveScriptSite_GetItemInfo(Site, L"window", 0, &Item, NULL);
        ok(hr == E_INVALIDARG, "GetItemInfo with no mask %08lx\n", hr);
        IActiveScriptSite_Release(Site);
    }

    IHTMLWindow2_Release(Window);
    Window = NULL;
    IHTMLDocument2_Release(Document);
    Document = NULL;
    hr = IHTMLDocument2_get_readyState(Node, &State);
    /* Wine htmldoc.c test_doc_load: a node outliving its document object is uninitialized */
    ok(hr == S_OK && State && !wcscmp(State, L"uninitialized"), "orphan node readyState %08lx \"%ls\"\n", hr,
       State ? State : L"(null)");
    SysFreeString(State);
Done:
    if (Node)
        IHTMLDocument2_Release(Node);
    if (Window)
        IHTMLWindow2_Release(Window);
    if (Document)
        IHTMLDocument2_Release(Document);
}

static VOID TestLocationOutlivesDocument(VOID)
{
    IHTMLDocument2 *Document;
    IHTMLLocation *Location = NULL;
    BSTR Text = NULL;
    HRESULT hr;

    Document = CreateDocument();
    if (!Document)
        return;
    hr = IHTMLDocument2_get_location(Document, &Location);
    ok(hr == S_OK && Location, "get_location returned %08lx %p\n", hr, Location);
    IHTMLDocument2_Release(Document);
    if (!Location)
        return;
    hr = IHTMLLocation_get_href(Location, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"about:blank"), "released document location href %08lx \"%ls\"\n", hr,
       Text ? Text : L"(null)");
    SysFreeString(Text);
    Text = NULL;
    hr = IHTMLLocation_get_protocol(Location, &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"about:"), "released document location protocol %08lx \"%ls\"\n", hr,
       Text ? Text : L"(null)");
    SysFreeString(Text);
    IHTMLLocation_Release(Location);
}

static VOID TestFrameIndexes(VOID)
{
    IHTMLDocument2 *Document = CreateDocument();

    if (!Document)
        return;
    LoadText(Document, IndexPage);
    ok(TitleIs(Document, L"true,true,true,true,object,true,true"), "indexing the window did not reach its frames\n");
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentWindowExtras)
{
    OleInitialize(NULL);
    TestModalDialog();
    TestQuitDuringFetch();
    TestFrames();
    TestFrameIndexes();
    TestCacheDate();
    TestSecurity();
    TestDocumentNode();
    TestLocationOutlivesDocument();
    OleUninitialize();
}
