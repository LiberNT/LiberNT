/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     XMLHttpRequest: a request that ends while the synchronous request of another document is in
 *              progress is handed to its handler only after that send returned, and a send starts its request
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <urlmon.h>
#include <mshtml.h>

static const CLSID CLSID_FakeHttp = { 0x3b9e7d04, 0xc25a, 0x4f73, { 0x9e, 0x41, 0xd8, 0x6c, 0x2a, 0xb5, 0x71, 0xe0 } };

static const CHAR PageA[] = "<html><head><title>a</title></head><body>a</body></html>";
static const CHAR PageB[] = "<html><head><title>b</title></head><body>b</body></html>";
static const CHAR SlowText[] = "slow text";
/* By the last piece a wrong engine has run the handler of the other document inside the send */
#define PIECES 16
static const CHAR QuickText[] =
    "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678"
    "9012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567";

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

/* ---------------- a fake http: protocol: one answer is held back until the synchronous request starts ---------------- */

typedef struct
{
    IInternetProtocolEx IInternetProtocolEx;
    LONG Refs;
    IInternetProtocolSink *Sink;
    BOOL Slow, Quick;
    const CHAR *Data;
    ULONG Size;
    ULONG Offset;
    ULONG Piece;
} FAKE_PROTOCOL;

static FAKE_PROTOCOL *g_Slow, *g_Quick;
static BOOL g_LateAnswer;
static BOOL g_SlowReleased;

static HRESULT WINAPI ProtocolQI(IInternetProtocolEx *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IInternetProtocolRoot) ||
        IsEqualIID(Iid, &IID_IInternetProtocol) || IsEqualIID(Iid, &IID_IInternetProtocolEx))
    {
        *Object = iface;
        IInternetProtocolEx_AddRef(iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ProtocolAddRef(IInternetProtocolEx *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx)->Refs);
}
static ULONG WINAPI ProtocolRelease(IInternetProtocolEx *iface)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    LONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
    {
        if (g_Slow == This)
            g_Slow = NULL;
        if (g_Quick == This)
            g_Quick = NULL;
        if (This->Sink)
            IInternetProtocolSink_Release(This->Sink);
        HeapFree(GetProcessHeap(), 0, This);
    }
    return Refs;
}
static HRESULT WINAPI ProtocolStart(IInternetProtocolEx *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *BindInfo, DWORD Flags, HANDLE_PTR Reserved)
{
    ok(0, "unexpected Start\n");
    return E_NOTIMPL;
}

static VOID ReportPiece(FAKE_PROTOCOL *This, BOOL Last)
{
    ULONG Available = (This->Piece + 1) * This->Size / PIECES - This->Offset;

    IInternetProtocolSink_ReportData(This->Sink, BSCF_FIRSTDATANOTIFICATION | (Last ? BSCF_LASTDATANOTIFICATION : 0),
                                     Available, Last ? This->Size : This->Size * 2);
}

