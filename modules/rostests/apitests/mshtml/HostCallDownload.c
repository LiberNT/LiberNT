/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A script file whose download ends while the page's script is inside a call to the host runs after that call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <winsock2.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <tlhelp32.h>
#include <ndk/psfuncs.h>

#define MAX_THREADS 256
#define WATCHDOG_ID 77

typedef struct _HOST
{
    IOleClientSite IOleClientSite;
    IDocHostUIHandler IDocHostUIHandler;
    IDispatch IDispatch;
} HOST;

static HMODULE g_EngineModule;
static DWORD g_Known[MAX_THREADS];
static ULONG g_KnownCount, g_Marks, g_Waits, g_Ended, g_Dones, g_Timers;
static BOOL g_Expired;

static BOOL IsEngineThread(DWORD Id)
{
    HANDLE Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, Id);
    HMODULE Module = NULL;
    PVOID Start = NULL;

    if (!Thread)
        return FALSE;
    if (NT_SUCCESS(NtQueryInformationThread(Thread, ThreadQuerySetWin32StartAddress, &Start, sizeof(Start), NULL)))
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, Start, &Module);
    CloseHandle(Thread);
    return Module && Module == g_EngineModule;
}

static ULONG EngineThreads(DWORD *Ids)
{
    THREADENTRY32 Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    ULONG Count = 0;
    BOOL More;

    for (More = Thread32First(Snapshot, &Entry); More && Count < MAX_THREADS; More = Thread32Next(Snapshot, &Entry))
    {
        if (Entry.th32OwnerProcessID == GetCurrentProcessId() && IsEngineThread(Entry.th32ThreadID))
            Ids[Count++] = Entry.th32ThreadID;
    }
    CloseHandle(Snapshot);
    return Count;
}

static VOID WaitForThreadEnd(DWORD Id)
{
    HANDLE Thread = OpenThread(SYNCHRONIZE, FALSE, Id);
    MSG Message;

    if (!Thread)
        return;
    while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
        PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    CloseHandle(Thread);
}

static VOID WaitForDownloads(VOID)
{
    DWORD Ids[MAX_THREADS];
    ULONG Count = EngineThreads(Ids), Index, Known;

    for (Index = 0; Index < Count; Index++)
    {
        for (Known = 0; Known < g_KnownCount && g_Known[Known] != Ids[Index]; Known++);
        if (Known < g_KnownCount)
            continue;
        WaitForThreadEnd(Ids[Index]);
        g_Ended++;
    }
}

