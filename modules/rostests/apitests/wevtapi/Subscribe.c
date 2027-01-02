/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test EvtSubscribe and EvtCancel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winreg.h>
#include <winevt.h>

#define FUTURE    EvtSubscribeToFutureEvents
#define OLDEST    EvtSubscribeStartAtOldestRecord
#define BOOKMARK  EvtSubscribeStartAfterBookmark
#define TOLERATE  EvtSubscribeTolerateQueryErrors
#define EXACT     EvtSubscribeStrict
#define UNTOUCHED 0x55555555
#define GUARD     60000

typedef struct _DELIVERY
{
    HANDLE Delivered;
    HANDLE Continue;
    EVT_HANDLE Subscription;
    EVT_HANDLE Event;
    volatile LONG Count;
    DWORD Thread;
    DWORD Result;
    DWORD Error;
    EVT_SUBSCRIBE_NOTIFY_ACTION Action;
    CHAR Text[128];
} DELIVERY;

static const WCHAR Log[] = L"Application";
static BOOL (WINAPI *pEvtCancel)(EVT_HANDLE);
static WCHAR Source[64], Filter[128];
static HANDLE Writer;

static VOID
WriteTo(HANDLE Target, PCWSTR Text)
{
    ok(ReportEventW(Target, EVENTLOG_INFORMATION_TYPE, 0, 1, NULL, 1, 0, &Text, NULL), "ReportEventW failed: %lu\n", GetLastError());
}

static VOID
WriteText(PCWSTR Text)
{
    WriteTo(Writer, Text);
}

static VOID
AppendText(EVT_HANDLE Event, PSTR Text)
{
    static const WCHAR Start[] = L"<Data>";
    WCHAR Buffer[4096], *Data, *End;
    DWORD Used, Count;

    if (!EvtRender(NULL, Event, EvtRenderEventXml, sizeof(Buffer), Buffer, &Used, &Count))
    {
        sprintf(Text + strlen(Text), "(%lu)", GetLastError());
        return;
    }
    Data = wcsstr(Buffer, Start);
    if (Data == NULL)
        return;
    Data += ARRAYSIZE(Start) - 1;
    End = wcschr(Data, L'<');
    if (End != NULL)
        *End = UNICODE_NULL;
    sprintf(Text + strlen(Text), "%s%ls", *Text ? " " : "", Data);
}

static VOID
ExpectNext(INT Line, EVT_HANDLE Subscription, DWORD Size, DWORD Error, PCSTR Texts)
{
    EVT_HANDLE Events[16];
    DWORD Count = UNTOUCHED, Index, Status;
    CHAR Text[512] = "";
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = EvtNext(Subscription, Size, Events, 0, 0, &Count);
    Status = Result ? ERROR_SUCCESS : GetLastError();
    ok_(__FILE__, Line)(Status == Error, "got %lu, expected %lu\n", Status, Error);
    for (Index = 0; Result && Index < Count && Index < ARRAYSIZE(Events); Index++)
    {
        AppendText(Events[Index], Text);
        ok_(__FILE__, Line)(EvtClose(Events[Index]), "EvtClose failed\n");
    }
    ok_(__FILE__, Line)(!strcmp(Text, Texts), "got '%s', expected '%s'\n", Text, Texts);
    if (Error == ERROR_NO_MORE_ITEMS || Error == ERROR_CANCELLED)
        ok_(__FILE__, Line)(Count == 0, "count %lu\n", Count);
    else if (Error != ERROR_SUCCESS)
        ok_(__FILE__, Line)(Count == UNTOUCHED, "count %lu\n", Count);
}

#define NEXT(Subscription, Size, Error, Texts) ExpectNext(__LINE__, Subscription, Size, Error, Texts)
#define SIGNALED(Event) ok(WaitForSingleObject(Event, GUARD) == WAIT_OBJECT_0, "not signaled\n")
#define QUIET(Event) ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "signaled\n")

static EVT_HANDLE
Subscribe(HANDLE Signal, PCWSTR Query, EVT_HANDLE Bookmark, DWORD Flags)
{
    EVT_HANDLE Subscription = EvtSubscribe(NULL, Signal, Log, Query, Bookmark, NULL, NULL, Flags);

    ok(Subscription != NULL, "EvtSubscribe failed: %lu\n", GetLastError());
    return Subscription;
}

