/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Page scripts: QuickJS with a linkedom DOM, on a thread of their own
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntwebp.h"
#include "messagegate.h"
#include "pagerequest.h"
#include "pagetimers.h"
#include "renderpace.h"
#include "resource.h"
#include "scriptscope.h"
#include "scriptlimit.h"
#include "scriptmodule.h"
#include "scriptrejections.h"

#include <objbase.h>
#include <ntsecapi.h>
#include <wininet.h>
#include <shlwapi.h>
#include <urlmon.h>
#include <quickjs.h>
#include <algorithm>
#include <cassert>
#include <cwchar>

#define LNTWEB_SCRIPT_STACK (8 * 1024 * 1024)
#define LNTWEB_SCRIPT_MEMORY (512 * 1024 * 1024)
#define LNTWEB_SCRIPT_TIME_LIMIT 10000
#define LNTWEB_JOB_LIMIT 100000
#define LNTWEB_DEFAULT_USER_AGENT "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"

namespace lntweb
{

struct RequestQueue;

enum class RequestPart
{
    Whole,
    Head,
    Data,
    End,
};

struct RequestJob
{
    LNTWEB_HOST Host = {};
    std::string Method, Url, Headers, Body;
    bool HasBody = false;
    int32_t Id = 0;
    BOOL Done = FALSE;
    ULONG Status = 0;
    PSTR ResponseHeaders = nullptr, Data = nullptr;
    SIZE_T Length = 0;
    std::shared_ptr<RequestQueue> Queue;
    bool ScriptText = false;
    bool Font = false;
    std::shared_ptr<Resources> Cache;
    int Width = 0, Height = 0;
    HANDLE Started = nullptr;
    std::string Text;
    RequestPart Part = RequestPart::Whole;
    /* Set for a request of a page script, which may not read every answer */
    std::unique_ptr<PageRequest> Page;
    PageAnswer Answer;
    std::string Refused;

    ~RequestJob()
    {
        if (Host.Free)
        {
            if (ResponseHeaders)
                Host.Free(Host.Context, ResponseHeaders);
            if (Data)
                Host.Free(Host.Context, Data);
        }
    }
};

static MessageGate Gate;

struct RequestQueue
{
    ~RequestQueue()
    {
        Gate.Remove(this);
        for (RequestJob *Job : Finished)
            delete Job;
        if (Wake)
            CloseHandle(Wake);
    }

    SRWLOCK Lock = SRWLOCK_INIT;
    void Add(RequestJob *Job)
    {
        AcquireSRWLockExclusive(&Lock);
        Gate.Posted(this);
        Finished.push_back(Job);
        ReleaseSRWLockExclusive(&Lock);
        SetEvent(Wake);
    }

    bool Wants(int32_t Id)
    {
        AcquireSRWLockShared(&Lock);
        bool Wanted = !Closed && !Stopped.count(Id);
        ReleaseSRWLockShared(&Lock);
        return Wanted;
    }

    HANDLE Wake = nullptr;
    std::deque<RequestJob *> Finished;
    std::set<int32_t> Stopped;
    bool Closed = false;
};

class Script
{
public:
    ~Script()
    {
        Gate.Remove(this);
        if (Wake)
            CloseHandle(Wake);
        if (Exited)
            CloseHandle(Exited);
    }

    void Run();
    void WaitHost(volatile LONG &Finished);

    HWND View = nullptr;
    DWORD HostThread = 0;
    LONG Sequence = 0;
    LNTWEB_HOST Host = {};
    std::shared_ptr<Resources> Cache;
    std::string Html;
    std::string Url;
    int Dpi = 96;
    volatile LONG Width = 1;
    volatile LONG Height = 1;
    volatile LONG Stopping = 0;
    HANDLE Wake = nullptr;
    HANDLE Exited = nullptr;
    SRWLOCK Lock = SRWLOCK_INIT;
    std::deque<ScriptTask> Tasks;
    std::shared_ptr<RequestQueue> Requests = std::make_shared<RequestQueue>();

    JSRuntime *Runtime = nullptr;
    JSContext *Context = nullptr;
    LNTWEB_REJECTIONS Rejections = {};
    PageTimers Timers;
    ScriptLimit Task;
    ULONGLONG TimeLimit = LNTWEB_SCRIPT_TIME_LIMIT;
    ULONGLONG StepLimit = LNTWEB_SCRIPT_STEPS;
    ULONGLONG Ticks = 1;
    bool TickClock = false;
    bool InTask = false;
    LONG SyncSends = 0;
    RenderPace Pace;

    ULONGLONG Clock() const { return TickClock ? Ticks : GetTickCount64(); }
    bool Dirty = false;
    std::string LastHtml;
    std::string MeasuredHtml;
    bool MeasuredLast = false;
    bool NewPictures = false;
    bool Shown = false;
    unsigned FontChanges = 0;
    size_t MeasuredFonts = 0;
    MeasuredPage<LoadResult> Measured;
    std::unique_ptr<LoadResult> Returned;
    std::shared_ptr<LayoutSnapshot> Snapshot;
    DocumentInfo Info;

    void Measure();
    std::unique_ptr<LoadResult> BuildPage(const std::string &Text, size_t Fonts);
    void Draw();
    void StartPictures();