static HRESULT WINAPI ProtocolContinue(IInternetProtocolEx *iface, PROTOCOLDATA *Data)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    PROTOCOLDATA Again = { PI_FORCE_ASYNC };

    if (!This->Sink)
        return S_OK;
    IInternetProtocolSink_ReportProgress(This->Sink, BINDSTATUS_MIMETYPEAVAILABLE, L"text/plain");
    if (This->Slow && !g_SlowReleased)
        return S_OK;
    if (This->Quick && This->Piece < PIECES)
    {
        ReportPiece(This, This->Piece + 1 == PIECES);
        This->Piece++;
        if (This->Piece < PIECES)
            IInternetProtocolSink_Switch(This->Sink, &Again);
        return S_OK;
    }
    IInternetProtocolSink_ReportData(This->Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION |
                                     BSCF_DATAFULLYAVAILABLE, This->Size, This->Size);
    IInternetProtocolSink_ReportResult(This->Sink, S_OK, 0, NULL);
    return S_OK;
}
static HRESULT WINAPI ProtocolAbort(IInternetProtocolEx *iface, HRESULT Reason, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolTerminate(IInternetProtocolEx *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocolEx *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocolEx *iface) { return E_NOTIMPL; }

static HRESULT WINAPI ProtocolRead(IInternetProtocolEx *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    ULONG Count = min(Size, This->Size - This->Offset);

    if (This->Quick && This->Piece < PIECES)
        Count = min(Count, (This->Piece * This->Size / PIECES) - This->Offset);
    memcpy(Buffer, This->Data + This->Offset, Count);
    This->Offset += Count;
    if (Read)
        *Read = Count;
    if (!Count && This->Offset < This->Size)
        return E_PENDING;
    return This->Offset < This->Size ? S_OK : S_FALSE;
}
static HRESULT WINAPI ProtocolSeek(IInternetProtocolEx *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolLock(IInternetProtocolEx *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolUnlock(IInternetProtocolEx *iface) { return S_OK; }

static HRESULT WINAPI ProtocolStartEx(IInternetProtocolEx *iface, IUri *Uri, IInternetProtocolSink *Sink,
                                      IInternetBindInfo *BindInfo, DWORD Flags, HANDLE *Reserved)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocolEx);
    PROTOCOLDATA Again = { PI_FORCE_ASYNC };
    BSTR Url = NULL;

    This->Sink = Sink;
    IInternetProtocolSink_AddRef(Sink);
    IUri_GetDisplayUri(Uri, &Url);
    This->Slow = Url && wcsstr(Url, L"slow.txt");
    This->Quick = Url && wcsstr(Url, L"quick.txt");
    This->Data = This->Slow ? SlowText : This->Quick ? QuickText : wcsstr(Url, L"b.html") ? PageB : PageA;
    This->Size = (ULONG)strlen(This->Data);
    SysFreeString(Url);
    if (This->Slow)
        g_Slow = This;
    if (This->Quick)
    {
        g_Quick = This;
        /* the synchronous request has started: the held answer of the other document is given now */
        if (!g_LateAnswer)
        {
            g_SlowReleased = TRUE;
            if (g_Slow && g_Slow->Sink)
                IInternetProtocolSink_Switch(g_Slow->Sink, &Again);
        }
    }
    IInternetProtocolSink_Switch(Sink, &Again);
    return E_PENDING;
}

static const IInternetProtocolExVtbl ProtocolVtbl = {
    ProtocolQI, ProtocolAddRef, ProtocolRelease, ProtocolStart, ProtocolContinue, ProtocolAbort, ProtocolTerminate,
    ProtocolSuspend, ProtocolResume, ProtocolRead, ProtocolSeek, ProtocolLock, ProtocolUnlock, ProtocolStartEx
};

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
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Protocol));
    if (!Protocol)
        return E_OUTOFMEMORY;
    Protocol->IInternetProtocolEx.lpVtbl = &ProtocolVtbl;
    Protocol->Refs = 1;
    hr = IInternetProtocolEx_QueryInterface(&Protocol->IInternetProtocolEx, Iid, Object);
    IInternetProtocolEx_Release(&Protocol->IInternetProtocolEx);
    return hr;
}
static HRESULT WINAPI FactoryLock(IClassFactory *iface, BOOL Lock) { return S_OK; }

static const IClassFactoryVtbl FactoryVtbl = { FactoryQI, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock };
static IClassFactory g_Factory = { &FactoryVtbl };

static IInternetSession *RegisterFakeHttp(VOID)
{
    IInternetSession *Session = NULL;
    HRESULT hr;

    hr = CoInternetGetSession(0, &Session, 0);
    ok(hr == S_OK && Session, "CoInternetGetSession returned %08lx\n", hr);
    if (!Session)
        return NULL;
    hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_FakeHttp, L"http", 0, NULL, 0);
    ok(hr == S_OK, "RegisterNameSpace(http) returned %08lx\n", hr);
    return Session;
}

static VOID UnregisterFakeHttp(IInternetSession *Session)
{
    if (!Session)
        return;
    IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"http");
    IInternetSession_Release(Session);
}

/* ---------------- the two requests ---------------- */

static IHTMLXMLHttpRequest *g_AsyncXhr, *g_SyncXhr;
static BOOL g_InSyncSend, g_AsyncDone, g_AsyncInSend, g_SyncDone;
static LONG g_AsyncState;
static HANDLE g_Settled;
static DWORD g_MainThread;

static HRESULT WINAPI HandlerQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI HandlerAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI HandlerRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI HandlerTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI HandlerTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerIds(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }

static HRESULT WINAPI AsyncInvoke(IDispatch *iface, DISPID Member, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                  VARIANT *Result, EXCEPINFO *Excep, UINT *ArgErr)
{
    g_AsyncState = -1;
    if (g_AsyncXhr)
        IHTMLXMLHttpRequest_get_readyState(g_AsyncXhr, &g_AsyncState);
    if (g_AsyncState != 4)
        return S_OK;
    g_AsyncDone = TRUE;
    if (g_InSyncSend)
        g_AsyncInSend = TRUE;
    if (g_Settled)
        SetEvent(g_Settled);
    return S_OK;
}
static HRESULT WINAPI SyncInvoke(IDispatch *iface, DISPID Member, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                 VARIANT *Result, EXCEPINFO *Excep, UINT *ArgErr)
{
    LONG State = -1;

    if (g_SyncXhr)
        IHTMLXMLHttpRequest_get_readyState(g_SyncXhr, &State);
    if (State == 4 && g_InSyncSend)
        g_SyncDone = TRUE;
    return S_OK;
}

static const IDispatchVtbl AsyncVtbl = {
    HandlerQI, HandlerAddRef, HandlerRelease, HandlerTypeInfoCount, HandlerTypeInfo, HandlerIds, AsyncInvoke
};
static const IDispatchVtbl SyncVtbl = {
    HandlerQI, HandlerAddRef, HandlerRelease, HandlerTypeInfoCount, HandlerTypeInfo, HandlerIds, SyncInvoke
};
static IDispatch g_AsyncHandler = { &AsyncVtbl };
static IDispatch g_SyncHandler = { &SyncVtbl };

static IHTMLXMLHttpRequest *CreateRequest(IHTMLDocument2 *Document, IDispatch *Handler, LPCWSTR Url, BOOL Async)
{
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow5 *Window5 = NULL;
    IHTMLXMLHttpRequestFactory *Factory = NULL;
    IHTMLXMLHttpRequest *Request = NULL;
    VARIANT Value, Empty, Mode;
    BSTR Method, Address;

    V_VT(&Mode) = VT_BOOL;
    V_BOOL(&Mode) = Async ? VARIANT_TRUE : VARIANT_FALSE;
    VariantInit(&Empty);
    IHTMLDocument2_get_parentWindow(Document, &Window);
    if (!Window)
        return NULL;
    IHTMLWindow2_QueryInterface(Window, &IID_IHTMLWindow5, (VOID **)&Window5);
    IHTMLWindow2_Release(Window);
    if (!Window5)
        return NULL;
    VariantInit(&Value);
    IHTMLWindow5_get_XMLHttpRequest(Window5, &Value);
    IHTMLWindow5_Release(Window5);
    if (V_VT(&Value) != VT_DISPATCH || !V_DISPATCH(&Value))
        return NULL;
    IDispatch_QueryInterface(V_DISPATCH(&Value), &IID_IHTMLXMLHttpRequestFactory, (VOID **)&Factory);
    IDispatch_Release(V_DISPATCH(&Value));
    if (!Factory)
        return NULL;
    IHTMLXMLHttpRequestFactory_create(Factory, &Request);
    IHTMLXMLHttpRequestFactory_Release(Factory);
    if (!Request)
        return NULL;
    V_VT(&Value) = VT_DISPATCH;
    V_DISPATCH(&Value) = Handler;
    IHTMLXMLHttpRequest_put_onreadystatechange(Request, Value);
    Method = SysAllocString(L"GET");
    Address = SysAllocString(Url);
    IHTMLXMLHttpRequest_open(Request, Method, Address, Mode, Empty, Empty);
    SysFreeString(Method);
    SysFreeString(Address);
    return Request;
}

/* ---------------- the thread of a request is held until the script waits for it or ends its turn ---------------- */

static HANDLE g_HeldThread;
static BOOL g_HoldThread, g_SendEndedFirst;

static BOOL ReleaseThread(VOID)
{
    HANDLE Thread = InterlockedExchangePointer(&g_HeldThread, NULL);

    if (!Thread)
        return FALSE;
    ResumeThread(Thread);
    CloseHandle(Thread);
    return TRUE;
}