static DWORD WINAPI
DeliverEvent(EVT_SUBSCRIBE_NOTIFY_ACTION Action, PVOID Context, EVT_HANDLE Event)
{
    DELIVERY *Delivery = Context;

    Delivery->Action = Action;
    Delivery->Thread = GetCurrentThreadId();
    if (Action == EvtSubscribeActionDeliver)
    {
        Delivery->Event = Event;
        AppendText(Event, Delivery->Text);
    }
    else
    {
        Delivery->Error = (DWORD)(ULONG_PTR)Event;
    }
    InterlockedIncrement(&Delivery->Count);
    if (Delivery->Subscription != NULL)
        ok(EvtClose(Delivery->Subscription), "EvtClose failed: %lu\n", GetLastError());
    ReleaseSemaphore(Delivery->Delivered, 1, NULL);
    if (Delivery->Continue != NULL)
        WaitForSingleObject(Delivery->Continue, INFINITE);
    return Delivery->Result;
}

static VOID
TestParameters(HANDLE Event)
{
    static const WCHAR One[] = L"<QueryList><Query Id=\"0\"><Select Path=\"Application\">*</Select></Query></QueryList>";
    static const WCHAR Two[] = L"<QueryList><Query Id=\"0\"><Select Path=\"Application\">*</Select><Select Path=\"System\">*</Select></Query></QueryList>";
    static const WCHAR Part[] = L"<QueryList><Query Id=\"0\"><Select Path=\"Application\">*</Select><Select Path=\"LntNoLog\">*</Select></Query></QueryList>";
    const EVT_HANDLE Empty = EvtCreateBookmark(NULL);
    const struct
    {
        HANDLE Signal;
        PCWSTR Path;
        PCWSTR Query;
        EVT_HANDLE Bookmark;
        EVT_SUBSCRIBE_CALLBACK Callback;
        DWORD Flags;
        DWORD Error;
    } Tests[] =
    {
        { Event, NULL, NULL, NULL, NULL, FUTURE, ERROR_EVT_INVALID_CHANNEL_PATH },
        { Event, L"", NULL, NULL, NULL, FUTURE, ERROR_EVT_INVALID_CHANNEL_PATH },
        { Event, NULL, L"*", NULL, NULL, FUTURE, ERROR_EVT_INVALID_CHANNEL_PATH },
        { NULL, Log, NULL, NULL, NULL, FUTURE, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, DeliverEvent, FUTURE, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, 0, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, BOOKMARK, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, BOOKMARK | EXACT, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, Empty, NULL, FUTURE, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, Empty, NULL, OLDEST, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, Empty, NULL, BOOKMARK, ERROR_SUCCESS },
        { Event, Log, NULL, Empty, NULL, BOOKMARK | EXACT, ERROR_NOT_FOUND },
        { Event, Log, NULL, (EVT_HANDLE)0x12345, NULL, BOOKMARK, ERROR_INVALID_HANDLE },
        { Event, Log, NULL, NULL, NULL, FUTURE | 4, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, FUTURE | 0x100, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, FUTURE | 0x200, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, FUTURE | 0x20000, ERROR_INVALID_PARAMETER },
        { Event, Log, NULL, NULL, NULL, FUTURE | EXACT, ERROR_SUCCESS },
        { Event, L"LntNoLog", NULL, NULL, NULL, FUTURE, ERROR_EVT_CHANNEL_NOT_FOUND },
        { Event, L"LntNoLog", NULL, NULL, NULL, FUTURE | TOLERATE, ERROR_SUCCESS },
        { Event, Log, L"*[", NULL, NULL, FUTURE, ERROR_EVT_INVALID_QUERY },
        { Event, Log, L"*[", NULL, NULL, FUTURE | TOLERATE, ERROR_SUCCESS },
        { Event, Log, L"*", NULL, NULL, FUTURE, ERROR_SUCCESS },
        { Event, NULL, One, NULL, NULL, FUTURE, ERROR_SUCCESS },
        { Event, NULL, Two, NULL, NULL, FUTURE, ERROR_SUCCESS },
        { Event, NULL, Part, NULL, NULL, FUTURE, ERROR_EVT_CHANNEL_NOT_FOUND },
        { Event, NULL, Part, NULL, NULL, FUTURE | TOLERATE, ERROR_SUCCESS },
        { (HANDLE)0x0FFFFFF0, Log, NULL, NULL, NULL, FUTURE, ERROR_INVALID_HANDLE },
        { INVALID_HANDLE_VALUE, Log, NULL, NULL, NULL, FUTURE, ERROR_INVALID_PARAMETER },
    };
    EVT_HANDLE Subscription;
    DWORD Index, Error;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        Subscription = EvtSubscribe(NULL, Tests[Index].Signal, Tests[Index].Path, Tests[Index].Query, Tests[Index].Bookmark, NULL,
                                    Tests[Index].Callback, Tests[Index].Flags);
        Error = Subscription != NULL ? ERROR_SUCCESS : GetLastError();
        ok(Error == Tests[Index].Error, "%lu: got %lu, expected %lu\n", Index, Error, Tests[Index].Error);
        if (Subscription != NULL)
            ok(EvtClose(Subscription), "%lu: EvtClose failed\n", Index);
    }
    SetLastError(0xdeadbeef);
    Subscription = EvtSubscribe((EVT_HANDLE)0x12345, Event, Log, NULL, NULL, NULL, NULL, FUTURE);
    ok(Subscription == NULL, "subscribed\n");
    ok_err(ERROR_INVALID_HANDLE);
    EvtClose(Empty);
}