    bool Stopped() const { return Stopping != 0; }
    bool PostTimer(int32_t Id) { return PostMessageW(View, WM_LNTWEB_TIMER, (WPARAM)Sequence, (LPARAM)Id) != FALSE; }
    void MessageSent() { Gate.Sent(this); }
    void RunTimer(int32_t Id);

private:
    bool Install();
    bool Eval(const std::string &Code, const char *Name);
    bool EvalResource(int Id, const char *Name);
    JSValue CallGlobal(const char *Name, int Count, JSValueConst *Arguments, bool Limited = true);
    void DrainJobs();
    void Dispatch(const ScriptTask &Task);
    void Evaluate(EvalRequest &Request);
    std::string Serialize(LONG &Stamp);
    void FireTimers();
    void FinishRequests();
    void ReceiveRequest(const RequestJob &Job);
    void CloseSyncSends();
    void Render(bool First);
    void Post(const std::string &Text, bool Scripted, bool Rerender, LONG Stamp);

public:
    ScriptValue ToValue(JSValueConst Value);
    JSValue FromValue(const ScriptValue &Value);
};

struct ScriptTurn
{
    explicit ScriptTurn(Script *Self, bool Limited = true) : m_Self(Self), m_Outer(Self ? Self->Task : ScriptLimit())
    {
        if (!Self)
            return;
        Self->Task.Start(Self->Clock());
        if (!Limited)
            Self->Task.Stop();
    }
    ~ScriptTurn()
    {
        if (!m_Self)
            return;
        m_Outer.Join(m_Self->Task);
        m_Self->Task = m_Outer;
    }
    Script *m_Self;
    ScriptLimit m_Outer;
};

static std::string
ToString(JSContext *Context, JSValueConst Value)
{
    size_t Length = 0;
    const char *Text = JS_ToCStringLen(Context, &Length, Value);
    std::string Result;

    if (Text)
    {
        Result.assign(Text, Length);
        JS_FreeCString(Context, Text);
    }
    return Result;
}

static Script *
Owner(JSContext *Context)
{
    return (Script *)JS_GetContextOpaque(Context);
}

/* The page only sees the lines of its own scripts in a stack */
static std::string
PageStack(const std::string &Text)
{
    std::string Result;

    for (size_t Start = 0; Start < Text.size();)
    {
        size_t End = std::min(Text.find('\n', Start), Text.size());
        std::string Line = Text.substr(Start, End - Start);

        if (Line.compare(0, 7, "    at ") != 0 || (Line.find("(bootstrap.js:") == std::string::npos &&
                                                   Line != "    at evalScript (native)" && Line != "    at evalModule (native)"))
        {
            Result += (Result.empty() ? "" : "\n") + Line;
        }
        Start = End + 1;
    }
    return Result;
}

static void
Report(const Script *Self, const std::string &Text, ULONG Level = LNTWEB_CONSOLE_ERROR)
{
    OutputDebugStringA(("lntweb: " + Text + "\n").c_str());
    if (Self && Self->Host.Console)
        Self->Host.Console(Self->Host.Context, Level, PageStack(Text).c_str());
}

static void NotifyError(Script *Self, JSContext *Context, JSValueConst Error, const char *Where);

static bool
PageToldError(JSContext *Context, JSValueConst Error)
{
    Script *Self = Owner(Context);

    if (!Self || Self->Stopping || !Self->Info.Browser || JS_IsUncatchableError(Error))
        return false;
    ScriptTurn Turn(Self);
    return LntWebTellError(Context, Error);
}

static void
ReportException(JSContext *Context, const char *Where)
{
    Script *Self = Owner(Context);
    JSValue Error = JS_GetException(Context);

    if ((Self && Self->Stopping) || PageToldError(Context, Error))
    {
        JS_FreeValue(Context, Error);
        return;
    }
    std::string Text = std::string("script error in ") + (Where ? Where : "page") + ": " + ToString(Context, Error);

    if (JS_IsObject(Error))
    {
        JSValue Stack = JS_GetPropertyStr(Context, Error, "stack");
        if (JS_IsString(Stack))
            Text += "\n" + ToString(Context, Stack);
        JS_FreeValue(Context, Stack);
    }
    Report(Self, Text);
    NotifyError(Self, Context, Error, Where);
    JS_FreeValue(Context, Error);
}

static int
Interrupt(JSContext *, void *Opaque)
{
    Script *Self = (Script *)Opaque;

    if (Self->Stopping)
        return 1;
    if (Self->TickClock)
        Self->Ticks++;
    Self->Task.Step();
    return Self->Task.Exceeded(Self->Clock(), Self->TimeLimit, Self->StepLimit);
}

static bool
LoadText(int Id, std::string &Text)
{
    HRSRC Resource = FindResourceW(Module, MAKEINTRESOURCEW(Id), RT_RCDATA);
    HGLOBAL Handle = Resource ? LoadResource(Module, Resource) : nullptr;
    const char *Data = Handle ? (const char *)LockResource(Handle) : nullptr;

    if (!Data)
        return false;
    Text.assign(Data, SizeofResource(Module, Resource));
    return true;
}

static bool
SetLayout(JSContext *Context)
{
    std::string Text;
    JSValue Layout, Global;

    if (!LoadText(IDR_IELAYOUT, Text))
        return false;
    Layout = JS_ParseJSON(Context, Text.c_str(), Text.size(), "ielayout.json");
    if (JS_IsException(Layout))
    {
        JS_FreeValue(Context, JS_GetException(Context));
        return false;
    }
    Global = JS_GetGlobalObject(Context);
    JS_SetPropertyStr(Context, Global, "__lntIeLayout", Layout);
    JS_FreeValue(Context, Global);
    return true;
}

static SRWLOCK CompiledLock = SRWLOCK_INIT;
static std::map<int, std::shared_ptr<const std::vector<uint8_t>>> CompiledCode;

/* Event calls of other scripts are held back while the thread of the view waits for a synchronous request */
struct PendingHost;
struct ParkedCall
{
    HWND View;
    LONG Sequence;
    PendingHost *Pending;
};
/* A count of zero is a send whose host call has not returned to its caller yet */
static SRWLOCK SyncRequestLock = SRWLOCK_INIT;
static std::map<DWORD, std::pair<LONG, HWND>> SyncRequests;
static std::map<DWORD, LONG> HostWaits;
static std::map<DWORD, std::vector<HANDLE>> DeferredWakes;
static std::map<DWORD, std::vector<ParkedCall>> ParkedCalls;

static void
BeginSyncRequest(DWORD Thread, HWND View)
{
    AcquireSRWLockExclusive(&SyncRequestLock);
    SyncRequests[Thread].first++;
    SyncRequests[Thread].second = View;
    ReleaseSRWLockExclusive(&SyncRequestLock);
}

static void
EndSyncRequest(DWORD Thread)
{
    AcquireSRWLockExclusive(&SyncRequestLock);
    auto Entry = SyncRequests.find(Thread);
    assert(Entry != SyncRequests.end() && Entry->second.first > 0);
    /* The send is over for the host once its wait is */
    if (!--Entry->second.first && HostWaits.find(Thread) == HostWaits.end())
        SyncRequests.erase(Entry);
    ReleaseSRWLockExclusive(&SyncRequestLock);
}

/* The caller holds SyncRequestLock */
static bool
SendIsOpen(DWORD Thread)
{
    auto Entry = SyncRequests.find(Thread);

    return Entry != SyncRequests.end() && (!Entry->second.first || HostWaits.find(Thread) != HostWaits.end());
}

static bool
SyncRequestBlocks(DWORD Thread, HANDLE Wake)
{
    HANDLE Copy;
    bool Blocked;

    AcquireSRWLockExclusive(&SyncRequestLock);
    Blocked = SendIsOpen(Thread);
    if (Blocked && DuplicateHandle(GetCurrentProcess(), Wake, GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
        DeferredWakes[Thread].push_back(Copy);
    ReleaseSRWLockExclusive(&SyncRequestLock);
    return Blocked;
}

/* The caller holds SyncRequestLock */
static void
SettleSyncRequest(DWORD Thread)
{
    auto Entry = SyncRequests.find(Thread);

    if (Entry != SyncRequests.end() && !Entry->second.first)
        SyncRequests.erase(Entry);
}

static void
EnterHostWait()
{
    AcquireSRWLockExclusive(&SyncRequestLock);
    HostWaits[GetCurrentThreadId()]++;
    ReleaseSRWLockExclusive(&SyncRequestLock);
}

static void
LeaveHostWait(HWND View)
{
    DWORD Thread = GetCurrentThreadId();
    bool Deferred;

    AcquireSRWLockExclusive(&SyncRequestLock);
    auto Wait = HostWaits.find(Thread);
    if (Wait != HostWaits.end() && --Wait->second <= 0)
        HostWaits.erase(Wait);
    auto Send = SyncRequests.find(Thread);
    Deferred = DeferredWakes.find(Thread) != DeferredWakes.end() || ParkedCalls.find(Thread) != ParkedCalls.end() ||
               (Send != SyncRequests.end() && !Send->second.first);
    ReleaseSRWLockExclusive(&SyncRequestLock);
    /* Continue by a posted message: the host call is still returning to its caller */
    if (Deferred && !PostMessageW(View, WM_LNTWEB_SYNC_DONE, 0, 0))
    {
        HWND Target;
        LONG Sequence;
        void *Pending;

        if (WakeDeferredRequests())
        {
            while ((Pending = NextParkedCall(&Target, &Sequence)))
                FinishParkedCall(Pending);
        }
    }
}

/* A scope left open by a cut turn would park the delivery of every other document */
void
Script::CloseSyncSends()
{
    DWORD Thread = HostThread;

    while (SyncSends > 0)
    {
        SyncSends--;
        EndSyncRequest(Thread);
    }
}

/* The scope of the request native nests inside this one */
static JSValue
NativeSyncSend(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    DWORD Thread = Self->HostThread;

    if (Count > 0 && JS_ToBool(Context, Arguments[0]) > 0)
    {
        BeginSyncRequest(Thread, Self->View);
        Self->SyncSends++;
    }
    else if (Self->SyncSends > 0)
    {
        Self->SyncSends--;
        EndSyncRequest(Thread);
    }
    return JS_UNDEFINED;
}

static bool
IsWebUrl(const std::string &Url)
{
    return Url.compare(0, 7, "http://") == 0 || Url.compare(0, 8, "https://") == 0;
}

static void
Restart(Script *Self)
{
    if (Self->Task.Running())
        Self->Task.Start(Self->Clock());
}

static JSValue
NativeReport(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count >= 1)
        Report(Owner(Context), ToString(Context, Arguments[0]));
    if (Count >= 2)
        NotifyError(Owner(Context), Context, Arguments[1], "event");
    return JS_UNDEFINED;
}

static JSValue
NativeRejections(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    return LntWebTakeRejections(Context, &Owner(Context)->Rejections);
}

static JSValue
NativeSetTimer(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    int32_t Id = 0, Delay = 0;

    if (Count < 2 || JS_ToInt32(Context, &Id, Arguments[0]) || JS_ToInt32(Context, &Delay, Arguments[1]))
        return JS_EXCEPTION;
    /* a message flush is due before every other timer: its time is 0 */
    Self->Timers[Id] = Delay < 0 ? 0 : GetTickCount64() + (ULONGLONG)std::max(Delay, 0);
    return JS_UNDEFINED;
}

static JSValue
NativeMessagePosted(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Gate.Queued(Owner(Context), Owner(Context)->HostThread);
    return JS_UNDEFINED;
}

static JSValue
NativeMessageHandled(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    int32_t Delivered = 0, Running = 0;

    if (Count < 2 || JS_ToInt32(Context, &Delivered, Arguments[0]) || JS_ToInt32(Context, &Running, Arguments[1]))
        return JS_EXCEPTION;
    Gate.Handled(Self, Delivered, Running != 0);
    return JS_UNDEFINED;
}

static JSValue
NativeClearTimer(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    int32_t Id = 0;

    if (Count < 1 || JS_ToInt32(Context, &Id, Arguments[0]))
        return JS_EXCEPTION;
    Owner(Context)->Timers.erase(Id);
    return JS_UNDEFINED;
}

static bool
MayNavigate(const Script *Self, const std::string &Url)
{
    static const char *const Local[] = { "file:", "res:", "its:", "ms-its:", "mk:", "mhtml:", "local:", "javascript:", "vbscript:" };

    if (Url.compare(0, 5, "file:") == 0 &&
        (Self->Url.compare(0, 5, "file:") == 0 || Self->Url.compare(0, 6, "about:") == 0))
        return true;
    for (const char *Scheme : Local)
    {
        if (_strnicmp(Url.c_str(), Scheme, strlen(Scheme)) == 0)
            return false;
    }
    return true;
}

static bool AskHost(Script *Self, NavigateRequest *Request);

static JSValue
NativeNavigate(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    NavigateRequest *Request;

    if (Count < 4)
        return JS_UNDEFINED;
    Request = new (std::nothrow) NavigateRequest;
    if (!Request)
        return JS_UNDEFINED;
    Request->Sequence = Self->Sequence;
    Request->Url = ToString(Context, Arguments[0]);
    Request->HasBody = ToString(Context, Arguments[1]) == "POST";
    if (Request->HasBody)
    {
        if (!JS_IsNull(Arguments[2]) && !JS_IsUndefined(Arguments[2]))
            Request->Body = ToString(Context, Arguments[2]);
        if (!JS_IsNull(Arguments[3]) && !JS_IsUndefined(Arguments[3]))
            Request->ContentType = ToString(Context, Arguments[3]);
    }
    if (MayNavigate(Self, Request->Url) && !IsWebAddress(Utf8ToWide(Request->Url)) && AskHost(Self, Request))
        return JS_UNDEFINED;
    if (!MayNavigate(Self, Request->Url) || !PostMessageW(Self->View, WM_LNTWEB_NAVIGATE, 0, (LPARAM)Request))
    {
        Report(nullptr, "navigate dropped: " + Request->Url);
        delete Request;
    }
    return JS_UNDEFINED;
}

static JSValue
PostSave(JSContext *Context, int Count, JSValueConst *Arguments, bool Menu)
{
    Script *Self = Owner(Context);

    if (Count < 2)
        return JS_UNDEFINED;
    std::unique_ptr<SaveRequest> Request(new (std::nothrow) SaveRequest);
    if (!Request)
        return JS_UNDEFINED;
    Request->Sequence = Self->Sequence;
    Request->Menu = Menu;
    Request->Url = ToString(Context, Arguments[0]);
    (Menu ? Request->Image : Request->Name) = ToString(Context, Arguments[1]);
    if (PostMessageW(Self->View, WM_LNTWEB_SAVE, 0, (LPARAM)Request.get()))
        Request.release();
    return JS_UNDEFINED;
}

static JSValue
NativeSave(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    return PostSave(Context, Count, Arguments, false);
}

static JSValue
NativeMenu(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    return PostSave(Context, Count, Arguments, true);
}

static bool
IsUtf8(const char *Data, size_t Length)
{
    assert(Data || !Length);
    return !Length || (Length <= INT_MAX && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Data, (int)Length, nullptr, 0) > 0);
}

static void
AddAnswer(JSContext *Context, JSValueConst Result, const PageAnswer &Answer)
{
    JS_SetPropertyStr(Context, Result, "status", JS_NewInt32(Context, (int32_t)Answer.Status));
    JS_SetPropertyStr(Context, Result, "headers", JS_NewStringLen(Context, Answer.Headers.data(), Answer.Headers.size()));
    JS_SetPropertyStr(Context, Result, "url", JS_NewStringLen(Context, Answer.Url.data(), Answer.Url.size()));
    JS_SetPropertyStr(Context, Result, "type", JS_NewString(Context, Answer.Type));
    JS_SetPropertyStr(Context, Result, "redirected", JS_NewBool(Context, Answer.Redirected));
}

static JSValue
PageRequestResult(JSContext *Context, const PageAnswer &Answer, const std::string &Body)
{
    JSValue Result = JS_NewObject(Context);

    AddAnswer(Context, Result, Answer);
    JS_SetPropertyStr(Context, Result, "body", JS_NewStringLen(Context, Body.data(), Body.size()));
    if (!IsUtf8(Body.data(), Body.size()))
        JS_SetPropertyStr(Context, Result, "bytes", JS_NewArrayBufferCopy(Context, (const uint8_t *)Body.data(), Body.size()));
    return Result;
}

static void
ReportRefused(Script *Self, const PageRequest &Request, const std::string &Refused)
{
    if (!Refused.empty() && Self->Host.Console)
    {
        Self->Host.Console(Self->Host.Context, LNTWEB_CONSOLE_ERROR,
                           ("The request of " + WebOrigin(Request.Page) + " for " + Request.Url + " was blocked: " + Refused).c_str());
    }
}

static BOOL CALLBACK
ReceiveNetwork(PVOID Receiver, ULONG Status, PCSTR Headers, PCSTR Data, SIZE_T Length)
{
    try
    {
        return (*(const NetworkReceiver *)Receiver)(Status, Headers, Data, Length);
    }
    catch (const std::bad_alloc &)
    {
        return FALSE;
    }
}

static bool
SendToHost(const LNTWEB_HOST &Host, const PageRequest &Page, const NetworkRequest &Request, const NetworkReceiver &Receive)
{
    PCSTR Body = Request.HasBody ? Request.Body.c_str() : nullptr;
    ULONG Status = 0;
    PSTR Headers = nullptr, Data = nullptr;
    SIZE_T Length = 0;
    bool Done;

    if (Host.Stream)
    {
        return Host.Stream(Host.Context, Request.Method.c_str(), Request.Url.c_str(), Request.Headers.c_str(), Body, Request.Body.size(),
                           Request.Cookies ? 0 : LNTWEB_REQUEST_NO_COOKIES, ReceiveNetwork, (PVOID)&Receive) != FALSE;
    }
    /* This routine follows redirects and sends cookies */
    if (!Host.Request || !SameOrigin(Page.Page, Request.Url))
        return false;
    Done = Host.Request(Host.Context, Request.Method.c_str(), Request.Url.c_str(), Request.Headers.c_str(), Body, Request.Body.size(),
                        &Status, &Headers, &Data, &Length) != FALSE;
    Done = Done && ReceiveNetwork((PVOID)&Receive, Status, Headers ? Headers : "", nullptr, 0) &&
           (!Data || !Length || ReceiveNetwork((PVOID)&Receive, Status, nullptr, Data, Length));
    if (Host.Free && Headers)
        Host.Free(Host.Context, Headers);
    if (Host.Free && Data)
        Host.Free(Host.Context, Data);
    return Done;
}

static bool
RunPageRequest(const LNTWEB_HOST &Host, const PageRequest &Request, std::function<bool(const PageAnswer &)> Head,
               std::function<bool(const char *, size_t)> Data, std::string &Refused)
{
    try
    {
        PageRequestRunner Runner;
        Runner.Send = [&](const NetworkRequest &Next, const NetworkReceiver &Receive) { return SendToHost(Host, Request, Next, Receive); };
        Runner.Resolve = ResolveUrl;
        Runner.Head = std::move(Head);
        Runner.Data = std::move(Data);
        bool Done = Runner.Run(Request);
        Refused = std::move(Runner.Refused);
        return Done;
    }
    catch (const std::bad_alloc &)
    {
        return false;
    }
}

/* Reads the whole answer */
static bool
RunPageRequest(const LNTWEB_HOST &Host, const PageRequest &Request, PageAnswer &Answer, std::string &Body, std::string &Refused)
{
    return RunPageRequest(Host, Request, [&Answer](const PageAnswer &Head) { Answer = Head; return true; },
                          [&Body](const char *Data, size_t Length) { Body.append(Data, Length); return true; }, Refused);
}

static JSValue
RequestResult(Script *Self, JSContext *Context, ULONG Status, PSTR &Headers, PSTR &Data, SIZE_T Length)
{
    JSValue Result = JS_NewObject(Context);
    JS_SetPropertyStr(Context, Result, "status", JS_NewInt32(Context, (int32_t)Status));
    JS_SetPropertyStr(Context, Result, "headers", JS_NewString(Context, Headers ? Headers : ""));
    JS_SetPropertyStr(Context, Result, "body", JS_NewStringLen(Context, Data ? Data : "", Data ? Length : 0));
    if (Data && !IsUtf8(Data, Length))
        JS_SetPropertyStr(Context, Result, "bytes", JS_NewArrayBufferCopy(Context, (const uint8_t *)Data, Length));
    if (Self->Host.Free)
    {
        if (Headers)
            Self->Host.Free(Self->Host.Context, Headers);
        if (Data)
            Self->Host.Free(Self->Host.Context, Data);
        Headers = Data = nullptr;
    }
    return Result;
}

static DWORD RequestStartedSlot = TlsAlloc();

void
NotifyRequestStarted()
{
    HANDLE Started = RequestStartedSlot != TLS_OUT_OF_INDEXES ? (HANDLE)TlsGetValue(RequestStartedSlot) : nullptr;

    if (!Started)
        return;
    TlsSetValue(RequestStartedSlot, nullptr);
    SetEvent(Started);
}

static std::string
DecodeScriptText(const std::string &Data)
{
    if (Data.size() >= 3 && !memcmp(Data.data(), "\xEF\xBB\xBF", 3))
        return Data.substr(3);
    if (Data.size() >= 2 && !memcmp(Data.data(), "\xFF\xFE", 2))
        return WideToUtf8(std::wstring((const wchar_t *)(Data.data() + 2), (Data.size() - 2) / sizeof(wchar_t)));
    return Data;
}

static DWORD WINAPI
RequestThread(LPVOID Parameter)
{
    RequestJob *Job = (RequestJob *)Parameter;
    std::shared_ptr<RequestQueue> Queue = std::move(Job->Queue);
    HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    assert(Queue && (Job->Page || Job->Host.Request));
    if (Job->Started && RequestStartedSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(RequestStartedSlot, Job->Started);
    if (Job->Page)
    {
        Job->Done = RunPageRequest(Job->Host, *Job->Page, Job->Answer, Job->Text, Job->Refused);
    }
    else
    {
        Job->Done = Job->Host.Request(Job->Host.Context, Job->Method.c_str(), Job->Url.c_str(), Job->Headers.c_str(),
                                      Job->HasBody ? Job->Body.c_str() : nullptr, Job->Body.size(), &Job->Status,
                                      &Job->ResponseHeaders, &Job->Data, &Job->Length);
    }
    NotifyRequestStarted();
    Job->Started = nullptr;
    if (Job->ScriptText && Job->Done && Job->Data)
        Job->Text = DecodeScriptText(std::string(Job->Data, Job->Length));
    if (SUCCEEDED(Com))
        CoUninitialize();
    Queue->Add(Job);
    return 0;
}

/* Hands the next part of an answer to the script thread, false when the page does not want it anymore */
static bool
PassPart(const RequestJob &Request, RequestPart Part, const PageAnswer *Answer, const char *Data, size_t Length)
{
    assert(Request.Queue && Request.Id > 0);
    if (!Request.Queue->Wants(Request.Id))
        return false;
    std::unique_ptr<RequestJob> Job(new RequestJob);

    Job->Id = Request.Id;
    Job->Part = Part;
    if (Answer)
        Job->Answer = *Answer;
    else
        Job->Text.assign(Data, Length);
    Request.Queue->Add(Job.get());
    (void)Job.release();
    return true;
}

static DWORD WINAPI
StreamThread(LPVOID Parameter)
{
    RequestJob *Job = (RequestJob *)Parameter;
    std::shared_ptr<RequestQueue> Queue = Job->Queue;
    HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    assert(Queue && Job->Page && Job->Part == RequestPart::End);
    Job->Done = RunPageRequest(Job->Host, *Job->Page,
                               [Job](const PageAnswer &Answer) { return PassPart(*Job, RequestPart::Head, &Answer, nullptr, 0); },
                               [Job](const char *Data, size_t Length) { return PassPart(*Job, RequestPart::Data, nullptr, Data, Length); },
                               Job->Refused);
    if (SUCCEEDED(Com))
        CoUninitialize();
    Job->Queue.reset();
    Queue->Add(Job);
    return 0;
}

static void
LoadPicture(LPVOID Parameter)
{
    RequestJob *Job = (RequestJob *)Parameter;
    std::shared_ptr<RequestQueue> Queue = std::move(Job->Queue);
    HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring Face;
    Image Found;

    try
    {
        if (Job->Font)
            Job->Cache->LoadFont(Job->Url, Face);
        else
            Found = Job->Cache->LoadImageData(Job->Url);
    }
    catch (const std::bad_alloc &)
    {
        if (Job->Font)
            Job->Cache->FailFont(Job->Url);
    }
    Job->Width = Found.Width;
    Job->Height = Found.Height;
    Job->Done = Found.Width > 0 && Found.Height > 0;
    if (Found.Surface)
        plutovg_surface_destroy(Found.Surface);
    if (SUCCEEDED(Com))
        CoUninitialize();
    Queue->Add(Job);
}

static DWORD WINAPI
ImageThread(LPVOID Parameter)
{
    LoadPicture(Parameter);
    FreeLibraryAndExitThread(Module, 0);
}

static bool
OpenRequestQueue(Script *Self)
{
    return Self->Requests->Wake || DuplicateHandle(GetCurrentProcess(), Self->Wake, GetCurrentProcess(), &Self->Requests->Wake,
                                                   0, FALSE, DUPLICATE_SAME_ACCESS);
}

static bool
StartImage(Script *Self, const std::string &Url, int32_t Id, bool Font = false)
{
    std::unique_ptr<RequestJob> Job(new RequestJob);
    HMODULE Pinned;
    HANDLE Thread;

    if (!OpenRequestQueue(Self) ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)ImageThread, &Pinned))
        return false;
    Job->Url = Url;
    Job->Id = Id;
    Job->Font = Font;
    Job->Cache = Self->Cache;
    Job->Queue = Self->Requests;
    Thread = CreateThread(nullptr, 0, ImageThread, Job.get(), 0, nullptr);
    if (!Thread)
    {
        FreeLibrary(Pinned);
        return false;
    }
    (void)Job.release();
    CloseHandle(Thread);
    return true;
}