static HRESULT HostQuery(HOST *Host, REFIID Iid, VOID **Object)
{
    *Object = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IOleClientSite))
        *Object = &Host->IOleClientSite;
    else if (IsEqualIID(Iid, &IID_IDocHostUIHandler))
        *Object = &Host->IDocHostUIHandler;
    return *Object ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI SiteQI(IOleClientSite *iface, REFIID Iid, VOID **Object)
{
    return HostQuery(CONTAINING_RECORD(iface, HOST, IOleClientSite), Iid, Object);
}
static ULONG WINAPI SiteAddRef(IOleClientSite *iface) { return 2; }
static ULONG WINAPI SiteRelease(IOleClientSite *iface) { return 1; }
static HRESULT WINAPI SiteSaveObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteGetMoniker(IOleClientSite *iface, DWORD Assign, DWORD Which, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
static HRESULT WINAPI SiteGetContainer(IOleClientSite *iface, IOleContainer **Container) { *Container = NULL; return E_FAIL; }
static HRESULT WINAPI SiteShowObject(IOleClientSite *iface) { return S_OK; }
static HRESULT WINAPI SiteOnShowWindow(IOleClientSite *iface, BOOL Show) { return S_OK; }
static HRESULT WINAPI SiteRequestNewObjectLayout(IOleClientSite *iface) { return S_OK; }

static const IOleClientSiteVtbl SiteVtbl = {
    SiteQI, SiteAddRef, SiteRelease, SiteSaveObject, SiteGetMoniker, SiteGetContainer, SiteShowObject, SiteOnShowWindow,
    SiteRequestNewObjectLayout
};

static HRESULT WINAPI UiQI(IDocHostUIHandler *iface, REFIID Iid, VOID **Object)
{
    return HostQuery(CONTAINING_RECORD(iface, HOST, IDocHostUIHandler), Iid, Object);
}
static ULONG WINAPI UiAddRef(IDocHostUIHandler *iface) { return 2; }
static ULONG WINAPI UiRelease(IDocHostUIHandler *iface) { return 1; }
static HRESULT WINAPI UiShowContextMenu(IDocHostUIHandler *iface, DWORD Id, POINT *Point, IUnknown *Reserved, IDispatch *Dispatch) { return S_FALSE; }
static HRESULT WINAPI UiGetHostInfo(IDocHostUIHandler *iface, DOCHOSTUIINFO *Info) { return E_NOTIMPL; }
static HRESULT WINAPI UiShowUI(IDocHostUIHandler *iface, DWORD Id, IOleInPlaceActiveObject *Active, IOleCommandTarget *Target,
                               IOleInPlaceFrame *Frame, IOleInPlaceUIWindow *Window) { return S_OK; }
static HRESULT WINAPI UiHideUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI UiUpdateUI(IDocHostUIHandler *iface) { return S_OK; }
static HRESULT WINAPI UiEnableModeless(IDocHostUIHandler *iface, BOOL Enable) { return S_OK; }
static HRESULT WINAPI UiOnDocWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI UiOnFrameWindowActivate(IDocHostUIHandler *iface, BOOL Activate) { return S_OK; }
static HRESULT WINAPI UiResizeBorder(IDocHostUIHandler *iface, LPCRECT Border, IOleInPlaceUIWindow *Window, BOOL Frame) { return S_OK; }
static HRESULT WINAPI UiTranslateAccelerator(IDocHostUIHandler *iface, LPMSG Message, const GUID *Group, DWORD Id) { return S_FALSE; }
static HRESULT WINAPI UiGetOptionKeyPath(IDocHostUIHandler *iface, LPOLESTR *Key, DWORD Reserved) { *Key = NULL; return S_OK; }
static HRESULT WINAPI UiGetDropTarget(IDocHostUIHandler *iface, IDropTarget *Drop, IDropTarget **Result) { *Result = NULL; return E_NOTIMPL; }
static HRESULT WINAPI UiGetExternal(IDocHostUIHandler *iface, IDispatch **Dispatch)
{
    *Dispatch = &CONTAINING_RECORD(iface, HOST, IDocHostUIHandler)->IDispatch;
    return S_OK;
}
static HRESULT WINAPI UiTranslateUrl(IDocHostUIHandler *iface, DWORD Translate, LPWSTR In, LPWSTR *Out) { *Out = NULL; return S_FALSE; }
static HRESULT WINAPI UiFilterDataObject(IDocHostUIHandler *iface, IDataObject *In, IDataObject **Out) { *Out = NULL; return S_FALSE; }

static const IDocHostUIHandlerVtbl UiVtbl = {
    UiQI, UiAddRef, UiRelease, UiShowContextMenu, UiGetHostInfo, UiShowUI, UiHideUI, UiUpdateUI, UiEnableModeless,
    UiOnDocWindowActivate, UiOnFrameWindowActivate, UiResizeBorder, UiTranslateAccelerator, UiGetOptionKeyPath,
    UiGetDropTarget, UiGetExternal, UiTranslateUrl, UiFilterDataObject
};

static HRESULT WINAPI ExternalQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    *Object = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) ? iface : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI ExternalAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI ExternalRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI ExternalGetTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI ExternalGetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }

static HRESULT WINAPI ExternalGetIDsOfNames(IDispatch *iface, REFIID Riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    static const PCWSTR Members[] = { L"mark", L"wait", L"done", L"timer" };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Members); Index++)
    {
        if (Count == 1 && !wcscmp(Names[0], Members[Index]))
        {
            Ids[0] = Index + 1;
            return S_OK;
        }
    }
    Ids[0] = DISPID_UNKNOWN;
    return DISP_E_UNKNOWNNAME;
}

static HRESULT WINAPI ExternalInvoke(IDispatch *iface, DISPID Id, REFIID Riid, LCID Lcid, WORD Flags,
                                     DISPPARAMS *Parameters, VARIANT *Result, EXCEPINFO *Error, UINT *Argument)
{
    if (Result)
        VariantInit(Result);
    if (!(Flags & DISPATCH_METHOD))
        return DISP_E_MEMBERNOTFOUND;
    switch (Id)
    {
        case 1:
            g_Marks++;
            g_KnownCount = EngineThreads(g_Known);
            return S_OK;
        case 2:
            g_Waits++;
            WaitForDownloads();
            return S_OK;
        case 3:
            g_Dones++;
            return S_OK;
        case 4:
            g_Timers++;
            return S_OK;
    }
    return DISP_E_MEMBERNOTFOUND;
}