static HANDLE WINAPI HoldCreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start,
                                      LPVOID Parameter, DWORD Flags, LPDWORD Id)
{
    HANDLE Thread, Held;

    if (!g_HoldThread)
        return CreateThread(Security, Stack, Start, Parameter, Flags, Id);
    g_HoldThread = FALSE;
    Thread = CreateThread(Security, Stack, Start, Parameter, Flags | CREATE_SUSPENDED, Id);
    if (!Thread)
        return NULL;
    if (DuplicateHandle(GetCurrentProcess(), Thread, GetCurrentProcess(), &Held, 0, FALSE, DUPLICATE_SAME_ACCESS))
        InterlockedExchangePointer(&g_HeldThread, Held);
    else
        ResumeThread(Thread);
    return Thread;
}

static DWORD WINAPI HoldWaitForSingleObject(HANDLE Object, DWORD Milliseconds)
{
    ReleaseThread();
    return WaitForSingleObject(Object, Milliseconds);
}

/* The script tells the waiting host that the send is over: the other document gets its answer before that */
static BOOL WINAPI HoldSetEvent(HANDLE Event)
{
    PROTOCOLDATA Again = { PI_FORCE_ASYNC };

    if (ReleaseThread())
        g_SendEndedFirst = TRUE;
    if (g_LateAnswer && g_SyncDone && GetCurrentThreadId() != g_MainThread && g_Slow && g_Slow->Sink)
    {
        g_LateAnswer = FALSE;
        g_SlowReleased = TRUE;
        IInternetProtocolSink_Switch(g_Slow->Sink, &Again);
        WaitForSingleObject(g_Settled, INFINITE);
    }
    return SetEvent(Event);
}

/* The engine keeps a copy of the wake event of a page whose answer has to wait */
static BOOL WINAPI HoldDuplicateHandle(HANDLE SourceProcess, HANDLE Source, HANDLE TargetProcess, LPHANDLE Target,
                                       DWORD Access, BOOL Inherit, DWORD Options)
{
    BOOL Result = DuplicateHandle(SourceProcess, Source, TargetProcess, Target, Access, Inherit, Options);

    if (g_SlowReleased && g_Settled)
        SetEvent(g_Settled);
    return Result;
}