void
Script::StartPictures()
{
    std::string Next;
    bool Font;

    while (Cache->NextPicture(Next, Font))
    {
        if (StartImage(this, Next, 0, Font))
            continue;
        if (Font)
            Cache->FailFont(Next);
        if (Cache->FinishPicture())
            Dirty = NewPictures = true;
    }
}

static JSValue
NativeLoadImage(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    int32_t Id;

    if (Count < 2 || JS_ToInt32(Context, &Id, Arguments[1]) || Id <= 0)
        return JS_FALSE;
    return JS_NewBool(Context, StartImage(Owner(Context), ToString(Context, Arguments[0]), Id));
}

/* Arguments: method, address, headers, body, id, is a script, in parts, mode, cookies. Only the requests that a script of
   the page makes have a mode: a page may load the scripts and styles of other sites, but not read them */
static JSValue
NativeRequest(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    ULONG Status = 0;
    PSTR Headers = nullptr, Data = nullptr;
    SIZE_T Length = 0;
    bool Done = false;
    int32_t Id = 0;

    if (Count < 4)
        return JS_NULL;
    std::string Method = ToString(Context, Arguments[0]), Url = ToString(Context, Arguments[1]);
    std::string RequestHeaders = ToString(Context, Arguments[2]);
    bool HasBody = !JS_IsNull(Arguments[3]) && !JS_IsUndefined(Arguments[3]);
    std::string Body;
    if (JS_GetTypedArrayType(Arguments[3]) == JS_TYPED_ARRAY_UINT8)
    {
        size_t BodyLength = 0;
        const uint8_t *Bytes = JS_GetUint8Array(Context, &BodyLength, Arguments[3]);

        if (!Bytes)
            return JS_EXCEPTION;
        Body.assign((const char *)Bytes, BodyLength);
    }
    else if (HasBody)
    {
        Body = ToString(Context, Arguments[3]);
    }

    if (!IsWebUrl(Url))
        return JS_NULL;
    std::unique_ptr<PageRequest> Page;
    if (Count > 8 && JS_IsString(Arguments[7]))
    {
        std::string Mode = ToString(Context, Arguments[7]), Cookies = ToString(Context, Arguments[8]);

        Page.reset(new PageRequest);
        Page->Page = Self->Url;
        Page->Method = Method;
        Page->Url = Url;
        Page->Headers = RequestHeaders;
        Page->Body = Body;
        Page->HasBody = HasBody;
        Page->Mode = Mode == "no-cors" ? RequestMode::NoCors : Mode == "cors" ? RequestMode::Cors : RequestMode::SameOrigin;
        Page->Cookies = Cookies == "include" ? RequestCookies::Include
                                             : Cookies == "same-origin" ? RequestCookies::SameOrigin : RequestCookies::Omit;
    }
    if (Count > 4 && JS_IsNumber(Arguments[4]) && JS_ToInt32(Context, &Id, Arguments[4]) == 0 && Id > 0)
    {
        RequestJob *Job;
        HANDLE Thread;

        bool Stream = Self->Host.Stream && Page && JS_ToBool(Context, Arguments[6]) > 0;
        if (!Self->Host.Request && !(Page && Self->Host.Stream))
            return JS_NULL;
        if (!OpenRequestQueue(Self))
            return JS_NULL;
        Job = new (std::nothrow) RequestJob;
        if (!Job)
            return JS_NULL;
        Job->Host = Self->Host;
        Job->Method = std::move(Method);
        Job->Url = std::move(Url);
        Job->Headers = std::move(RequestHeaders);
        Job->Body = std::move(Body);
        Job->HasBody = HasBody;
        Job->Id = Id;
        Job->Queue = Self->Requests;
        Job->ScriptText = Count > 5 && JS_ToBool(Context, Arguments[5]) > 0;
        Job->Page = std::move(Page);
        if (Stream)
            Job->Part = RequestPart::End;
        /* The requests of the MSHTML document start in the order of the calls, those of a browser page do not wait */
        HANDLE Started = Self->Info.Browser ? nullptr : CreateEventW(nullptr, TRUE, FALSE, nullptr);
        Job->Started = Started;
        Thread = CreateThread(nullptr, 0, Stream ? StreamThread : RequestThread, Job, 0, nullptr);
        if (!Thread)
        {
            if (Started)
                CloseHandle(Started);
            delete Job;
            return JS_NULL;
        }
        CloseHandle(Thread);
        if (Started)
        {
            WaitForSingleObject(Started, INFINITE);
            CloseHandle(Started);
        }
        return JS_TRUE;
    }
    DWORD Thread = Self->HostThread;

    if (Page)
    {
        PageAnswer Answer;
        std::string Text, Refused;

        BeginSyncRequest(Thread, Self->View);
        Done = RunPageRequest(Self->Host, *Page, Answer, Text, Refused);
        EndSyncRequest(Thread);
        Restart(Self);
        ReportRefused(Self, *Page, Refused);
        return Done ? PageRequestResult(Context, Answer, Text) : JS_NULL;
    }
    BeginSyncRequest(Thread, Self->View);
    if (Self->Host.Request)
    {
        Done = Self->Host.Request(Self->Host.Context, Method.c_str(), Url.c_str(), RequestHeaders.c_str(),
                                  HasBody ? Body.c_str() : nullptr, Body.size(), &Status, &Headers, &Data, &Length) !=
               FALSE;
    }
    else if (Method == "GET" && Self->Host.Fetch)
    {
        Done = Self->Host.Fetch(Self->Host.Context, Url.c_str(), &Data, &Length) != FALSE;
        Status = 200;
    }
    EndSyncRequest(Thread);
    Restart(Self);
    if (!Done)
        return JS_NULL;
    return RequestResult(Self, Context, Status, Headers, Data, Length);
}

static JSValue
NativeStopRequest(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    int32_t Id = 0;

    if (Count < 1 || JS_ToInt32(Context, &Id, Arguments[0]))
        return JS_ThrowTypeError(Context, "no request");
    AcquireSRWLockExclusive(&Self->Requests->Lock);
    Self->Requests->Stopped.insert(Id);
    ReleaseSRWLockExclusive(&Self->Requests->Lock);
    return JS_UNDEFINED;
}

static JSValue
NativeEncodeText(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count < 1)
        return JS_ThrowTypeError(Context, "no text");
    std::string Text = ToString(Context, Arguments[0]);
    return JS_NewArrayBufferCopy(Context, (const uint8_t *)Text.data(), Text.size());
}

static JSValue
NativeDecodeText(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    const char *Data;
    size_t Length = 0;

    if (Count < 2)
        return JS_ThrowTypeError(Context, "no bytes");
    Data = (const char *)JS_GetUint8Array(Context, &Length, Arguments[0]);
    if (!Data)
        return JS_EXCEPTION;
    if (JS_ToBool(Context, Arguments[1]) > 0 && !IsUtf8(Data, Length))
        return JS_NULL;
    return JS_NewStringLen(Context, Data, Length);
}

static JSValue
NativeStylesheet(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    std::string Base = Self->Url, Data;
    bool Fetched;

    if (Count < 2)
        return JS_FALSE;
    std::string Href = ToString(Context, Arguments[0]), BaseHref = ToString(Context, Arguments[1]);
    if (!BaseHref.empty())
        Base = ResolveUrl(BaseHref, Base);
    Fetched = Self->Cache->Fetch(ResolveUrl(Href, Base), Data);
    Restart(Self);
    return JS_NewBool(Context, Fetched);
}

static JSValue
NativeFetch(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    std::string Data;
    bool Fetched;

    if (Count < 1)
        return JS_NULL;
    Fetched = Self->Cache->Fetch(ToString(Context, Arguments[0]), Data);
    Restart(Self);
    return Fetched ? JS_NewStringLen(Context, Data.data(), Data.size()) : JS_NULL;
}

static DWORD WINAPI
AheadThread(LPVOID Parameter)
{
    {
        std::unique_ptr<std::shared_ptr<Resources>> Cache((std::shared_ptr<Resources> *)Parameter);
        HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        while ((*Cache)->FetchNextAhead())
            ;
        if (SUCCEEDED(Com))
            CoUninitialize();
    }
    FreeLibraryAndExitThread(Module, 0);
}

static bool
StartAhead(const std::shared_ptr<Resources> &Cache)
{
    std::unique_ptr<std::shared_ptr<Resources>> Holder(new (std::nothrow) std::shared_ptr<Resources>(Cache));
    HMODULE Pinned;
    HANDLE Thread;

    if (!Holder || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)AheadThread, &Pinned))
        return false;
    Thread = CreateThread(nullptr, 0, AheadThread, Holder.get(), 0, nullptr);
    if (!Thread)
    {
        FreeLibrary(Pinned);
        return false;
    }
    (void)Holder.release();
    CloseHandle(Thread);
    return true;
}

void
LoadAhead(const std::shared_ptr<Resources> &Cache, const std::vector<std::string> &Urls)
{
    for (size_t Loaders = Cache->WantAhead(Urls); Loaders; Loaders--)
    {
        if (!StartAhead(Cache))
            Cache->FailAhead();
    }
}

static JSValue
NativeFetchAhead(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    std::vector<std::string> Urls;

    for (int Index = 0; Index < Count; Index++)
        Urls.push_back(ToString(Context, Arguments[Index]));
    LoadAhead(Self->Cache, Urls);
    return JS_UNDEFINED;
}

ScriptValue
Script::ToValue(JSValueConst Value)
{
    ScriptValue Result;

    if (JS_IsNull(Value))
    {
        Result.Type = ScriptValue::Kind::Null;
    }
    else if (JS_IsBool(Value))
    {
        Result.Type = ScriptValue::Kind::Boolean;
        Result.Boolean = JS_ToBool(Context, Value) > 0;
    }
    else if (JS_IsNumber(Value))
    {
        Result.Type = ScriptValue::Kind::Number;
        JS_ToFloat64(Context, &Result.Number, Value);
    }
    else if (JS_IsString(Value))
    {
        Result.Type = ScriptValue::Kind::String;
        Result.Text = ToString(Context, Value);
    }
    else if (JS_IsObject(Value))
    {
        JSValue Vt = JS_GetPropertyStr(Context, Value, "__lntVt");

        if (JS_IsException(Vt))
            JS_FreeValue(Context, JS_GetException(Context));
        else if (JS_IsNumber(Vt))
        {
            int32_t Type = VT_EMPTY;
            JSValue Inner = JS_GetPropertyStr(Context, Value, "v");

            JS_ToInt32(Context, &Type, Vt);
            Result = ToValue(Inner);
            JS_FreeValue(Context, Inner);
            Result.Vt = (VARTYPE)Type;
            return Result;
        }
        JS_FreeValue(Context, Vt);
        JSValue Argument = JS_DupValue(Context, Value);
        JSValue Handle = CallGlobal("__lntHostId", 1, &Argument);
        JS_FreeValue(Context, Argument);
        if (JS_IsNumber(Handle))
        {
            Result.Type = ScriptValue::Kind::Host;
            JS_ToFloat64(Context, &Result.Number, Handle);
            JS_FreeValue(Context, Handle);
            return Result;
        }
        JS_FreeValue(Context, Handle);
        Argument = JS_DupValue(Context, Value);
        Handle = CallGlobal("__lntRef", 1, &Argument);
        JS_FreeValue(Context, Argument);
        if (JS_IsNumber(Handle))
        {
            Result.Type = JS_IsFunction(Context, Value) ? ScriptValue::Kind::Function : ScriptValue::Kind::Object;
            JS_ToFloat64(Context, &Result.Number, Handle);
        }
        JS_FreeValue(Context, Handle);
    }
    else if (!JS_IsUndefined(Value))
    {
        Result.Type = ScriptValue::Kind::String;
        Result.Text = ToString(Context, Value);
    }
    return Result;
}

JSValue
Script::FromValue(const ScriptValue &Value)
{
    switch (Value.Type)
    {
        case ScriptValue::Kind::Null:
            return JS_NULL;
        case ScriptValue::Kind::Boolean:
            return JS_NewBool(Context, Value.Boolean);
        case ScriptValue::Kind::Number:
            return JS_NewNumber(Context, Value.Number);
        case ScriptValue::Kind::String:
            return JS_NewStringLen(Context, Value.Text.data(), Value.Text.size());
        case ScriptValue::Kind::Object:
        case ScriptValue::Kind::Function:
        case ScriptValue::Kind::Host:
        {
            JSValue Handle = JS_NewNumber(Context, Value.Number);
            JSValue Result = CallGlobal(Value.Type == ScriptValue::Kind::Host ? "__lntHost" : "__lntDeref", 1, &Handle);
            JS_FreeValue(Context, Handle);
            return Result;
        }
        case ScriptValue::Kind::Error:
            if (Value.Number)
            {
                /* the host refused the call with an error number, as IE's Permission denied */
                JSValue Error = JS_NewError(Context);

                if (JS_IsException(Error))
                    return Error;
                JS_DefinePropertyValueStr(Context, Error, "message",
                                          JS_NewStringLen(Context, Value.Text.c_str(), Value.Text.size()), JS_PROP_C_W_E);
                JS_DefinePropertyValueStr(Context, Error, "number", JS_NewInt32(Context, (int)Value.Number), JS_PROP_C_W_E);
                return JS_Throw(Context, Error);
            }
            return JS_ThrowTypeError(Context, "%s", Value.Text.c_str());
        default:
            return JS_UNDEFINED;
    }
}