static const IDispatchVtbl ExternalVtbl = {
    ExternalQI, ExternalAddRef, ExternalRelease, ExternalGetTypeInfoCount, ExternalGetTypeInfo, ExternalGetIDsOfNames,
    ExternalInvoke
};

static DWORD WINAPI ServerThread(LPVOID Parameter)
{
    static const CHAR Answer[] = "HTTP/1.1 200 OK\r\nContent-Type: application/javascript\r\nContent-Length: 16\r\n"
                                 "Connection: close\r\n\r\nexternal.done();";
    SOCKET Listener = (SOCKET)Parameter, Client;
    CHAR Request[4096];
    int Length = 0, Read;

    Client = accept(Listener, NULL, NULL);
    if (Client == INVALID_SOCKET)
        return 1;
    while (Length < (int)sizeof(Request) - 1 && (Read = recv(Client, Request + Length, sizeof(Request) - 1 - Length, 0)) > 0)
    {
        Length += Read;
        Request[Length] = 0;
        if (strstr(Request, "\r\n\r\n"))
            break;
    }
    send(Client, Answer, sizeof(Answer) - 1, 0);
    shutdown(Client, SD_SEND);
    while (recv(Client, Request, sizeof(Request), 0) > 0);
    closesocket(Client);
    return 0;
}

static VOID CALLBACK Watchdog(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    g_Expired = TRUE;
}

static VOID LoadPage(USHORT Port)
{
    HOST Host = { { &SiteVtbl }, { &UiVtbl }, { &ExternalVtbl } };
    IPersistStreamInit *Persist = NULL;
    IHTMLDocument2 *Document = NULL;
    IOleObject *Object = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    CHAR Page[1024] = { 0 };
    UINT_PTR Timer;
    MSG Message;
    HRESULT hr;

    _snprintf(Page, sizeof(Page) - 1,
                    "<html><body><script>\n"
                    "external.mark();\n"
                    "setTimeout(function () { external.timer(); }, 0);\n"
                    "var late = document.createElement('script');\n"
                    "late.src = 'http://127.0.0.1:%u/late.js';\n"
                    "document.body.appendChild(late);\n"
                    "external.wait();\n"
                    "</script></body></html>", Port);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)Document->lpVtbl->QueryInterface, &g_EngineModule);
    ok(g_EngineModule != NULL, "the document belongs to no module\n");
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleObject, (VOID **)&Object);
    ok(hr == S_OK, "QueryInterface(IOleObject) returned %08lx\n", hr);
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Object && Persist && Stream)
    {
        hr = IOleObject_SetClientSite(Object, &Host.IOleClientSite);
        ok(hr == S_OK, "SetClientSite returned %08lx\n", hr);
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "Load returned %08lx\n", hr);
        /* Reached only by a failing run: the lost signal leaves the page asleep for good */
        Timer = SetTimer(NULL, WATCHDOG_ID, 15000, Watchdog);
        while ((!g_Dones || !g_Timers) && !g_Expired && GetMessageW(&Message, NULL, 0, 0) > 0)
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        KillTimer(NULL, Timer);
        ok(g_Marks == 1, "external.mark ran %lu times\n", g_Marks);
        ok(g_Waits == 1, "external.wait ran %lu times\n", g_Waits);
        ok(g_Dones == 1, "the late script ran %lu times\n", g_Dones);
        ok(g_Timers == 1, "the timer ran %lu times\n", g_Timers);
        ok(!g_Expired, "the page slept until the watchdog\n");
        trace("downloads that ended inside the call: %lu\n", g_Ended);
        IOleObject_SetClientSite(Object, NULL);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    if (Object)
        IOleObject_Release(Object);
    IHTMLDocument2_Release(Document);
}

START_TEST(HostCallDownload)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;
    HANDLE Server;
    WSADATA Data;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (Listener == INVALID_SOCKET || bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        listen(Listener, 1) || getsockname(Listener, (struct sockaddr *)&Address, &Length))
    {
        skip("no local socket, error %d\n", WSAGetLastError());
        return;
    }
    Server = CreateThread(NULL, 0, ServerThread, (LPVOID)Listener, 0, NULL);
    ok(Server != NULL, "CreateThread failed\n");
    LoadPage(ntohs(Address.sin_port));
    closesocket(Listener);
    WaitForSingleObject(Server, INFINITE);
    CloseHandle(Server);
    WSACleanup();
    CoUninitialize();
}