static VOID
TestSignal(HANDLE Event)
{
    const HANDLE Fence = CreateEventW(NULL, FALSE, FALSE, NULL);
    EVT_HANDLE Subscription, Other;
    EVT_VARIANT Info[16];
    DWORD Used;

    ResetEvent(Event);
    Subscription = Subscribe(Event, Filter, NULL, FUTURE);
    Other = Subscribe(Fence, Filter, NULL, FUTURE);
    NEXT(Other, 4, ERROR_NO_MORE_ITEMS, "");
    WriteText(L"one");
    SIGNALED(Fence);
    QUIET(Event);
    NEXT(Other, 4, ERROR_SUCCESS, "one");
    NEXT(Other, 4, ERROR_NO_MORE_ITEMS, "");
    NEXT(Subscription, 0, ERROR_INVALID_PARAMETER, "");
    NEXT(Subscription, 4, ERROR_SUCCESS, "one");
    NEXT(Subscription, 4, ERROR_NO_MORE_ITEMS, "");
    NEXT(Subscription, 4, ERROR_INVALID_OPERATION, "");
    QUIET(Event);

    WriteText(L"two");
    SIGNALED(Event);
    QUIET(Event);
    WriteText(L"three");
    WriteText(L"four");
    SIGNALED(Fence);
    NEXT(Subscription, 1, ERROR_SUCCESS, "two");
    QUIET(Event);
    NEXT(Subscription, 1, ERROR_SUCCESS, "three");
    NEXT(Subscription, 1, ERROR_SUCCESS, "four");
    QUIET(Event);
    NEXT(Subscription, 1, ERROR_NO_MORE_ITEMS, "");

    ok(!EvtSeek(Subscription, 0, NULL, 0, EvtSeekRelativeToFirst), "EvtSeek succeeded\n");
    ok_err(ERROR_INVALID_HANDLE);
    ok(EvtGetQueryInfo(Subscription, EvtQueryNames, sizeof(Info), Info, &Used), "EvtGetQueryInfo failed: %lu\n", GetLastError());
    ok(Info[0].Count == 1, "count %lu\n", Info[0].Count);
    ok(!wcscmp(Info[0].StringArr[0], Log), "got %ls\n", Info[0].StringArr[0]);

    ok(EvtClose(Subscription), "EvtClose failed\n");
    NEXT(Subscription, 1, ERROR_INVALID_HANDLE, "");
    ok(EvtClose(Other), "EvtClose failed\n");
    CloseHandle(Fence);
}