struct PendingHost
{
    ExternalCall Call;
    std::string State;
    ScriptError Error;
    ScrollRequest Scroll;
    DialogRequest Dialog;
    FrameRequest Frame;
    ModalRequest Modal;
    volatile LONG Finished = 0;
    volatile LONG Refs = 2;
    volatile LONG Parked = 0;
};

static void
ReleasePending(PendingHost *Pending)
{
    if (!InterlockedDecrement(&Pending->Refs))
        delete Pending;
}

static VOID CALLBACK
HostReturned(HWND, UINT, ULONG_PTR Data, LRESULT)
{
    PendingHost *Pending = (PendingHost *)Data;

    /* a parked call is finished when the host thread runs it */
    if (!Pending->Parked)
        InterlockedExchange(&Pending->Finished, 1);
    ReleasePending(Pending);
}

static bool
CallHost(Script *Self, UINT Message, LPARAM Parameter, PendingHost *Pending)
{
    assert(Pending->Refs == 2 && !Pending->Finished);
    if (!SendMessageCallbackW(Self->View, Message, (WPARAM)Self->Sequence, Parameter, HostReturned, (ULONG_PTR)Pending))
    {
        InterlockedDecrement(&Pending->Refs);
        return false;
    }
    Self->WaitHost(Pending->Finished);
    return Pending->Finished != 0;
}

static bool
AskHost(Script *Self, NavigateRequest *Request)
{
    PendingHost *Pending = Self->Stopping ? nullptr : new (std::nothrow) PendingHost;
    bool Sent;

    if (!Pending)
        return false;
    Sent = CallHost(Self, WM_LNTWEB_NAVIGATE, (LPARAM)Request, Pending) || Pending->Refs == 2;
    ReleasePending(Pending);
    return Sent;
}

static JSValue
NativeExternal(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    ExternalCall Call;

    int32_t Operation = 0;

    if (Count < 3 || JS_ToInt32(Context, &Operation, Arguments[0]))
        return JS_ThrowTypeError(Context, "bad external request");
    Call.Discarded = (Operation & LNTWEB_EXTERNAL_DISCARDED) != 0;
    Operation &= ~LNTWEB_EXTERNAL_DISCARDED;
    if (Operation < (int32_t)ExternalOperation::Call || Operation > (int32_t)ExternalOperation::ActiveX ||
        JS_ToFloat64(Context, &Call.Target, Arguments[1]))
        return JS_ThrowTypeError(Context, "bad external request");
    Call.Operation = (ExternalOperation)Operation;
    Call.Name = ToString(Context, Arguments[2]);
    for (int Index = 3; Index < Count; Index++)
        Call.Arguments.push_back(Self->ToValue(Arguments[Index]));
    Call.Result.Type = ScriptValue::Kind::Error;
    Call.Result.Text = "window.external is not available";
    if (!Self->Stopping)
    {
        PendingHost *Pending = new (std::nothrow) PendingHost;

        if (Pending)
        {
            Pending->Call = Call;
            if (CallHost(Self, WM_LNTWEB_EXTERNAL, (LPARAM)&Pending->Call, Pending))
                Call = Pending->Call;
            ReleasePending(Pending);
        }
    }
    /* no Restart here: the script that called keeps its own start, less the time of the host alone (WaitHost) */
    if (Call.Operation == ExternalOperation::Next && Call.Result.Type != ScriptValue::Kind::Error)
    {
        JSValue Pair = JS_NewArray(Context);
        JS_SetPropertyUint32(Context, Pair, 0, JS_NewBool(Context, Call.End));
        JS_SetPropertyUint32(Context, Pair, 1, Self->FromValue(Call.Result));
        return Pair;
    }
    return Self->FromValue(Call.Result);
}

static JSValue
NativeDiscarded(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    return JS_NewBool(Context, JS_IsCallResultDiscarded(Context, 1));
}

/* The caller of a get trap calls what it reads: the trap asks itself, or the function that it calls does */
static JSValue
NativeMethodRead(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    bool Trap = Count >= 1 && JS_ToBool(Context, Arguments[0]) > 0;

    return JS_NewBool(Context, JS_IsMethodRead(Context, Trap ? 1 : 2));
}

static JSValue
NativeLegacyScript(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    bool Legacy = Count >= 1 && JS_ToBool(Context, Arguments[0]) > 0;

    JS_SetKeywordPropertyNamesForbidden(Context, Legacy);
    JS_SetIndirectEvalScope(Context, Legacy);
    JS_SetLegacyArguments(Context, Legacy);
    return JS_UNDEFINED;
}

static JSValue
NativePlainProtoLiterals(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    JS_SetPlainProtoLiterals(Context, Count >= 1 && JS_ToBool(Context, Arguments[0]) > 0);
    return JS_UNDEFINED;
}

static JSValue
NativeJScriptFunctions(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    JS_SetJScriptFunctions(Context, Count >= 1 && JS_ToBool(Context, Arguments[0]) > 0);
    return JS_UNDEFINED;
}

static JSValue
NativeTypeofUnknown(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count < 1)
        return JS_UNDEFINED;
    JS_SetTypeofUnknown(Context, Arguments[0]);
    return JS_DupValue(Context, Arguments[0]);
}

static JSValue
NativeDeleteHook(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count >= 2)
        JS_SetDeleteHook(Context, Arguments[0], Arguments[1]);
    return JS_UNDEFINED;
}

static JSValue
NativeHostMethod(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count >= 1)
        JS_SetIsHostObject(Context, Arguments[0]);
    return JS_UNDEFINED;
}

static void
NotifyState(Script *Self, const std::string &State)
{
    PendingHost *Pending;

    if (Self->Stopping)
        return;
    Pending = new (std::nothrow) PendingHost;
    if (!Pending)
        return;
    Pending->State = State;
    CallHost(Self, WM_LNTWEB_STATE, (LPARAM)&Pending->State, Pending);
    ReleasePending(Pending);
    Restart(Self);
}

static int
ErrorNumber(JSContext *Context, JSValueConst Error, const char *Name)
{
    JSValue Value = JS_GetPropertyStr(Context, Error, Name);
    int32_t Number = 0;

    if (JS_IsNumber(Value))
        JS_ToInt32(Context, &Number, Value);
    JS_FreeValue(Context, Value);
    return Number;
}

static bool
PageHandledError(JSContext *Context, const ScriptError &Info, JSValueConst Error)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Handler = JS_GetPropertyStr(Context, Global, "onerror");
    bool Handled = false;

    if (JS_IsFunction(Context, Handler))
    {
        JSValue Arguments[5] = { JS_NewStringLen(Context, Info.Message.data(), Info.Message.size()),
                                 JS_NewStringLen(Context, Info.Source.data(), Info.Source.size()),
                                 JS_NewInt32(Context, Info.Line), JS_NewInt32(Context, Info.Column),
                                 JS_DupValue(Context, Error) };
        JSValue Returned;

        {
            ScriptTurn Turn(Owner(Context));

            Returned = JS_Call(Context, Handler, Global, 5, Arguments);
        }

        if (JS_IsException(Returned))
            JS_FreeValue(Context, JS_GetException(Context));
        else
            Handled = JS_ToBool(Context, Returned) > 0;
        JS_FreeValue(Context, Returned);
        for (JSValue &Argument : Arguments)
            JS_FreeValue(Context, Argument);
    }
    JS_FreeValue(Context, Handler);
    JS_FreeValue(Context, Global);
    return Handled;
}

static void
NotifyError(Script *Self, JSContext *Context, JSValueConst Error, const char *Where)
{
    PendingHost *Pending;
    ScriptError Info;

    if (!Self || Self->Stopping)
        return;
    if (JS_IsObject(Error))
    {
        JSValue Message = JS_GetPropertyStr(Context, Error, "message");
        Info.Message = JS_IsUndefined(Message) ? ToString(Context, Error) : ToString(Context, Message);
        JS_FreeValue(Context, Message);
        Info.Line = ErrorNumber(Context, Error, "lineNumber");
        Info.Column = ErrorNumber(Context, Error, "columnNumber");
    }
    else
    {
        Info.Message = ToString(Context, Error);
    }
    Info.Source = Where ? Where : "";
    if (PageHandledError(Context, Info, Error))
        return;
    Pending = new (std::nothrow) PendingHost;
    if (!Pending)
        return;
    Pending->Error = Info;
    CallHost(Self, WM_LNTWEB_SCRIPT_ERROR, (LPARAM)&Pending->Error, Pending);
    ReleasePending(Pending);
    Restart(Self);
}

static JSValue
NativeConsole(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    uint32_t Level = LNTWEB_CONSOLE_LOG;

    if (Count < 2 || JS_ToUint32(Context, &Level, Arguments[0]))
        return JS_EXCEPTION;
    Report(Owner(Context), ToString(Context, Arguments[1]), Level);
    return JS_UNDEFINED;
}

static JSValue
NativeState(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count >= 1)
        NotifyState(Owner(Context), ToString(Context, Arguments[0]));
    return JS_UNDEFINED;
}

static JSValue
NativeScroll(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    ScrollRequest Request, Answer;
    double X = 0, Y = 0;
    JSValue Pair;

    if (Count >= 2)
    {
        if (JS_ToFloat64(Context, &X, Arguments[0]) || JS_ToFloat64(Context, &Y, Arguments[1]))
            return JS_EXCEPTION;
        Request.Set = true;
        Request.X = X == X ? (int)std::max(std::min(X, 1e9), -1e9) : 0;
        Request.Y = Y == Y ? (int)std::max(std::min(Y, 1e9), -1e9) : 0;
        if (Count >= 3)
            Request.Box = ToString(Context, Arguments[2]);
    }
    if (!Self->Stopping)
    {
        PendingHost *Pending = new (std::nothrow) PendingHost;

        if (Pending)
        {
            Pending->Scroll = Request;
            if (CallHost(Self, WM_LNTWEB_SCROLL, (LPARAM)&Pending->Scroll, Pending))
                Answer = Pending->Scroll;
            ReleasePending(Pending);
        }
        Restart(Self);
    }
    Pair = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Pair, 0, JS_NewInt32(Context, Answer.X));
    JS_SetPropertyUint32(Context, Pair, 1, JS_NewInt32(Context, Answer.Y));
    return Pair;
}

static JSValue
NativeScrollKey(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    int32_t Code = 0, Keys = 0;

    if (Count < 2 || JS_ToInt32(Context, &Code, Arguments[0]) || JS_ToInt32(Context, &Keys, Arguments[1]))
        return JS_ThrowTypeError(Context, "bad key");
    if (!Self->Stopping)
        PostMessageW(Self->View, WM_LNTWEB_SCROLL_KEY, (WPARAM)Self->Sequence, MAKELPARAM(Code, Keys));
    return JS_UNDEFINED;
}

static JSValue
NativeLimitScripts(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);

    assert(!Self->Task.Running());
    Self->Task.Start(Self->Clock());
    return JS_UNDEFINED;
}

static JSValue
NativeRandom(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    uint32_t Length = 0;

    if (Count < 1 || JS_ToUint32(Context, &Length, Arguments[0]))
        return JS_EXCEPTION;
    std::vector<uint8_t> Bytes(Length);
    if (Length && !RtlGenRandom(Bytes.data(), Length))
        return JS_ThrowInternalError(Context, "no random bytes");
    return JS_NewArrayBufferCopy(Context, Bytes.data(), Length);
}

static JSValue
NativeEvalScript(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);

    if (Count < 2)
        return JS_UNDEFINED;
    /* Each script element and handler has a time limit of its own */
    bool Interrupted;
    {
        ScriptTurn Turn(Self);
        std::string Code = ToString(Context, Arguments[0]), Name = ToString(Context, Arguments[1]);
        JSValue Result = JS_Eval(Context, Code.c_str(), Code.size(), Name.c_str(),
                                 JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_DISCARD_RESULT);

        Interrupted = JS_IsException(Result) && Self->Task.Exceeded(Self->Clock(), Self->TimeLimit, Self->StepLimit);
        if (JS_IsException(Result))
            ReportException(Context, Name.c_str());
        JS_FreeValue(Context, Result);
    }
    if (Interrupted)
        Restart(Self);
    return JS_UNDEFINED;
}

static JSValue
NativeEvalModule(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    JSValue Result;

    if (Count < 2)
        return JS_UNDEFINED;
    bool Interrupted;
    {
        ScriptTurn Turn(Self);
        std::string Code = ToString(Context, Arguments[0]), Name = ToString(Context, Arguments[1]);

        Result = LntWebEvalModule(Context, Code.c_str(), Code.size(), Name.c_str());
        Interrupted = JS_IsException(Result) && Self->Task.Exceeded(Self->Clock(), Self->TimeLimit, Self->StepLimit);
        if (JS_IsException(Result))
        {
            ReportException(Context, Name.c_str());
            Result = JS_UNDEFINED;
        }
    }
    if (Interrupted)
        Restart(Self);
    return Result;
}

/* Changes a page that is not used anymore when there is one */
std::unique_ptr<LoadResult>
Script::BuildPage(const std::string &Text, size_t Fonts)
{
    const PageState State = { Fonts, (int)Width, (int)Height };
    std::unique_ptr<LoadResult> Page;

    if (Measured.Empty())
    {
        AcquireSRWLockExclusive(&Lock);
        Page.swap(Returned);
        ReleaseSRWLockExclusive(&Lock);
        Measured.Keep(std::move(Page));
    }
    Page = Measured.TakeAny(State);
    if (Page && ChangeDocument(*Page, Text))
        return Page;
    Page.reset();
    Page.reset(BuildDocument(Cache, Text, Url, State.Width, State.Height, Dpi));
    if (Page)
        Page->State.Fonts = Fonts;
    return Page;
}

void
Script::Measure()
{
    JSValue Changed = CallGlobal("__lntMeasureCheck", 0, nullptr);
    const std::string &Text = MeasuredHtml;
    size_t Fonts = Cache->FontsLoaded();
    bool Current;

    if (MeasuredHtml.empty() || JS_IsUndefined(Changed) || JS_ToBool(Context, Changed) != 0)
    {
        JSValue Value = CallGlobal("__lntSerialize", 0, nullptr);

        MeasuredHtml = JS_IsString(Value) ? ToString(Context, Value) : std::string();
        MeasuredLast = true;
        JS_FreeValue(Context, Value);
    }
    JS_FreeValue(Context, Changed);
    if (Text.empty() || !Snapshot)
        return;
    AcquireSRWLockShared(&Snapshot->Lock);
    Current = Snapshot->Html == Text && MeasuredFonts == Fonts;
    ReleaseSRWLockShared(&Snapshot->Lock);
    if (Current)
        return;
    MeasuredFonts = Fonts;
    std::unique_ptr<LoadResult> Result = BuildPage(Text, Fonts);
    if (Result)
        MeasureDocument(*Result, Result->State.Width, Result->State.Height, *Snapshot);
    Measured.Keep(std::move(Result));
    Restart(this);
}