static BOOL PatchImport(HMODULE Module, PCSTR Name, PVOID Replacement)
{
    PVOID Original = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), Name);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)((PBYTE)Module + ((PIMAGE_DOS_HEADER)Module)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)((PBYTE)Module + Directory->VirtualAddress);
    DWORD Protection;

    if (!Original || !Directory->VirtualAddress)
        return FALSE;
    for (; Import->Name; Import++)
    {
        PVOID *Entry;

        for (Entry = (PVOID *)((PBYTE)Module + Import->FirstThunk); *Entry; Entry++)
        {
            if (*Entry != Original)
                continue;
            if (!VirtualProtect(Entry, sizeof(*Entry), PAGE_READWRITE, &Protection))
                return FALSE;
            *Entry = Replacement;
            VirtualProtect(Entry, sizeof(*Entry), Protection, &Protection);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID TestStartedBySend(VOID)
{
    HMODULE Engine = GetModuleHandleW(L"lntweb.dll");
    IHTMLDocument2 *Document;
    IHTMLXMLHttpRequest *Async;
    VARIANT Empty;
    HRESULT hr;

    VariantInit(&Empty);
    Document = CreateDocument();
    if (!Document)
        return;
    LoadUrl(Document, L"http://www.lntweb.test/a.html");
    g_SlowReleased = FALSE;
    Async = CreateRequest(Document, &g_AsyncHandler, L"http://www.lntweb.test/slow.txt", TRUE);
    ok(Async != NULL, "no asynchronous XMLHttpRequest\n");
    if (!Async)
    {
        IHTMLDocument2_Release(Document);
        return;
    }
    if (!Engine)
        Engine = GetModuleHandleW(L"lntweb.dll");
    if (Engine)
    {
        ok(PatchImport(Engine, "CreateThread", (PVOID)HoldCreateThread), "CreateThread is not imported\n");
        ok(PatchImport(Engine, "WaitForSingleObject", (PVOID)HoldWaitForSingleObject), "WaitForSingleObject is not imported\n");
        ok(PatchImport(Engine, "SetEvent", (PVOID)HoldSetEvent), "SetEvent is not imported\n");
        g_HoldThread = TRUE;
    }
    hr = IHTMLXMLHttpRequest_send(Async, Empty);
    ok(hr == S_OK, "send(asynchronous) returned %08lx\n", hr);
    ok(!g_HoldThread, "the request was not started on a thread of its own\n");
    ok(!g_SendEndedFirst, "send returned before its request was started\n");
    if (!g_SendEndedFirst)
        ok(g_Slow != NULL, "the protocol of the request was not started\n");
    g_HoldThread = FALSE;
    ReleaseThread();
    IHTMLXMLHttpRequest_abort(Async);
    IHTMLXMLHttpRequest_Release(Async);
    IHTMLDocument2_Release(Document);
}

static VOID TestDeferredCompletion(BOOL Late)
{
    IHTMLDocument2 *DocumentA, *DocumentB;
    IHTMLXMLHttpRequest *Async, *Sync;
    VARIANT Empty;
    HRESULT hr;
    INT i;

    VariantInit(&Empty);
    g_AsyncDone = g_AsyncInSend = g_SyncDone = g_SlowReleased = FALSE;
    g_LateAnswer = Late;
    DocumentA = CreateDocument();
    DocumentB = CreateDocument();
    if (!DocumentA || !DocumentB)
        goto Done;
    LoadUrl(DocumentA, L"http://www.lntweb.test/a.html");
    LoadUrl(DocumentB, L"http://www.lntweb.test/b.html");
    if (!TitleIs(DocumentA, L"a") || !TitleIs(DocumentB, L"b"))
        goto Done;

    Async = CreateRequest(DocumentA, &g_AsyncHandler, L"http://www.lntweb.test/slow.txt", TRUE);
    Sync = CreateRequest(DocumentB, &g_SyncHandler, L"http://www.lntweb.test/quick.txt", FALSE);
    ok(Async != NULL, "no asynchronous XMLHttpRequest\n");
    ok(Sync != NULL, "no synchronous XMLHttpRequest\n");
    if (!Async || !Sync)
        goto Done;
    g_AsyncXhr = Async;
    g_SyncXhr = Sync;

    hr = IHTMLXMLHttpRequest_send(Async, Empty);
    ok(hr == S_OK, "send(asynchronous) returned %08lx\n", hr);

    /* The held answer of the first document is released when the synchronous request of the second one starts. */
    g_InSyncSend = TRUE;
    hr = IHTMLXMLHttpRequest_send(Sync, Empty);
    g_InSyncSend = FALSE;
    ok(hr == S_OK, "send(synchronous) returned %08lx\n", hr);
    ok(g_SyncDone, "the synchronous request did not reach readyState 4 inside its send\n");
    ok(!g_LateAnswer, "the answer of the other document was not released\n");
    ok(!g_AsyncInSend, "late %d: the finished request of the other document was handed to its handler inside the synchronous send\n", Late);

    /* after the send the deferred completion arrives */
    for (i = 0; i < 32 && !g_AsyncDone; i++)
    {
        Pump();
        if (!g_AsyncDone)
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    ok(g_AsyncDone && g_AsyncState == 4, "the finished request of the other document was not handed to its handler after the send (state %ld)\n",
       g_AsyncState);

    IHTMLXMLHttpRequest_Release(Async);
    IHTMLXMLHttpRequest_Release(Sync);
Done:
    g_AsyncXhr = g_SyncXhr = NULL;
    if (DocumentB)
        IHTMLDocument2_Release(DocumentB);
    if (DocumentA)
        IHTMLDocument2_Release(DocumentA);
}

START_TEST(XMLHttpRequestSync)
{
    IInternetSession *Session;

    CoInitialize(NULL);
    Session = RegisterFakeHttp();
    if (Session)
    {
        TestDeferredCompletion(FALSE);
        TestStartedBySend();
        g_MainThread = GetCurrentThreadId();
        g_Settled = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(g_Settled != NULL, "CreateEvent failed, error %lu\n", GetLastError());
        if (g_Settled && GetModuleHandleW(L"lntweb.dll"))
        {
            ok(PatchImport(GetModuleHandleW(L"lntweb.dll"), "DuplicateHandle", (PVOID)HoldDuplicateHandle),
               "DuplicateHandle is not imported\n");
            TestDeferredCompletion(TRUE);
        }
        UnregisterFakeHttp(Session);
    }
    CoUninitialize();
}