static VOID
TestFilter(HANDLE Event)
{
    EVT_HANDLE Subscription;

    ResetEvent(Event);
    Subscription = Subscribe(Event, L"*[EventData[Data='wanted']]", NULL, FUTURE);
    NEXT(Subscription, 4, ERROR_NO_MORE_ITEMS, "");
    WriteText(L"other");
    WriteText(L"wanted");
    SIGNALED(Event);
    NEXT(Subscription, 4, ERROR_SUCCESS, "wanted");
    NEXT(Subscription, 4, ERROR_NO_MORE_ITEMS, "");
    ok(EvtClose(Subscription), "EvtClose failed\n");
}

static VOID
TestStart(HANDLE Event)
{
    EVT_HANDLE Subscription, Bookmark, Query, First;
    DWORD Count;

    ResetEvent(Event);
    Subscription = Subscribe(Event, Filter, NULL, OLDEST);
    QUIET(Event);
    NEXT(Subscription, 2, ERROR_SUCCESS, "one two");
    NEXT(Subscription, 16, ERROR_SUCCESS, "three four other wanted");
    NEXT(Subscription, 16, ERROR_NO_MORE_ITEMS, "");
    WriteText(L"five");
    SIGNALED(Event);
    NEXT(Subscription, 16, ERROR_SUCCESS, "five");
    ok(EvtClose(Subscription), "EvtClose failed\n");

    Query = EvtQuery(NULL, Log, Filter, EvtQueryChannelPath);
    ok(Query != NULL, "EvtQuery failed: %lu\n", GetLastError());
    ok(EvtSeek(Query, 3, NULL, 0, EvtSeekRelativeToFirst), "EvtSeek failed: %lu\n", GetLastError());
    ok(EvtNext(Query, 1, &First, 0, 0, &Count), "EvtNext failed: %lu\n", GetLastError());
    Bookmark = EvtCreateBookmark(NULL);
    ok(EvtUpdateBookmark(Bookmark, First), "EvtUpdateBookmark failed: %lu\n", GetLastError());
    EvtClose(First);
    EvtClose(Query);
    Subscription = Subscribe(Event, Filter, Bookmark, BOOKMARK);
    NEXT(Subscription, 16, ERROR_SUCCESS, "other wanted five");
    NEXT(Subscription, 16, ERROR_NO_MORE_ITEMS, "");
    ok(EvtClose(Subscription), "EvtClose failed\n");
    Subscription = Subscribe(Event, Filter, Bookmark, BOOKMARK | EXACT);
    NEXT(Subscription, 16, ERROR_SUCCESS, "other wanted five");
    ok(EvtClose(Subscription), "EvtClose failed\n");
    EvtClose(Bookmark);

    Bookmark = EvtCreateBookmark(NULL);
    Subscription = Subscribe(Event, Filter, Bookmark, BOOKMARK);
    NEXT(Subscription, 16, ERROR_SUCCESS, "one two three four other wanted five");
    ok(EvtClose(Subscription), "EvtClose failed\n");
    EvtClose(Bookmark);
}

static VOID
TestCancel(HANDLE Event)
{
    EVT_HANDLE Subscription;

    if (pEvtCancel == NULL)
    {
        ok(FALSE, "EvtCancel is missing\n");
        return;
    }
    ResetEvent(Event);
    Subscription = Subscribe(Event, Filter, NULL, FUTURE);
    NEXT(Subscription, 4, ERROR_NO_MORE_ITEMS, "");
    WriteText(L"cancel");
    SIGNALED(Event);
    NEXT(Subscription, 4, ERROR_SUCCESS, "cancel");
    ok(pEvtCancel(Subscription), "EvtCancel failed: %lu\n", GetLastError());
    NEXT(Subscription, 4, ERROR_CANCELLED, "");
    NEXT(Subscription, 4, ERROR_CANCELLED, "");
    ok(pEvtCancel(Subscription), "EvtCancel failed: %lu\n", GetLastError());
    ok(EvtClose(Subscription), "EvtClose failed\n");
    ok(!pEvtCancel(Subscription), "EvtCancel succeeded\n");
    ok_err(ERROR_INVALID_HANDLE);
}

static DWORD WINAPI
CloseThread(PVOID Subscription)
{
    return EvtClose(Subscription);
}