static JSValue
NativeFont(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    if (Count < 3)
        return JS_NewInt32(Context, (int)FontState::Unknown);
    Script *Self = Owner(Context);
    std::string Base = ToString(Context, Arguments[1]);
    std::string Address = ResolveUrl(ToString(Context, Arguments[0]), Base.empty() ? Self->Url : Base);
    return JS_NewInt32(Context, (int)Self->Cache->LookAtFont(Address, JS_ToBool(Context, Arguments[2]) > 0));
}

static JSValue
NativeFontBytes(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    size_t Length = 0;
    const uint8_t *Bytes = Count < 1 ? nullptr : JS_GetUint8Array(Context, &Length, Arguments[0]);

    if (!Bytes)
        return Count < 1 ? JS_NULL : JS_EXCEPTION;
    std::string Data((const char *)Bytes, Length);
    std::string Address = Owner(Context)->Cache->AddFont(Data);
    return Address.empty() ? JS_NULL : JS_NewStringLen(Context, Address.data(), Address.size());
}

static JSValue
NativeFontsLoading(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    return JS_NewInt32(Context, (int)Owner(Context)->Cache->FontsLoading());
}

static JSValue
NativeImageSize(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    JSValue Pair;

    if (Count < 1)
        return JS_NULL;
    Image Found = Self->Cache->LoadImageData(ToString(Context, Arguments[0]));
    Pair = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Pair, 0, JS_NewInt32(Context, Found.Width));
    JS_SetPropertyUint32(Context, Pair, 1, JS_NewInt32(Context, Found.Height));
    if (Found.Surface)
        plutovg_surface_destroy(Found.Surface);
    return Pair;
}

static JSValue
NativeMeasure(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);
    int X = 0, Y = 0;
    double FontSize = 0;
    JSValue Pair;

    Self->Measure();
    if (Self->Snapshot)
    {
        AcquireSRWLockShared(&Self->Snapshot->Lock);
        X = Self->Snapshot->ScrollX;
        Y = Self->Snapshot->ScrollY;
        FontSize = Self->Snapshot->DefaultFontSize;
        ReleaseSRWLockShared(&Self->Snapshot->Lock);
    }
    Pair = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Pair, 0, JS_NewInt32(Context, X));
    JS_SetPropertyUint32(Context, Pair, 1, JS_NewInt32(Context, Y));
    JS_SetPropertyUint32(Context, Pair, 2, JS_NewFloat64(Context, FontSize));
    return Pair;
}

static JSValue
NativeShow(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);

    if (!Self->Stopped())
        Self->Draw();
    Restart(Self);
    return JS_UNDEFINED;
}

static JSValue
NativeWaiting(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    return JS_NewBool(Context, Count > 0 && Owner(Context)->Cache->Waiting(ToString(Context, Arguments[0])));
}

/* The scroll position of the last layout and whether a script asked for it, null while a newer one is on its way */
static JSValue
NativeLayout(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);
    const std::string &Newest = Self->MeasuredLast ? Self->MeasuredHtml : Self->LastHtml;
    bool Ready = false;
    int X = 0, Y = 0;

    if (Self->Snapshot && !Newest.empty())
    {
        AcquireSRWLockShared(&Self->Snapshot->Lock);
        Ready = Self->Snapshot->Html == Newest;
        X = Self->Snapshot->ScrollX;
        Y = Self->Snapshot->ScrollY;
        ReleaseSRWLockShared(&Self->Snapshot->Lock);
    }
    if (!Ready)
        return JS_NULL;
    JSValue Pair = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Pair, 0, JS_NewInt32(Context, X));
    JS_SetPropertyUint32(Context, Pair, 1, JS_NewInt32(Context, Y));
    JS_SetPropertyUint32(Context, Pair, 2, JS_NewBool(Context, Self->MeasuredLast));
    return Pair;
}

static JSValue
NativeBox(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    ElementBox Box;
    bool Found = false;

    if (Count < 1 || !Self->Snapshot)
        return JS_NULL;
    std::string Id = ToString(Context, Arguments[0]);
    AcquireSRWLockShared(&Self->Snapshot->Lock);
    auto It = Self->Snapshot->Index.find(Id);
    if (It != Self->Snapshot->Index.end())
    {
        Box = Self->Snapshot->Boxes[It->second];
        Found = true;
    }
    ReleaseSRWLockShared(&Self->Snapshot->Lock);
    if (!Found)
        return JS_NULL;
    JSValue Result = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Result, 0, JS_NewFloat64(Context, Box.X));
    JS_SetPropertyUint32(Context, Result, 1, JS_NewFloat64(Context, Box.Y));
    JS_SetPropertyUint32(Context, Result, 2, JS_NewFloat64(Context, Box.Width));
    JS_SetPropertyUint32(Context, Result, 3, JS_NewFloat64(Context, Box.Height));
    JS_SetPropertyUint32(Context, Result, 4, JS_NewFloat64(Context, Box.BorderLeft));
    JS_SetPropertyUint32(Context, Result, 5, JS_NewFloat64(Context, Box.BorderTop));
    JS_SetPropertyUint32(Context, Result, 6, JS_NewBool(Context, Box.Positioned));
    JS_SetPropertyUint32(Context, Result, 7, JS_NewBool(Context, Box.Fixed));
    JS_SetPropertyUint32(Context, Result, 8, JS_NewStringLen(Context, Box.FontFamily.data(), Box.FontFamily.size()));
    JS_SetPropertyUint32(Context, Result, 9, JS_NewFloat64(Context, Box.FontSize));
    JS_SetPropertyUint32(Context, Result, 10, JS_NewStringLen(Context, Box.Color.data(), Box.Color.size()));
    JS_SetPropertyUint32(Context, Result, 11, JS_NewBool(Context, Box.InFixed));
    JSValue Lines = JS_NewArray(Context);
    uint32_t Next = 0;
    for (const auto &Line : Box.Lines)
    {
        for (double Part : { (double)Line.x, (double)Line.y, (double)Line.width, (double)Line.height })
            JS_SetPropertyUint32(Context, Lines, Next++, JS_NewFloat64(Context, Part));
    }
    JS_SetPropertyUint32(Context, Result, 12, Lines);
    Next = 13;
    for (double Part : { Box.Area.ClientWidth, Box.Area.ClientHeight, Box.Area.ScrollWidth, Box.Area.ScrollHeight,
                         Box.Area.Left, Box.Area.Top, Box.Area.ClientLeft, Box.Area.ClientTop })
        JS_SetPropertyUint32(Context, Result, Next++, JS_NewFloat64(Context, Part));
    return Result;
}

/* The boxes of the texts directly inside an element: [id of the element before the text, x, y, width, height] for each line */
static JSValue
NativeTexts(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    std::vector<TextBox> Texts;

    if (Count >= 1 && Self->Snapshot)
    {
        std::string Id = ToString(Context, Arguments[0]);
        AcquireSRWLockShared(&Self->Snapshot->Lock);
        auto It = Self->Snapshot->Index.find(Id);
        if (It != Self->Snapshot->Index.end())
            Texts = Self->Snapshot->Boxes[It->second].Texts;
        ReleaseSRWLockShared(&Self->Snapshot->Lock);
    }
    JSValue Result = JS_NewArray(Context);
    uint32_t Next = 0;
    for (const auto &Text : Texts)
    {
        JSValue Row = JS_NewArray(Context);
        uint32_t Column = 0;
        JS_SetPropertyUint32(Context, Row, Column++, JS_NewStringLen(Context, Text.After.data(), Text.After.size()));
        for (double Part : { (double)Text.Box.x, (double)Text.Box.y, (double)Text.Box.width, (double)Text.Box.height })
            JS_SetPropertyUint32(Context, Row, Column++, JS_NewFloat64(Context, Part));
        JS_SetPropertyUint32(Context, Result, Next++, Row);
    }
    return Result;
}

static JSValue
NativeBoxes(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);
    std::vector<ElementBox> Boxes;
    JSValue Result = JS_NewArray(Context);

    if (Self->Snapshot)
    {
        AcquireSRWLockShared(&Self->Snapshot->Lock);
        Boxes = Self->Snapshot->Boxes;
        ReleaseSRWLockShared(&Self->Snapshot->Lock);
    }
    for (uint32_t Index = 0; Index < Boxes.size(); Index++)
    {
        const ElementBox &Box = Boxes[Index];
        JSValue Item = JS_NewArray(Context);
        JS_SetPropertyUint32(Context, Item, 0, JS_NewStringLen(Context, Box.Id.data(), Box.Id.size()));
        JS_SetPropertyUint32(Context, Item, 1, JS_NewFloat64(Context, Box.X));
        JS_SetPropertyUint32(Context, Item, 2, JS_NewFloat64(Context, Box.Y));
        JS_SetPropertyUint32(Context, Item, 3, JS_NewFloat64(Context, Box.Width));
        JS_SetPropertyUint32(Context, Item, 4, JS_NewFloat64(Context, Box.Height));
        JS_SetPropertyUint32(Context, Item, 5, JS_NewBool(Context, Box.InFixed));
        JS_SetPropertyUint32(Context, Item, 6, JS_NewBool(Context, Box.Positioned));
        JS_SetPropertyUint32(Context, Item, 7, Box.ZAuto ? JS_NULL : JS_NewInt32(Context, Box.ZIndex));
        JS_SetPropertyUint32(Context, Item, 8, JS_NewInt32(Context, Box.Layer));
        JS_SetPropertyUint32(Context, Result, Index, Item);
    }
    return Result;
}

static bool
PutClipboard(UINT Format, const void *Bytes, size_t Size)
{
    HGLOBAL Memory = GlobalAlloc(GMEM_MOVEABLE, Size);
    void *Target = Memory ? GlobalLock(Memory) : nullptr;

    if (!Target)
    {
        if (Memory)
            GlobalFree(Memory);
        return false;
    }
    memcpy(Target, Bytes, Size);
    GlobalUnlock(Memory);
    if (SetClipboardData(Format, Memory))
        return true;
    GlobalFree(Memory);
    return false;
}

static JSValue
NativeClipboard(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    bool Write = Count >= 1 && !JS_IsUndefined(Arguments[0]);

    if (!OpenClipboard(Self->View))
        return Write ? JS_FALSE : JS_NULL;
    if (!Write)
    {
        HANDLE Data = GetClipboardData(CF_UNICODETEXT);
        const WCHAR *Text = Data ? (const WCHAR *)GlobalLock(Data) : nullptr;
        std::string Result;

        if (Text)
        {
            Result = WideToUtf8(std::wstring(Text, wcsnlen(Text, GlobalSize(Data) / sizeof(WCHAR))));
            GlobalUnlock(Data);
        }
        CloseClipboard();
        return Text ? JS_NewStringLen(Context, Result.data(), Result.size()) : JS_NULL;
    }
    std::wstring Text = Utf8ToWide(ToString(Context, Arguments[0]));
    bool Done = EmptyClipboard() && PutClipboard(CF_UNICODETEXT, Text.c_str(), (Text.size() + 1) * sizeof(WCHAR));
    if (Done && Count >= 2 && !JS_IsUndefined(Arguments[1]))
    {
        std::string Html = ClipboardHtml(ToString(Context, Arguments[1])) + std::string(1, '\0');
        Done = PutClipboard(RegisterClipboardFormatW(L"HTML Format"), Html.data(), Html.size());
    }
    CloseClipboard();
    return JS_NewBool(Context, Done);
}

static JSValue
NativeCookie(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    DWORD Size = 0;

    if (Count < 1)
        return JS_NULL;
    std::wstring Url = Utf8ToWide(ToString(Context, Arguments[0]));
    if (Count >= 2 && !JS_IsUndefined(Arguments[1]))
    {
        std::wstring Value = Utf8ToWide(ToString(Context, Arguments[1]));
        return JS_NewBool(Context, InternetSetCookieExW(Url.c_str(), nullptr, Value.c_str(), 0, 0) != 0);
    }
    if (!InternetGetCookieExW(Url.c_str(), nullptr, nullptr, &Size, 0, nullptr) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return JS_NULL;
    if (!Size)
        return JS_NULL;
    std::wstring Text(Size + 1, L'\0');
    DWORD Capacity = Size + 1;
    if (!InternetGetCookieExW(Url.c_str(), nullptr, &Text[0], &Capacity, 0, nullptr))
        return JS_NULL;
    Text.resize(wcslen(Text.c_str()));
    std::string Narrow = WideToUtf8(Text);
    return JS_NewStringLen(Context, Narrow.data(), Narrow.size());
}

static double
LocalMilliseconds(const FILETIME &Time)
{
    SYSTEMTIME Universal, Local;
    FILETIME Shifted;

    if (!FileTimeToSystemTime(&Time, &Universal) || !SystemTimeToTzSpecificLocalTime(nullptr, &Universal, &Local) ||
        !SystemTimeToFileTime(&Local, &Shifted))
        Shifted = Time;
    ULONGLONG Ticks = ((ULONGLONG)Shifted.dwHighDateTime << 32) | Shifted.dwLowDateTime;
    return ((double)Ticks - 116444736000000000.0) / 10000.0;
}

static JSValue
NativeFileInfo(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    WCHAR Path[MAX_PATH];
    DWORD Length = ARRAYSIZE(Path);
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (Count < 1)
        return JS_NULL;
    std::wstring Url = Utf8ToWide(ToString(Context, Arguments[0]));
    if (_wcsnicmp(Url.c_str(), L"file:", 5) || FAILED(PathCreateFromUrlW(Url.c_str(), Path, &Length, 0)) ||
        !GetFileAttributesExW(Path, GetFileExInfoStandard, &Data) || (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return JS_NULL;
    JSValue Result = JS_NewArray(Context);
    JS_SetPropertyUint32(Context, Result, 0,
                         JS_NewFloat64(Context, (double)(((ULONGLONG)Data.nFileSizeHigh << 32) | Data.nFileSizeLow)));
    JS_SetPropertyUint32(Context, Result, 1, JS_NewFloat64(Context, LocalMilliseconds(Data.ftCreationTime)));
    JS_SetPropertyUint32(Context, Result, 2, JS_NewFloat64(Context, LocalMilliseconds(Data.ftLastWriteTime)));
    return Result;
}

struct DialogWait
{
    explicit DialogWait(Script *Self) : m_Self(Self)
    {
        Gate.Suspend(m_Self, true);
        Gate.Suspend(m_Self->Requests.get(), true);
        AcquireSRWLockExclusive(&SyncRequestLock);
        SettleSyncRequest(m_Self->HostThread);
        ReleaseSRWLockExclusive(&SyncRequestLock);
    }
    ~DialogWait()
    {
        Gate.Suspend(m_Self->Requests.get(), false);
        Gate.Suspend(m_Self, false);
    }
    DialogWait(const DialogWait &) = delete;
    DialogWait &operator=(const DialogWait &) = delete;

    Script *m_Self;
};

static JSValue
NativeDialog(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    DialogRequest Request;

    if (Count < 2)
        return JS_UNDEFINED;
    Request.Prompt = ToString(Context, Arguments[0]) == "prompt";
    Request.Message = Utf8ToWide(ToString(Context, Arguments[1]));
    if (Count >= 3 && !JS_IsUndefined(Arguments[2]) && !JS_IsNull(Arguments[2]))
    {
        Request.HasDefault = true;
        Request.Default = Utf8ToWide(ToString(Context, Arguments[2]));
    }
    if (!Self->Stopping)
    {
        PendingHost *Pending = new (std::nothrow) PendingHost;

        if (Pending)
        {
            DialogWait Wait(Self);

            Pending->Dialog = Request;
            if (CallHost(Self, WM_LNTWEB_DIALOG, (LPARAM)&Pending->Dialog, Pending))
                Request = Pending->Dialog;
            ReleasePending(Pending);
        }
        Restart(Self);
    }
    if (!Request.Prompt)
        return JS_NewBool(Context, Request.Accepted);
    if (!Request.Accepted || !Request.HasText)
        return JS_NULL;
    std::string Text = WideToUtf8(Request.Text);
    return JS_NewStringLen(Context, Text.data(), Text.size());
}

static JSValue
NativeFrame(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    FrameRequest Request;

    if (Count < 2)
        return JS_NULL;
    Request.Id = ToString(Context, Arguments[0]);
    Request.Url = ToString(Context, Arguments[1]);
    Request.Reload = Count > 2 && JS_ToBool(Context, Arguments[2]) > 0;
    if (Count > 3)
        Request.Name = ToString(Context, Arguments[3]);
    if (!Self->Stopping)
    {
        PendingHost *Pending = new (std::nothrow) PendingHost;

        if (Pending)
        {
            Pending->Frame = Request;
            if (CallHost(Self, WM_LNTWEB_FRAME, (LPARAM)&Pending->Frame, Pending))
                Request = Pending->Frame;
            ReleasePending(Pending);
        }
        Restart(Self);
    }
    return Request.Handle > 0 ? JS_NewFloat64(Context, Request.Handle) : JS_NULL;
}

static JSValue
NativeModalDialog(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    Script *Self = Owner(Context);
    ModalRequest Request;
    int32_t Center = 1;

    if (Count < 7 || JS_ToFloat64(Context, &Request.Width, Arguments[2]) ||
        JS_ToFloat64(Context, &Request.Height, Arguments[3]) || JS_ToFloat64(Context, &Request.Left, Arguments[4]) ||
        JS_ToFloat64(Context, &Request.Top, Arguments[5]) || JS_ToInt32(Context, &Center, Arguments[6]))
        return JS_ThrowTypeError(Context, "bad dialog request");
    Request.Url = ToString(Context, Arguments[0]);
    Request.Arguments = Self->ToValue(Arguments[1]);
    assert(Request.Arguments.Type != ScriptValue::Kind::Object && Request.Arguments.Type != ScriptValue::Kind::Function &&
           Request.Arguments.Type != ScriptValue::Kind::Host);
    Request.Center = Center != 0;
    if (!Self->Stopping)
    {
        PendingHost *Pending = new (std::nothrow) PendingHost;

        if (Pending)
        {
            DialogWait Wait(Self);

            Pending->Modal = Request;
            if (CallHost(Self, WM_LNTWEB_MODAL, (LPARAM)&Pending->Modal, Pending))
                Request = Pending->Modal;
            ReleasePending(Pending);
        }
        Restart(Self);
    }
    switch (Request.Result.Type)
    {
        case ScriptValue::Kind::Null:
        case ScriptValue::Kind::Boolean:
        case ScriptValue::Kind::Number:
        case ScriptValue::Kind::String:
            return Self->FromValue(Request.Result);
        default:
            return JS_UNDEFINED;
    }
}

static JSValue
NativeClose(JSContext *Context, JSValueConst, int, JSValueConst *)
{
    Script *Self = Owner(Context);

    if (!Self->Stopping)
        PostMessageW(Self->View, WM_LNTWEB_CLOSE, (WPARAM)Self->Sequence, 0);
    return JS_UNDEFINED;
}

static JSValue
NativeSessionUserAgent(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    typedef HRESULT (WINAPI *MAP_USER_AGENT)(const void *, WCHAR **);
    Script *Self = Owner(Context);
    DWORD Size = 0;
    int32_t Version = 0;

    if (Self->Host.UserAgent)
        return JS_NewString(Context, Self->Host.UserAgent);
    if (Count > 0 && JS_IsNumber(Arguments[0]) && JS_ToInt32(Context, &Version, Arguments[0]) == 0 && Version > 0)
    {
        HMODULE Urlmon = GetModuleHandleW(L"urlmon.dll");
        MAP_USER_AGENT Map = Urlmon ? (MAP_USER_AGENT)(void *)GetProcAddress(Urlmon, MAKEINTRESOURCEA(445)) : nullptr;
        DWORD Mode = (DWORD)Version;
        WCHAR *Agent = nullptr;

        if (Map && SUCCEEDED(Map(&Mode, &Agent)) && Agent)
        {
            std::string Text = WideToUtf8(Agent);

            CoTaskMemFree(Agent);
            return JS_NewString(Context, Text.c_str());
        }
    }
    UrlMkGetSessionOption(URLMON_OPTION_USERAGENT, nullptr, 0, &Size, 0);
    if (Size > 1)
    {
        std::vector<char> Buffer(Size + 1, '\0');
        DWORD Length = 0;

        UrlMkGetSessionOption(URLMON_OPTION_USERAGENT, Buffer.data(), Size, &Length, 0);
        if (Length && Length <= Size && Buffer[0])
            return JS_NewString(Context, Buffer.data());
    }
    return JS_NewString(Context, LNTWEB_DEFAULT_USER_AGENT);
}

static JSValue
NativeCacheDate(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    DWORD Size = 0;

    if (Count < 1)
        return JS_NULL;
    std::wstring Url = Utf8ToWide(ToString(Context, Arguments[0]));
    if (GetUrlCacheEntryInfoW(Url.c_str(), nullptr, &Size) || GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        Size < sizeof(INTERNET_CACHE_ENTRY_INFOW))
        return JS_NULL;
    std::vector<BYTE> Buffer(Size);
    INTERNET_CACHE_ENTRY_INFOW *Entry = (INTERNET_CACHE_ENTRY_INFOW *)Buffer.data();
    if (!GetUrlCacheEntryInfoW(Url.c_str(), Entry, &Size))
        return JS_NULL;
    return JS_NewFloat64(Context, LocalMilliseconds(Entry->LastSyncTime));
}

static JSValue
NativeSysColor(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    int32_t Index = 0;

    if (Count < 1 || JS_ToInt32(Context, &Index, Arguments[0]))
        return JS_NULL;
    return JS_NewInt64(Context, (int64_t)GetSysColor(Index));
}

static size_t
WideLength(const std::string &Text)
{
    return Text.empty() ? 0 : (size_t)MultiByteToWideChar(CP_UTF8, 0, Text.data(), (int)Text.size(), nullptr, 0);
}

static JSValue
NativeStorage(JSContext *Context, JSValueConst, int Count, JSValueConst *Arguments)
{
    typedef std::vector<std::pair<std::string, std::string>> StorageArea;
    static SRWLOCK Lock = SRWLOCK_INIT;
    /* FIXME: localStorage is kept for the process only, not persisted per origin */
    static std::map<std::string, StorageArea> Areas;
    const LONG Quota = 5000000;
    int32_t Operation = -1, Index = 0;
    int32_t Number = 0;
    bool Present = false;
    std::string Key, Value, Text;

    if (Count < 2 || JS_ToInt32(Context, &Operation, Arguments[0]))
        return JS_ThrowTypeError(Context, "bad storage request");
    std::string Name = ToString(Context, Arguments[1]);
    if (Count > 2)
        Key = ToString(Context, Arguments[2]);
    if (Count > 3)
        Value = ToString(Context, Arguments[3]);
    if (Count > 4 && JS_ToInt32(Context, &Index, Arguments[4]))
        return JS_EXCEPTION;
    if (Operation < 0 || Operation > 6)
        return JS_ThrowTypeError(Context, "bad storage operation");
    AcquireSRWLockExclusive(&Lock);
    StorageArea &Area = Areas[Name];
    auto Found = std::find_if(Area.begin(), Area.end(), [&](const auto &Item) { return Item.first == Key; });
    switch (Operation)
    {
        case 0:
            Number = (int32_t)Area.size();
            break;
        case 1:
            Present = Index >= 0 && (size_t)Index < Area.size();
            if (Present)
                Text = Area[Index].first;
            break;
        case 2:
            Present = Found != Area.end();
            if (Present)
                Text = Found->second;
            break;
        case 3:
            if (Found != Area.end())
                Found->second = Value;
            else
                Area.emplace_back(Key, Value);
            break;
        case 4:
            if (Found != Area.end())
                Area.erase(Found);
            break;
        case 5:
            Area.clear();
            break;
        case 6:
        {
            LONG Used = 0;

            for (const auto &Item : Area)
                Used += (LONG)(WideLength(Item.first) + WideLength(Item.second));
            Number = Quota - Used;
            break;
        }
    }
    ReleaseSRWLockExclusive(&Lock);
    if (Operation == 0 || Operation == 6)
        return JS_NewInt32(Context, Number);
    if (Operation == 1 || Operation == 2)
        return Present ? JS_NewStringLen(Context, Text.data(), Text.size()) : JS_NULL;
    return JS_UNDEFINED;
}

static std::string
LocaleName(LCID Locale)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];

    return LCIDToLocaleName(Locale, Name, ARRAYSIZE(Name), 0) > 1 ? WideToUtf8(Name) : "en-US";
}

bool
Script::Install()
{
    static const struct
    {
        const char *Name;
        JSCFunction *Function;
        int Length;
    } Functions[] = {
        { "report", NativeReport, 1 },
        { "rejections", NativeRejections, 0 },
        { "setTimer", NativeSetTimer, 2 },
        { "clearTimer", NativeClearTimer, 1 },
        { "messagePosted", NativeMessagePosted, 0 },
        { "messageHandled", NativeMessageHandled, 2 },
        { "navigate", NativeNavigate, 4 },
        { "save", NativeSave, 2 },
        { "menu", NativeMenu, 2 },
        { "request", NativeRequest, 4 },
        { "syncSend", NativeSyncSend, 1 },
        { "stopRequest", NativeStopRequest, 1 },
        { "encodeText", NativeEncodeText, 1 },
        { "decodeText", NativeDecodeText, 2 },
        { "storage", NativeStorage, 5 },
        { "fetch", NativeFetch, 1 },
        { "fetchAhead", NativeFetchAhead, 0 },
        { "stylesheet", NativeStylesheet, 2 },
        { "evalScript", NativeEvalScript, 2 },
        { "evalModule", NativeEvalModule, 2 },
        { "external", NativeExternal, 1 },
        { "state", NativeState, 1 },
        { "console", NativeConsole, 2 },
        { "limitScripts", NativeLimitScripts, 0 },
        { "random", NativeRandom, 1 },
        { "discarded", NativeDiscarded, 0 },
        { "methodRead", NativeMethodRead, 1 },
        { "hostMethod", NativeHostMethod, 1 },
        { "deleteHook", NativeDeleteHook, 2 },
        { "legacyScript", NativeLegacyScript, 1 },
        { "jscriptFunctions", NativeJScriptFunctions, 1 },
        { "plainProtoLiterals", NativePlainProtoLiterals, 1 },
        { "typeofUnknown", NativeTypeofUnknown, 1 },
        { "scroll", NativeScroll, 3 },
        { "scrollKey", NativeScrollKey, 2 },
        { "font", NativeFont, 3 },
        { "fontBytes", NativeFontBytes, 1 },
        { "fontsLoading", NativeFontsLoading, 0 },
        { "measure", NativeMeasure, 0 },
        { "show", NativeShow, 0 },
        { "waiting", NativeWaiting, 1 },
        { "imageSize", NativeImageSize, 1 },
        { "loadImage", NativeLoadImage, 2 },
        { "layout", NativeLayout, 0 },
        { "box", NativeBox, 1 },
        { "boxes", NativeBoxes, 0 },
        { "texts", NativeTexts, 1 },
        { "clipboard", NativeClipboard, 2 },
        { "cookie", NativeCookie, 2 },
        { "fileInfo", NativeFileInfo, 1 },
        { "dialog", NativeDialog, 3 },
        { "frame", NativeFrame, 2 },
        { "modalDialog", NativeModalDialog, 7 },
        { "close", NativeClose, 0 },
        { "cacheDate", NativeCacheDate, 1 },
        { "sysColor", NativeSysColor, 1 },
        { "sessionUserAgent", NativeSessionUserAgent, 1 },
    };
    std::string Language = LocaleName(LOCALE_USER_DEFAULT);
    RECT Work = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    HDC Screen = GetDC(nullptr);
    int Depth = Screen ? GetDeviceCaps(Screen, BITSPIXEL) : 0;
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Native = JS_NewObject(Context);

    if (Screen)
        ReleaseDC(nullptr, Screen);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    for (const auto &Entry : Functions)
        JS_SetPropertyStr(Context, Native, Entry.Name, JS_NewCFunction(Context, Entry.Function, Entry.Name, Entry.Length));
    JS_SetPropertyStr(Context, Native, "userAgent",
                      JS_NewString(Context, Host.UserAgent ? Host.UserAgent : LNTWEB_DEFAULT_USER_AGENT));
    JS_SetPropertyStr(Context, Native, "language", JS_NewString(Context, Language.c_str()));
    JS_SetPropertyStr(Context, Native, "systemLanguage", JS_NewString(Context, LocaleName(LOCALE_SYSTEM_DEFAULT).c_str()));
    JS_SetPropertyStr(Context, Native, "browserLanguage",
                      JS_NewString(Context, LocaleName(GetUserDefaultUILanguage()).c_str()));
    /* TODO: the cpuClass of a native ARM64 process */
    JS_SetPropertyStr(Context, Native, "cpuClass", JS_NewString(Context, sizeof(void *) == 8 ? "x64" : "x86"));
    JS_SetPropertyStr(Context, Native, "workWidth", JS_NewInt32(Context, Work.right - Work.left));
    JS_SetPropertyStr(Context, Native, "workHeight", JS_NewInt32(Context, Work.bottom - Work.top));
    JS_SetPropertyStr(Context, Native, "colorDepth", JS_NewInt32(Context, Depth));
    JS_SetPropertyStr(Context, Native, "refBase", JS_NewFloat64(Context, (double)(ULONG)Sequence * 4294967296.0));
    JS_SetPropertyStr(Context, Native, "screenWidth", JS_NewInt32(Context, GetSystemMetrics(SM_CXSCREEN)));
    JS_SetPropertyStr(Context, Native, "screenHeight", JS_NewInt32(Context, GetSystemMetrics(SM_CYSCREEN)));
    JS_SetPropertyStr(Context, Native, "viewportWidth", JS_NewInt32(Context, Width));
    JS_SetPropertyStr(Context, Native, "viewportHeight", JS_NewInt32(Context, Height));
    bool Installed = JS_SetPropertyStr(Context, Global, "__lnt", Native) >= 0;
    JS_FreeValue(Context, Global);
    return Installed;
}

bool
Script::Eval(const std::string &Code, const char *Name)
{
    JSValue Result = JS_Eval(Context, Code.c_str(), Code.size(), Name, JS_EVAL_TYPE_GLOBAL);
    bool Evaluated = !JS_IsException(Result);

    if (!Evaluated)
        ReportException(Context, Name);
    JS_FreeValue(Context, Result);
    return Evaluated;
}

bool
Script::EvalResource(int Id, const char *Name)
{
    std::shared_ptr<const std::vector<uint8_t>> Code;
    JSValue Function, Result;
    bool Evaluated;

    AcquireSRWLockShared(&CompiledLock);
    auto Found = CompiledCode.find(Id);
    if (Found != CompiledCode.end())
        Code = Found->second;
    ReleaseSRWLockShared(&CompiledLock);
    if (Code)
    {
        Function = JS_ReadObject(Context, Code->data(), Code->size(), JS_READ_OBJ_BYTECODE);
    }
    else
    {
        std::string Text;
        size_t Size = 0;
        uint8_t *Data;

        if (!LoadText(Id, Text))
            return false;
        if (Id == IDR_BOOTSTRAP || Id == IDR_LINKEDOM)
            Text = LNTWEB_SCOPE_BEGIN + Text + LNTWEB_SCOPE_END;
        Function = JS_Eval(Context, Text.c_str(), Text.size(), Name, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(Function))
        {
            ReportException(Context, Name);
            return false;
        }
        Data = JS_WriteObject(Context, &Size, Function, JS_WRITE_OBJ_BYTECODE);
        if (Data)
        {
            auto Saved = std::make_shared<const std::vector<uint8_t>>(Data, Data + Size);

            js_free(Context, Data);
            AcquireSRWLockExclusive(&CompiledLock);
            CompiledCode.emplace(Id, std::move(Saved));
            ReleaseSRWLockExclusive(&CompiledLock);
        }
        else
        {
            JS_FreeValue(Context, JS_GetException(Context));
        }
    }
    if (JS_IsException(Function))
    {
        ReportException(Context, Name);
        return false;
    }
    Result = JS_EvalFunction(Context, Function);
    Evaluated = !JS_IsException(Result);
    if (!Evaluated)
        ReportException(Context, Name);
    JS_FreeValue(Context, Result);
    return Evaluated;
}

JSValue
Script::CallGlobal(const char *Name, int Count, JSValueConst *Arguments, bool Limited)
{
    JSValue Global = JS_GetGlobalObject(Context);
    JSValue Function = JS_GetPropertyStr(Context, Global, Name);
    JSValue Result = JS_UNDEFINED;

    if (JS_IsFunction(Context, Function))
    {
        ScriptTurn Turn(this, Limited);

        Result = JS_Call(Context, Function, Global, Count, Arguments);
        if (JS_IsException(Result))
        {
            ReportException(Context, Name);
            Result = JS_UNDEFINED;
        }
    }
    JS_FreeValue(Context, Function);
    JS_FreeValue(Context, Global);
    return Result;
}

void
Script::DrainJobs()
{
    JSContext *JobContext = nullptr;

    for (int Count = 0; Count < LNTWEB_JOB_LIMIT && !Stopping; Count++)
    {
        int Status = JS_ExecutePendingJob(Runtime, &JobContext);
        if (Status == 0)
            break;
        if (Status < 0 && JobContext)
            ReportException(JobContext, "promise job");
        Dirty = true;
    }
    if (!Stopping && !LntWebTellRejections(Context, &Rejections))
        ReportException(Context, "rejected promise");
}

void
Script::Dispatch(const ScriptTask &Task)
{
    const char *Name;
    JSValue Fields, Info;
    JSValue Arguments[4];
    uint32_t Index = 0;

    switch (Task.Event)
    {
        case ScriptEvent::Click: Name = "__lntClick"; break;
        case ScriptEvent::Input:
        case ScriptEvent::Change: Name = "__lntInput"; break;
        case ScriptEvent::Submit: Name = "__lntImplicitSubmit"; break;
        case ScriptEvent::Mouse: Name = "__lntMouse"; break;
        case ScriptEvent::Key: Name = "__lntKey"; break;
        case ScriptEvent::Window: Name = "__lntWindowEvent"; break;
        default:
            assert(!"an eval task is not an input event");
            return;
    }
    Fields = JS_NewArray(Context);

    for (const auto &Field : Task.Fields)
    {
        JSValue Item = JS_NewObject(Context);
        JS_SetPropertyStr(Context, Item, "id", JS_NewStringLen(Context, Field.Id.data(), Field.Id.size()));
        if (Field.IsSelect)
            JS_SetPropertyStr(Context, Item, "index", JS_NewInt32(Context, Field.Index));
        else
            JS_SetPropertyStr(Context, Item, "value", JS_NewStringLen(Context, Field.Value.data(), Field.Value.size()));
        JS_SetPropertyUint32(Context, Fields, Index++, Item);
    }
    Arguments[0] = JS_NewStringLen(Context, Task.Id.data(), Task.Id.size());
    Arguments[1] = Fields;
    Arguments[2] = JS_NewBool(Context, Task.Event == ScriptEvent::Change);
    Info = JS_NewObject(Context);
    JS_SetPropertyStr(Context, Info, "type", JS_NewStringLen(Context, Task.Type.data(), Task.Type.size()));
    JS_SetPropertyStr(Context, Info, "related", JS_NewStringLen(Context, Task.Related.data(), Task.Related.size()));
    JS_SetPropertyStr(Context, Info, "x", JS_NewInt32(Context, Task.X));
    JS_SetPropertyStr(Context, Info, "y", JS_NewInt32(Context, Task.Y));
    JS_SetPropertyStr(Context, Info, "screenX", JS_NewInt32(Context, Task.ScreenX));
    JS_SetPropertyStr(Context, Info, "screenY", JS_NewInt32(Context, Task.ScreenY));
    JS_SetPropertyStr(Context, Info, "top", JS_NewInt32(Context, Task.Top));
    JS_SetPropertyStr(Context, Info, "button", JS_NewInt32(Context, Task.Button));
    JS_SetPropertyStr(Context, Info, "code", JS_NewInt32(Context, Task.Code));
    JS_SetPropertyStr(Context, Info, "keys", JS_NewInt32(Context, Task.Keys));
    Arguments[3] = Info;
    JS_FreeValue(Context, CallGlobal(Name, 4, Arguments));
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    JS_FreeValue(Context, Arguments[3]);
    Dirty = true;
}

void
Script::WaitHost(volatile LONG &Finished)
{
    ScriptLimit Started = Task;
    ULONGLONG Entered = Clock(), Scripts = 0;
    bool Woken = false;

    while (!Finished && !Stopping)
    {
        std::deque<ScriptTask> Nested;
        MSG Message;

        while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Finished)
            break;
        AcquireSRWLockExclusive(&Lock);
        for (auto It = Tasks.begin(); It != Tasks.end();)
        {
            if (It->Event == ScriptEvent::Eval && It->Request && It->Request->Done)
            {
                Nested.push_back(std::move(*It));
                It = Tasks.erase(It);
            }
            else
            {
                ++It;
            }
        }
        ReleaseSRWLockExclusive(&Lock);
        for (const auto &Entry : Nested)
        {
            ULONGLONG Began = Clock();

            /* an entry of its own */
            Task.Start(Began);
            Evaluate(*Entry.Request);
            Scripts += Clock() - Began;
            Started.Join(Task);
            SetEvent(Entry.Request->Done);
        }
        Task = Started;
        if (!Nested.empty())
            continue;
        if (MsgWaitForMultipleObjectsEx(1, &Wake, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0)
            Woken = true;
    }
    /* the time of the host alone is not the script's; the time of the scripts that ran inside the call is */
    ULONGLONG Waited = Clock() - Entered;

    if (Waited > Scripts)
        Task.Exclude(Waited - Scripts);
    /* The event may stand for a finished request, a picture or an event of the page, which the loop of the thread takes */
    if (Woken)
        SetEvent(Wake);
}

void
Script::Evaluate(EvalRequest &Request)
{
    if (Request.Serialize)
    {
        Request.Result.Type = ScriptValue::Kind::String;
        Request.Result.Text = Serialize(Request.Stamp);
        if (!Request.Result.Text.empty())
            LastHtml = Request.Result.Text;
        return;
    }

    JSValue Result = JS_Eval(Context, Request.Code.c_str(), Request.Code.size(), "<host>", JS_EVAL_TYPE_GLOBAL);

    if (JS_IsException(Result))
    {
        JSValue Error = JS_GetException(Context);
        Request.Result.Type = ScriptValue::Kind::Error;
        Request.Result.Text = ToString(Context, Error);
        if (Request.Report)
            NotifyError(this, Context, Error, "<host>");
        JS_FreeValue(Context, Error);
    }
    else
    {
        Request.Result = ToValue(Result);
        JS_FreeValue(Context, Result);
    }
    CloseSyncSends();
    Dirty = true;
}

void
Script::RunTimer(int32_t Id)
{
    JSValue Argument = JS_NewInt32(Context, Id);

    JS_FreeValue(Context, CallGlobal("__lntFire", 1, &Argument));
    DrainJobs();
    Dirty = true;
}

void
Script::FireTimers()
{
    bool Held = Gate.Holds(this, Wake), Turn = Gate.Turn(this, Wake);

    FireDueTimers(*this, Timers, GetTickCount64(), Turn, !Held, Info.Browser);
}

void
Script::ReceiveRequest(const RequestJob &Job)
{
    JSValue Arguments[2] = { JS_NewInt32(Context, Job.Id), JS_UNDEFINED };

    assert(Job.Part != RequestPart::Whole && Job.Id > 0);
    Task.Start(Clock());
    if (Job.Part == RequestPart::Head)
    {
        Arguments[1] = JS_NewObject(Context);
        AddAnswer(Context, Arguments[1], Job.Answer);
    }
    else if (Job.Part == RequestPart::Data)
    {
        Arguments[1] = JS_NewArrayBufferCopy(Context, (const uint8_t *)Job.Text.data(), Job.Text.size());
    }
    else
    {
        Arguments[1] = JS_NewBool(Context, Job.Done);
        ReportRefused(this, *Job.Page, Job.Refused);
        AcquireSRWLockExclusive(&Requests->Lock);
        Requests->Stopped.erase(Job.Id);
        ReleaseSRWLockExclusive(&Requests->Lock);
    }
    JS_FreeValue(Context, CallGlobal("__lntRequestPart", 2, Arguments));
    JS_FreeValue(Context, Arguments[0]);
    JS_FreeValue(Context, Arguments[1]);
    DrainJobs();
    Dirty = true;
}

void
Script::FinishRequests()
{
    std::deque<RequestJob *> Finished;

    if (SyncRequestBlocks(HostThread, Wake))
        return;
    AcquireSRWLockExclusive(&Requests->Lock);
    Finished.swap(Requests->Finished);
    ReleaseSRWLockExclusive(&Requests->Lock);
    for (RequestJob *Job : Finished)
    {
        if (!Job->Id)
        {
            if (Cache->FinishPicture())
                Dirty = NewPictures = true;
        }
        else if (Job->Part != RequestPart::Whole)
        {
            if (!Stopping)
                ReceiveRequest(*Job);
        }
        else if (!Stopping)
        {
            Task.Start(Clock());
            JSValue Arguments[2] = { JS_NewInt32(Context, Job->Id), JS_NULL };
            if (Job->Page)
                ReportRefused(this, *Job->Page, Job->Refused);
            if (Job->Done && Job->Page)
                Arguments[1] = PageRequestResult(Context, Job->Answer, Job->Text);
            else if (Job->Done)
                Arguments[1] = RequestResult(this, Context, Job->Status, Job->ResponseHeaders, Job->Data, Job->Length);
            if (Job->Done && Job->Cache)
            {
                JS_SetPropertyStr(Context, Arguments[1], "width", JS_NewInt32(Context, Job->Width));
                JS_SetPropertyStr(Context, Arguments[1], "height", JS_NewInt32(Context, Job->Height));
            }
            if (Job->Done && Job->ScriptText)
                JS_SetPropertyStr(Context, Arguments[1], "body", JS_NewStringLen(Context, Job->Text.data(), Job->Text.size()));
            JS_FreeValue(Context, CallGlobal("__lntRequestDone", 2, Arguments));
            JS_FreeValue(Context, Arguments[0]);
            JS_FreeValue(Context, Arguments[1]);
            DrainJobs();
            Dirty = true;
        }
        Gate.Delivered(Requests.get());
        delete Job;
    }
}

void
Script::Post(const std::string &Text, bool Scripted, bool Rerender, LONG Stamp)
{
    size_t Fonts = Cache->FontsLoaded();
    LoadResult *Result = Measured.Take(Text, { Fonts, (int)Width, (int)Height }).release();

    if (!Result)
        Result = BuildPage(Text, Fonts).release();
    if (!Result)
        return;
    Result->Sequence = Sequence;
    Result->Scripted = Scripted;
    Result->Rerender = Rerender;
    Result->Stamp = Stamp;
    if (Stopping || !PostMessageW(View, WM_LNTWEB_READY, 0, (LPARAM)Result))
        delete Result;
}

std::string
Script::Serialize(LONG &Stamp)
{
    Stamp = NextRenderStamp();
    JSValue Value = CallGlobal("__lntSerialize", 0, nullptr);
    std::string Text = JS_IsString(Value) ? ToString(Context, Value) : std::string();

    JS_FreeValue(Context, Value);
    return Text;
}

void
Script::Render(bool First)
{
    LONG Stamp;
    JSValue Changed = CallGlobal("__lntRenderCheck", 0, nullptr);
    bool Needed = JS_IsUndefined(Changed) || JS_ToBool(Context, Changed) != 0;

    JS_FreeValue(Context, Changed);
    bool Again = NewPictures;

    if (Again)
        Measured.LeaveText();
    NewPictures = false;
    if (!First && !Needed && !Again)
    {
        Dirty = false;
        return;
    }
    std::string Text = Serialize(Stamp);

    Dirty = false;
    if (Text.empty())
    {
        if (First)
            Post(Html, false, false, Stamp);
        return;
    }
    if (!First && !Again && Text == LastHtml)
    {
        if (MeasuredLast && MeasuredHtml != Text)
            JS_FreeValue(Context, CallGlobal("__lntMeasureAgain", 0, nullptr));
        return;
    }
    LastHtml = Text;
    MeasuredLast = false;
    Post(Text, true, !First, Stamp);
}

void
Script::Draw()
{
    ULONGLONG Start = GetTickCount64();

    Render(!Shown);
    Shown = true;
    Pace.Finish(Start, GetTickCount64());
}

void
Script::Run()
{
    bool Loaded = false;

    Runtime = JS_NewRuntime();
    if (Runtime)
    {
        CHAR Limit[16];

        if (GetEnvironmentVariableA("LNTWEB_SCRIPT_TICK_LIMIT", Limit, sizeof(Limit)) - 1 < sizeof(Limit) - 1)
        {
            TickClock = true;
            StepLimit = 0;
            TimeLimit = strtoull(Limit, nullptr, 10);
        }
        JS_SetMaxStackSize(Runtime, LNTWEB_SCRIPT_STACK - 512 * 1024);
        JS_SetMemoryLimit(Runtime, LNTWEB_SCRIPT_MEMORY);
        JS_SetInterruptHandler(Runtime, Interrupt, this);
        LntWebSetModuleLoader(Runtime);
        if (Info.Browser)
            JS_SetHostPromiseRejectionTracker(Runtime, LntWebNoteRejection, &Rejections);
        Context = JS_NewContext(Runtime);
    }
    if (Context)
    {
        JS_SetContextOpaque(Context, this);
        JS_SetTypedArrayCallable(Context, true);
        JS_SetFunctionCaller(Context, true);
        JS_SetDatePrototypeDate(Context);
        if (Install() && SetLayout(Context) && EvalResource(IDR_BOOTSTRAP, "bootstrap.js") && EvalResource(IDR_LINKEDOM, "linkedom.js"))
        {
            JSValue Arguments[3] = { JS_NewStringLen(Context, Html.data(), Html.size()),
                                     JS_NewStringLen(Context, Url.data(), Url.size()), JS_NewObject(Context) };
            JS_SetPropertyStr(Context, Arguments[2], "referrer",
                              JS_NewStringLen(Context, Info.Referrer.data(), Info.Referrer.size()));
            JS_SetPropertyStr(Context, Arguments[2], "lastModified",
                              JS_NewStringLen(Context, Info.LastModified.data(), Info.LastModified.size()));
            JS_SetPropertyStr(Context, Arguments[2], "fileSize", JS_NewFloat64(Context, (double)Info.FileSize));
            JS_SetPropertyStr(Context, Arguments[2], "navigationType", JS_NewInt32(Context, Info.NavigationType));
            JS_SetPropertyStr(Context, Arguments[2], "inPlaceActive", JS_NewBool(Context, Info.InPlaceActive));
            JS_SetPropertyStr(Context, Arguments[2], "designMode", JS_NewBool(Context, Info.DesignMode));
            JS_SetPropertyStr(Context, Arguments[2], "browser", JS_NewBool(Context, Info.Browser));
            JS_SetPropertyStr(Context, Arguments[2], "parentMode", JS_NewInt32(Context, Info.ParentMode));
            JS_SetPropertyStr(Context, Arguments[2], "windowName", JS_NewStringLen(Context, Info.WindowName.data(), Info.WindowName.size()));
            JS_SetPropertyStr(Context, Arguments[2], "mimeName",
                              JS_NewStringLen(Context, Info.MimeName.data(), Info.MimeName.size()));
            JS_SetPropertyStr(Context, Arguments[2], "security",
                              JS_NewStringLen(Context, Info.Security.data(), Info.Security.size()));
            if (Info.Dialog)
            {
                JS_SetPropertyStr(Context, Arguments[2], "dialog", JS_TRUE);
                JS_SetPropertyStr(Context, Arguments[2], "dialogArguments", FromValue(Info.DialogArguments));
            }
            JSValue Result = CallGlobal("__lntLoad", 3, Arguments, false);
            Loaded = JS_ToBool(Context, Result) > 0;
            JS_FreeValue(Context, Result);
            for (JSValue &Argument : Arguments)
                JS_FreeValue(Context, Argument);
        }
    }
    if (!Loaded)
    {
        Post(Html, false, false, NextRenderStamp());
        NotifyState(this, "interactive");
        NotifyState(this, "complete");
    }
    else
    {
        if (Info.Browser)
            Cache->LoadInBackground(Wake);
        JS_FreeValue(Context, CallGlobal("__lntRunScripts", 0, nullptr, false));
        DrainJobs();
        JS_FreeValue(Context, CallGlobal("__lntReady", 0, nullptr));
        DrainJobs();
        Task.Stop();
        if (!Stopping)
            Draw();
    }

    while (Loaded && !Stopping)
    {
        ULONGLONG Now = GetTickCount64(), Due = ~0ULL;
        DWORD Wait = INFINITE;
        std::deque<ScriptTask> Pending;
        bool Held = Gate.Holds(this, Wake), Turn = Gate.Turn(this, Wake);

        StartPictures();
        for (const auto &Timer : Timers)
        {
            if (Timer.second ? !Held : Turn)
                Due = std::min(Due, Timer.second);
        }
        if (Dirty)
            Due = std::min(Due, Pace.Due());
        if (Due != ~0ULL)
            Wait = Due <= Now ? 0 : (DWORD)std::min<ULONGLONG>(Due - Now, 0x7FFFFFFF);
        WaitForSingleObject(Wake, Wait);
        if (Stopping)
            break;

        AcquireSRWLockExclusive(&Lock);
        Pending.swap(Tasks);
        ReleaseSRWLockExclusive(&Lock);
        InTask = true;
        /* Each task has a time limit of its own */
        for (const auto &Entry : Pending)
        {
            if (Stopping)
                break;
            Task.Start(Clock());
            if (Entry.Event == ScriptEvent::Eval)
            {
                Evaluate(*Entry.Request);
                DrainJobs();
                if (Entry.Request->Done)
                    SetEvent(Entry.Request->Done);
                continue;
            }
            Dispatch(Entry);
            DrainJobs();
        }
        Task.Start(Clock());
        FinishRequests();
        if (Info.Browser && FontChanges != Cache->FontChanges())
        {
            FontChanges = Cache->FontChanges();
            Task.Start(Clock());
            JS_FreeValue(Context, CallGlobal("__lntFonts", 0, nullptr));
            DrainJobs();
        }
        Task.Start(Clock());
        FireTimers();
        DrainJobs();
        CloseSyncSends();
        Task.Stop();
        InTask = false;
        if (!Stopping && Dirty && GetTickCount64() >= Pace.Due())
            Draw();
    }

    AcquireSRWLockExclusive(&Requests->Lock);
    Requests->Closed = true;
    ReleaseSRWLockExclusive(&Requests->Lock);
    Cache->DropAhead();
    Gate.Remove(this);
    if (Runtime)
        JS_SetHostPromiseRejectionTracker(Runtime, nullptr, nullptr);
    if (Context)
    {
        JS_FreeValue(Context, LntWebTakeRejections(Context, &Rejections));
        JS_FreeContext(Context);
    }
    if (Runtime)
        JS_FreeRuntime(Runtime);
    Context = nullptr;
    Runtime = nullptr;
}

static DWORD WINAPI
ScriptThread(LPVOID Parameter)
{
    {
        std::shared_ptr<Script> Engine = std::move(*(std::shared_ptr<Script> *)Parameter);
        delete (std::shared_ptr<Script> *)Parameter;
        HRESULT Com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        try
        {
            Engine->Run();
        }
        catch (...)
        {
        }
        SetEvent(Engine->Exited);
        Engine.reset();
        if (SUCCEEDED(Com))
            CoUninitialize();
    }
    FreeLibraryAndExitThread(Module, 0);
}

std::shared_ptr<Script>
StartScript(HWND View, LONG Sequence, const LNTWEB_HOST &Host, const std::shared_ptr<Resources> &Cache,
            const std::string &Html, const std::string &Url, int Width, int Height, int Dpi,
            const std::shared_ptr<LayoutSnapshot> &Snapshot, const DocumentInfo &Info)
{
    std::shared_ptr<Script> Engine = std::make_shared<Script>();
    HMODULE Pinned;
    HANDLE Thread;

    Engine->View = View;
    Engine->HostThread = GetWindowThreadProcessId(View, nullptr);
    Engine->Sequence = Sequence;
    Engine->Host = Host;
    Engine->Cache = Cache;
    Engine->Html = Html;
    Engine->Url = Url;
    Engine->Width = Width;
    Engine->Height = Height;
    Engine->Dpi = Dpi;
    Engine->Snapshot = Snapshot;
    Engine->Info = Info;
    Engine->Wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Engine->Exited = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!Engine->Wake || !Engine->Exited ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)ScriptThread, &Pinned))
    {
        return nullptr;
    }
    auto *Holder = new std::shared_ptr<Script>(Engine);
    Thread = CreateThread(nullptr, LNTWEB_SCRIPT_STACK, ScriptThread, Holder, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!Thread)
    {
        delete Holder;
        FreeLibrary(Pinned);
        return nullptr;
    }
    CloseHandle(Thread);
    return Engine;
}