static VOID
TestCallback(VOID)
{
    DELIVERY Delivery = { NULL }, Closing = { NULL };
    EVT_HANDLE Subscription;
    HANDLE Thread;
    DWORD Code;

    Delivery.Delivered = CreateSemaphoreW(NULL, 0, 100, NULL);
    Closing.Delivered = CreateSemaphoreW(NULL, 0, 100, NULL);

    Subscription = EvtSubscribe(NULL, NULL, Log, Filter, NULL, &Delivery, DeliverEvent, FUTURE);
    ok(Subscription != NULL, "EvtSubscribe failed: %lu\n", GetLastError());
    Delivery.Result = ERROR_ACCESS_DENIED;
    WriteText(L"six");
    SIGNALED(Delivery.Delivered);
    ok(Delivery.Action == EvtSubscribeActionDeliver, "action %d\n", Delivery.Action);
    ok(Delivery.Thread != GetCurrentThreadId(), "called on this thread\n");
    NEXT(Subscription, 1, ERROR_INVALID_HANDLE, "");
    WriteText(L"seven");
    WriteText(L"eight");
    SIGNALED(Delivery.Delivered);
    SIGNALED(Delivery.Delivered);
    if (pEvtCancel != NULL)
    {
        ok(pEvtCancel(Subscription), "EvtCancel failed: %lu\n", GetLastError());
        SIGNALED(Delivery.Delivered);
        ok(Delivery.Action == EvtSubscribeActionError, "action %d\n", Delivery.Action);
        ok(Delivery.Error == RPC_S_CALL_CANCELLED, "error %lu\n", Delivery.Error);
        WriteText(L"nine");
    }
    ok(EvtClose(Subscription), "EvtClose failed\n");
    ok(!EvtClose(Delivery.Event), "the event is still open\n");
    ok_err(ERROR_INVALID_HANDLE);
    ok(!strcmp(Delivery.Text, "six seven eight"), "got '%s'\n", Delivery.Text);

    Closing.Continue = CreateEventW(NULL, TRUE, FALSE, NULL);
    Subscription = EvtSubscribe(NULL, NULL, Log, Filter, NULL, &Closing, DeliverEvent, FUTURE);
    ok(Subscription != NULL, "EvtSubscribe failed: %lu\n", GetLastError());
    WriteText(L"ten");
    SIGNALED(Closing.Delivered);
    Thread = CreateThread(NULL, 0, CloseThread, Subscription, 0, NULL);
    QUIET(Thread);
    SetEvent(Closing.Continue);
    SIGNALED(Thread);
    ok(GetExitCodeThread(Thread, &Code) && Code == TRUE, "EvtClose failed\n");
    CloseHandle(Thread);
    WriteText(L"eleven");
    ok(Closing.Count == 1, "%ld calls\n", Closing.Count);

    ok(Delivery.Count == (pEvtCancel != NULL ? 4 : 3), "%ld calls\n", Delivery.Count);
    CloseHandle(Closing.Continue);
    CloseHandle(Closing.Delivered);
    CloseHandle(Delivery.Delivered);
}

static VOID
TestCloseInCallback(HANDLE Event)
{
    static DELIVERY Delivery;
    EVT_HANDLE Subscription, Query;

    ResetEvent(Event);
    Query = Subscribe(Event, Filter, NULL, FUTURE);
    NEXT(Query, 4, ERROR_NO_MORE_ITEMS, "");
    Delivery.Delivered = CreateSemaphoreW(NULL, 0, 100, NULL);
    Subscription = EvtSubscribe(NULL, NULL, Log, Filter, NULL, &Delivery, DeliverEvent, FUTURE);
    ok(Subscription != NULL, "EvtSubscribe failed: %lu\n", GetLastError());
    Delivery.Subscription = Subscription;
    WriteText(L"twelve");
    SIGNALED(Delivery.Delivered);
    ok(!EvtClose(Subscription), "still open\n");
    ok_err(ERROR_INVALID_HANDLE);
    SIGNALED(Event);
    NEXT(Query, 4, ERROR_SUCCESS, "twelve");
    NEXT(Query, 4, ERROR_NO_MORE_ITEMS, "");
    WriteText(L"thirteen");
    SIGNALED(Event);
    ok(Delivery.Count == 1, "%ld calls\n", Delivery.Count);
    ok(EvtClose(Query), "EvtClose failed\n");
}