void
PostScriptTask(const std::shared_ptr<Script> &Engine, ScriptTask &&Task)
{
    if (!Engine)
        return;
    AcquireSRWLockExclusive(&Engine->Lock);
    Engine->Tasks.push_back(std::move(Task));
    ReleaseSRWLockExclusive(&Engine->Lock);
    SetEvent(Engine->Wake);
}

void
ResizeScript(const std::shared_ptr<Script> &Engine, int Width, int Height)
{
    if (!Engine)
        return;
    InterlockedExchange(&Engine->Width, std::max(Width, 1));
    InterlockedExchange(&Engine->Height, std::max(Height, 1));
}

void
GivePageBack(const std::shared_ptr<Script> &Engine, std::unique_ptr<LoadResult> Page)
{
    AcquireSRWLockExclusive(&Engine->Lock);
    Engine->Returned.swap(Page);
    ReleaseSRWLockExclusive(&Engine->Lock);
}

void
StopScript(const std::shared_ptr<Script> &Engine)
{
    if (!Engine)
        return;
    InterlockedExchange(&Engine->Stopping, 1);
    SetEvent(Engine->Wake);
}

bool
PostScriptEval(const std::shared_ptr<Script> &Engine, const std::string &Code)
{
    ScriptTask Task;

    if (!Engine || Engine->Stopping)
        return false;
    Task.Event = ScriptEvent::Eval;
    Task.Request = std::make_shared<EvalRequest>();
    Task.Request->Code = Code;
    PostScriptTask(Engine, std::move(Task));
    return true;
}

static bool
RunRequest(const std::shared_ptr<Script> &Engine, const std::shared_ptr<EvalRequest> &Request)
{
    HANDLE Events[2];
    ScriptTask Task;

    if (!Engine || Engine->Stopping)
        return false;
    Request->Done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!Request->Done)
        return false;
    Events[0] = Request->Done;
    Events[1] = Engine->Exited;
    Task.Event = ScriptEvent::Eval;
    Task.Request = Request;
    PostScriptTask(Engine, std::move(Task));

    EnterHostWait();
    for (;;)
    {
        DWORD Wait = MsgWaitForMultipleObjectsEx(2, Events, INFINITE, QS_SENDMESSAGE, 0);
        MSG Message;

        if (Wait != WAIT_OBJECT_0 + 2)
            break;
        PeekMessageW(&Message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    LeaveHostWait(Engine->View);
    bool Completed = WaitForSingleObject(Request->Done, 0) == WAIT_OBJECT_0;
    CloseHandle(Request->Done);
    Request->Done = nullptr;
    return Completed;
}

bool
EvaluateScript(const std::shared_ptr<Script> &Engine, const std::string &Code, ScriptValue &Result, bool Report)
{
    std::shared_ptr<EvalRequest> Request = std::make_shared<EvalRequest>();

    Request->Code = Code;
    Request->Report = Report;
    if (!RunRequest(Engine, Request))
        return false;
    Result = Request->Result;
    return true;
}

bool
SerializeScript(const std::shared_ptr<Script> &Engine, std::string &Html, LONG &Stamp)
{
    std::shared_ptr<EvalRequest> Request = std::make_shared<EvalRequest>();

    Request->Serialize = true;
    if (!RunRequest(Engine, Request) || Request->Result.Text.empty())
        return false;
    Html = std::move(Request->Result.Text);
    Stamp = Request->Stamp;
    return true;
}

/* False while a synchronous request still holds the others back: the end of its host wait asks again */
bool
WakeDeferredRequests()
{
    std::vector<HANDLE> Wake;
    DWORD Thread = GetCurrentThreadId();

    AcquireSRWLockExclusive(&SyncRequestLock);
    if (HostWaits.find(Thread) == HostWaits.end())
        SettleSyncRequest(Thread);
    if (SendIsOpen(Thread))
    {
        ReleaseSRWLockExclusive(&SyncRequestLock);
        return false;
    }
    auto Deferred = DeferredWakes.find(Thread);
    if (Deferred != DeferredWakes.end())
    {
        Wake.swap(Deferred->second);
        DeferredWakes.erase(Deferred);
    }
    ReleaseSRWLockExclusive(&SyncRequestLock);
    for (HANDLE Event : Wake)
    {
        SetEvent(Event);
        CloseHandle(Event);
    }
    return true;
}

bool
ParkForeignCall(HWND View, LONG Sequence, void *Pending)
{
    DWORD Thread = GetCurrentThreadId();
    bool Parked = false;

    AcquireSRWLockExclusive(&SyncRequestLock);
    auto Request = SyncRequests.find(Thread);
    if (Request != SyncRequests.end() && Request->second.second != View && SendIsOpen(Thread))
    {
        PendingHost *Call = (PendingHost *)Pending;

        Call->Parked = 1;
        InterlockedIncrement(&Call->Refs);
        ParkedCalls[Thread].push_back({ View, Sequence, Call });
        Parked = true;
    }
    ReleaseSRWLockExclusive(&SyncRequestLock);
    return Parked;
}

void *
NextParkedCall(HWND *View, LONG *Sequence)
{
    DWORD Thread = GetCurrentThreadId();
    PendingHost *Pending = nullptr;

    AcquireSRWLockExclusive(&SyncRequestLock);
    auto Parked = ParkedCalls.find(Thread);
    if (Parked != ParkedCalls.end() && !Parked->second.empty())
    {
        *View = Parked->second.front().View;
        *Sequence = Parked->second.front().Sequence;
        Pending = Parked->second.front().Pending;
        Parked->second.erase(Parked->second.begin());
        if (Parked->second.empty())
            ParkedCalls.erase(Parked);
    }
    ReleaseSRWLockExclusive(&SyncRequestLock);
    return Pending;
}

void
FinishParkedCall(void *Pending)
{
    PendingHost *Call = (PendingHost *)Pending;

    InterlockedExchange(&Call->Finished, 1);
    ReleasePending(Call);
}

}