static VOID
TestClear(HANDLE Event)
{
    WCHAR Name[40], Key[128], File[MAX_PATH];
    FILETIME Now;
    DWORD Disposition;
    LONG Status;
    EVT_HANDLE Subscription;
    HANDLE Target = NULL;
    HKEY Registered;

    GetSystemTimeAsFileTime(&Now);
    _snwprintf(Name, ARRAYSIZE(Name), L"Lnt%08lx%08lx%08lx", Now.dwLowDateTime, Now.dwHighDateTime, GetCurrentProcessId());
    _snwprintf(Key, ARRAYSIZE(Key), L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\%ls", Name);
    _snwprintf(File, ARRAYSIZE(File), L"%%SystemRoot%%\\System32\\Config\\%ls.evt", Name);
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &Registered, &Disposition);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("Only administrators can create a log\n");
        return;
    }
    ok(Status == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Registered);
        skip("Log %ls already exists\n", Name);
        return;
    }

    Status = RegSetValueExW(Registered, L"File", 0, REG_EXPAND_SZ, (const BYTE *)File, (wcslen(File) + 1) * sizeof(WCHAR));
    RegCloseKey(Registered);
    ok(Status == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Cleanup;
    Target = RegisterEventSourceW(NULL, Name);
    ok(Target != NULL, "RegisterEventSourceW failed: %lu\n", GetLastError());
    if (!Target)
        goto Cleanup;

    ResetEvent(Event);
    Subscription = EvtSubscribe(NULL, Event, Name, NULL, NULL, NULL, NULL, OLDEST);
    ok(Subscription != NULL, "EvtSubscribe failed: %lu\n", GetLastError());
    if (!Subscription)
        goto Cleanup;
    WriteTo(Target, L"a");
    NEXT(Subscription, 1, ERROR_SUCCESS, "a");
    WriteTo(Target, L"b");
    if (!EvtClearLog(NULL, Name, NULL, 0))
    {
        ok(FALSE, "EvtClearLog failed: %lu\n", GetLastError());
        goto CloseSubscription;
    }
    WriteTo(Target, L"c");
    NEXT(Subscription, 4, ERROR_SUCCESS, "c");
    NEXT(Subscription, 4, ERROR_NO_MORE_ITEMS, "");
    if (!EvtClearLog(NULL, Name, NULL, 0))
    {
        ok(FALSE, "EvtClearLog failed: %lu\n", GetLastError());
        goto CloseSubscription;
    }
    WriteTo(Target, L"d");
    SIGNALED(Event);
    NEXT(Subscription, 4, ERROR_SUCCESS, "d");

CloseSubscription:
    ok(EvtClose(Subscription), "EvtClose failed\n");

Cleanup:
    if (Target)
        ok(DeregisterEventSource(Target), "DeregisterEventSource failed: %lu\n", GetLastError());
    Status = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Key);
    ok(Status == ERROR_SUCCESS, "RegDeleteKeyW returned %ld\n", Status);
}

START_TEST(Subscribe)
{
    HANDLE Event;
    EVT_HANDLE Subscription;

    pEvtCancel = (PVOID)GetProcAddress(GetModuleHandleW(L"wevtapi.dll"), "EvtCancel");
    _snwprintf(Source, ARRAYSIZE(Source) - 1, L"LntSubscribe%lu-%lu", GetCurrentProcessId(), GetTickCount());
    _snwprintf(Filter, ARRAYSIZE(Filter) - 1, L"*[System[Provider[@Name='%ls']]]", Source);
    Writer = RegisterEventSourceW(NULL, Source);
    ok(Writer != NULL, "RegisterEventSourceW failed: %lu\n", GetLastError());
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);

    TestParameters(Event);
    Subscription = EvtSubscribe(NULL, Event, Log, NULL, NULL, NULL, NULL, FUTURE);
    if (Subscription == NULL)
    {
        skip("Event subscriptions do not work\n");
    }
    else
    {
        EvtClose(Subscription);
        TestSignal(Event);
        TestFilter(Event);
        TestStart(Event);
        TestCancel(Event);
        TestCallback();
        TestCloseInCallback(Event);
        TestClear(Event);
    }
    CloseHandle(Event);
    DeregisterEventSource(Writer);
}
