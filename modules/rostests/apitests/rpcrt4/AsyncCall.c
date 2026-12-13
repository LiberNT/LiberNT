/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for asynchronous calls that the server answers later
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <rpcndr.h>
#include <rpcasync.h>

#define GUARD_TIMEOUT 10000
#define SLOT(Index) NdrFcShort((Index) * sizeof(PVOID))
#define TEST_FAULT 0xE0004C4EUL

#ifdef _WIN64
#define PROC_EXTENSION 0x0a, 0x01, NdrFcShort(0), NdrFcShort(0), NdrFcShort(0), NdrFcShort(0)
#define PROC_EXTENSION_SIZE 10
#else
#define PROC_EXTENSION 0x08, 0x01, NdrFcShort(0), NdrFcShort(0), NdrFcShort(0)
#define PROC_EXTENSION_SIZE 8
#endif

typedef PVOID CALL_CONTEXT;

typedef struct _PROC_FORMATS
{
    short Pad;
    UCHAR Hold[20 + PROC_EXTENSION_SIZE + 18];
    UCHAR Open[20 + PROC_EXTENSION_SIZE + 12];
    UCHAR HoldContext[22 + PROC_EXTENSION_SIZE + 24];
    UCHAR Close[22 + PROC_EXTENSION_SIZE + 12];
    UCHAR End;
} PROC_FORMATS;

typedef struct _TYPE_FORMATS
{
    short Pad;
    UCHAR Format[27];
} TYPE_FORMATS;

static const PROC_FORMATS ProcFormats =
{
    0,
    {
        0x00, 0x48, NdrFcLong(0), NdrFcShort(0), SLOT(5),
        0x32, 0x00, SLOT(1),
        NdrFcShort(0x8), NdrFcShort(0x24), 0xc4, 0x03,
        PROC_EXTENSION,
        NdrFcShort(0x48), SLOT(2), 0x08, 0x00,
        NdrFcShort(0x2150), SLOT(3), 0x08, 0x00,
        NdrFcShort(0x70), SLOT(4), 0x08, 0x00
    },
    {
        0x00, 0x48, NdrFcLong(0), NdrFcShort(1), SLOT(3),
        0x32, 0x00, SLOT(0),
        NdrFcShort(0), NdrFcShort(0x40), 0x44, 0x02,
        PROC_EXTENSION,
        NdrFcShort(0x110), SLOT(1), NdrFcShort(6),
        NdrFcShort(0x70), SLOT(2), 0x08, 0x00
    },
    {
        0x00, 0x48, NdrFcLong(0), NdrFcShort(2), SLOT(5),
        0x30, 0x41, SLOT(1), 0x00, 0x00,
        NdrFcShort(0x2c), NdrFcShort(0x24), 0xc4, 0x04,
        PROC_EXTENSION,
        NdrFcShort(0x8), SLOT(1), NdrFcShort(10),
        NdrFcShort(0x48), SLOT(2), 0x08, 0x00,
        NdrFcShort(0x2150), SLOT(3), 0x08, 0x00,
        NdrFcShort(0x70), SLOT(4), 0x08, 0x00
    },
    {
        0x00, 0x48, NdrFcLong(0), NdrFcShort(3), SLOT(2),
        0x30, 0xe0, SLOT(0), 0x00, 0x00,
        NdrFcShort(0x38), NdrFcShort(0x40), 0x44, 0x02,
        PROC_EXTENSION,
        NdrFcShort(0x118), SLOT(0), NdrFcShort(22),
        NdrFcShort(0x70), SLOT(1), 0x08, 0x00
    },
    0
};

static const TYPE_FORMATS TypeFormats =
{
    0,
    {
        NdrFcShort(0),
        0x11, 0x00, NdrFcShort(2),
        0x30, 0xa0, 0x00, 0x00,
        0x30, 0x41, 0x00, 0x00,
        0x11, 0x08, 0x08, 0x5c,
        0x11, 0x00, NdrFcShort(2),
        0x30, 0xe0, 0x00, 0x00,
        0x00
    }
};

static const unsigned short ProcOffsets[] =
{
    FIELD_OFFSET(PROC_FORMATS, Hold) - FIELD_OFFSET(PROC_FORMATS, Hold),
    FIELD_OFFSET(PROC_FORMATS, Open) - FIELD_OFFSET(PROC_FORMATS, Hold),
    FIELD_OFFSET(PROC_FORMATS, HoldContext) - FIELD_OFFSET(PROC_FORMATS, Hold),
    FIELD_OFFSET(PROC_FORMATS, Close) - FIELD_OFFSET(PROC_FORMATS, Hold),
};

static struct
{
    HANDLE Entered;
    PRPC_ASYNC_STATE State;
    long Value;
    long *Result;
    BOOL AnswerAtOnce;
} Server;

static volatile LONG Rundowns;

static PVOID __RPC_USER TestAllocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

static void __RPC_USER TestFree(PVOID Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

static void __RPC_USER ContextRundown(CALL_CONTEXT Context)
{
    InterlockedIncrement(&Rundowns);
}

static void Enter(PRPC_ASYNC_STATE State, long Value, long *Result)
{
    long Reply = Value + 1;

    if (Server.AnswerAtOnce)
    {
        *Result = Value * 2;
        RpcAsyncCompleteCall(State, &Reply);
        return;
    }
    Server.State = State;
    Server.Value = Value;
    Server.Result = Result;
    SetEvent(Server.Entered);
}

static void __cdecl ServerHold(PRPC_ASYNC_STATE State, handle_t Binding, long Value, long *Result)
{
    Enter(State, Value, Result);
}

static long __cdecl ServerOpen(handle_t Binding, CALL_CONTEXT *Context)
{
    *Context = &Server;
    return 0;
}

static void __cdecl ServerHoldContext(PRPC_ASYNC_STATE State, CALL_CONTEXT Context, long Value, long *Result)
{
    Enter(State, Context == &Server ? Value : -1, Result);
}

static long __cdecl ServerClose(CALL_CONTEXT *Context)
{
    *Context = NULL;
    return 0;
}

static const NDR_RUNDOWN RundownRoutines[] = { ContextRundown };
static const MIDL_STUB_DESC ServerStubDesc;
static const MIDL_STUB_DESC ClientStubDesc;

static const SERVER_ROUTINE ServerRoutines[] =
{
    (PVOID)ServerHold,
    (PVOID)ServerOpen,
    (PVOID)ServerHoldContext,
    (PVOID)ServerClose,
};

static const MIDL_SERVER_INFO ServerInfo =
{
    &ServerStubDesc, ServerRoutines, ProcFormats.Hold, ProcOffsets
};

static RPC_DISPATCH_FUNCTION DispatchFunctions[] =
{
    NdrAsyncServerCall, NdrServerCall2, NdrAsyncServerCall, NdrServerCall2, NULL
};

static RPC_DISPATCH_TABLE DispatchTable = { 4, DispatchFunctions };

#define TEST_SYNTAX { { 0x2f0a7c51, 0x6c0e, 0x4f0b, { 0x9a, 0x44, 0x5d, 0x1f, 0x2c, 0x8e, 0x7b, 0x30 } }, { 1, 0 } }
#define NDR_SYNTAX { { 0x8a885d04, 0x1ceb, 0x11c9, { 0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60 } }, { 2, 0 } }

static const RPC_SERVER_INTERFACE ServerInterface =
{
    sizeof(RPC_SERVER_INTERFACE), TEST_SYNTAX, NDR_SYNTAX, &DispatchTable, 0, NULL, NULL, &ServerInfo, 0x04000000
};

static const RPC_CLIENT_INTERFACE ClientInterface =
{
    sizeof(RPC_CLIENT_INTERFACE), TEST_SYNTAX, NDR_SYNTAX, NULL, 0, NULL, 0, NULL, 0
};

static const MIDL_STUB_DESC ServerStubDesc =
{
    (PVOID)&ServerInterface, TestAllocate, TestFree, { NULL }, RundownRoutines, NULL, NULL, NULL,
    TypeFormats.Format, 1, 0x50002, NULL, 0x50200ca, NULL, NULL, NULL, 1
};

static const MIDL_STUB_DESC ClientStubDesc =
{
    (PVOID)&ClientInterface, TestAllocate, TestFree, { NULL }, NULL, NULL, NULL, NULL,
    TypeFormats.Format, 1, 0x50002, NULL, 0x50200ca, NULL, NULL, NULL, 1
};

static void Hold(PRPC_ASYNC_STATE State, handle_t Binding, long Value, long *Result)
{
#ifdef _WIN64
    NdrAsyncClientCall((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Hold, State, Binding, Value, Result);
#else
    PVOID Arguments[] = { State, Binding, (PVOID)Value, Result };

    NdrAsyncClientCall((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Hold, Arguments);
#endif
}

static void HoldContext(PRPC_ASYNC_STATE State, CALL_CONTEXT Context, long Value, long *Result)
{
#ifdef _WIN64
    NdrAsyncClientCall((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.HoldContext, State, Context, Value, Result);
#else
    PVOID Arguments[] = { State, Context, (PVOID)Value, Result };

    NdrAsyncClientCall((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.HoldContext, Arguments);
#endif
}

static long Open(handle_t Binding, CALL_CONTEXT *Context)
{
#ifdef _WIN64
    return (long)NdrClientCall2((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Open, Binding, Context).Simple;
#else
    PVOID Arguments[] = { Binding, Context };

    return (long)NdrClientCall2((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Open, Arguments).Simple;
#endif
}

static long Close(CALL_CONTEXT *Context)
{
#ifdef _WIN64
    return (long)NdrClientCall2((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Close, Context).Simple;
#else
    PVOID Arguments[] = { Context };

    return (long)NdrClientCall2((PMIDL_STUB_DESC)&ClientStubDesc, ProcFormats.Close, Arguments).Simple;
#endif
}

typedef struct _CLIENT_CALL
{
    RPC_ASYNC_STATE State;
    long Result;
    long Reply;
} CLIENT_CALL;

static BOOL StartCall(CLIENT_CALL *Call, handle_t Binding, CALL_CONTEXT Context, long Value)
{
    RPC_STATUS Status;

    Call->Result = Call->Reply = 0x5555;
    Status = RpcAsyncInitializeHandle(&Call->State, sizeof(Call->State));
    ok(Status == RPC_S_OK, "RpcAsyncInitializeHandle returned %lu\n", Status);
    Call->State.NotificationType = RpcNotificationTypeEvent;
    Call->State.u.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Call->State.u.hEvent != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    Status = RPC_S_OK;
    RpcTryExcept
    {
        if (Context)
            HoldContext(&Call->State, Context, Value, &Call->Result);
        else
            Hold(&Call->State, Binding, Value, &Call->Result);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = RpcExceptionCode();
    }
    RpcEndExcept;
    ok(Status == RPC_S_OK, "The call raised 0x%lx\n", Status);
    if (Status != RPC_S_OK)
        CloseHandle(Call->State.u.hEvent);
    return Status == RPC_S_OK;
}

static PRPC_ASYNC_STATE WaitForServer(PCSTR Name, long Value)
{
    DWORD Wait;

    Wait = WaitForSingleObject(Server.Entered, GUARD_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "%s: the server was not called, wait %lu\n", Name, Wait);
    if (Wait != WAIT_OBJECT_0)
        return NULL;
    ok(Server.Value == Value, "%s: the server got %ld\n", Name, Server.Value);
    return Server.State;
}

static void CheckPending(PCSTR Name, CLIENT_CALL *Call)
{
    RPC_STATUS Status;
    DWORD Wait;

    Status = RpcAsyncGetCallStatus(&Call->State);
    ok(Status == RPC_S_ASYNC_CALL_PENDING, "%s: the call status is %lu\n", Name, Status);
    Wait = WaitForSingleObject(Call->State.u.hEvent, 0);
    ok(Wait == WAIT_TIMEOUT, "%s: the call was reported as finished, wait %lu\n", Name, Wait);
}

static void FinishCall(PCSTR Name, CLIENT_CALL *Call, RPC_STATUS Expected, long Value)
{
    RPC_STATUS Status;
    DWORD Wait;

    Wait = WaitForSingleObject(Call->State.u.hEvent, GUARD_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "%s: the call was not reported as finished, wait %lu\n", Name, Wait);
    if (Wait != WAIT_OBJECT_0)
        return;
    ok(Call->State.Event == RpcCallComplete, "%s: event %d\n", Name, Call->State.Event);
    Status = RpcAsyncGetCallStatus(&Call->State);
    ok(Status == Expected, "%s: the call status is %lu, expected %lu\n", Name, Status, Expected);
    Status = RpcAsyncCompleteCall(&Call->State, &Call->Reply);
    ok(Status == Expected, "%s: completing returned %lu, expected %lu\n", Name, Status, Expected);
    if (Expected == RPC_S_OK)
    {
        ok(Call->Reply == Value + 1, "%s: the reply is %ld\n", Name, Call->Reply);
        ok(Call->Result == Value * 2, "%s: the result is %ld\n", Name, Call->Result);
    }
    CloseHandle(Call->State.u.hEvent);
}

static RPC_STATUS Answer(PRPC_ASYNC_STATE State, long *Result, long Value)
{
    long Reply = Value + 1;

    *Result = Value * 2;
    return RpcAsyncCompleteCall(State, &Reply);
}

static void TestLaterAnswer(handle_t Binding)
{
    PRPC_ASYNC_STATE First, Second;
    CLIENT_CALL Call, Other;
    long *FirstResult;
    RPC_STATUS Status;

    if (!StartCall(&Call, Binding, NULL, 10))
        return;
    First = WaitForServer("later", 10);
    if (!First)
        return;
    FirstResult = Server.Result;
    CheckPending("later", &Call);
    Status = RpcAsyncCompleteCall(&Call.State, &Call.Reply);
    ok(Status == RPC_S_ASYNC_CALL_PENDING, "Completing a pending call returned %lu\n", Status);
    ok(RpcAsyncGetCallHandle(First) != NULL, "The server call has no handle\n");
    Status = RpcServerTestCancel(RpcAsyncGetCallHandle(First));
    ok(Status == RPC_S_CALL_IN_PROGRESS, "RpcServerTestCancel returned %lu\n", Status);

    if (StartCall(&Other, Binding, NULL, 20))
    {
        Second = WaitForServer("second", 20);
        ok(Second != First, "Both calls have the same state\n");
        if (Second)
        {
            Status = Answer(Second, Server.Result, 20);
            ok(Status == RPC_S_OK, "The second answer returned %lu\n", Status);
            FinishCall("second", &Other, RPC_S_OK, 20);
        }
    }
    CheckPending("later, second answered", &Call);
    Status = Answer(First, FirstResult, 10);
    ok(Status == RPC_S_OK, "The first answer returned %lu\n", Status);
    FinishCall("later", &Call, RPC_S_OK, 10);
}

static void TestAnswerAtOnce(handle_t Binding)
{
    CLIENT_CALL Call;

    Server.AnswerAtOnce = TRUE;
    if (StartCall(&Call, Binding, NULL, 30))
        FinishCall("at once", &Call, RPC_S_OK, 30);
    Server.AnswerAtOnce = FALSE;
}

static void TestAbort(handle_t Binding)
{
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call;
    RPC_STATUS Status;

    if (!StartCall(&Call, Binding, NULL, 40))
        return;
    State = WaitForServer("abort", 40);
    if (!State)
        return;
    CheckPending("abort", &Call);
    Status = RpcAsyncAbortCall(State, TEST_FAULT);
    ok(Status == RPC_S_OK, "RpcAsyncAbortCall returned %lu\n", Status);
    FinishCall("abort", &Call, TEST_FAULT, 0);
}

static void TestCancel(handle_t Binding)
{
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call;
    RPC_STATUS Status;

    if (!StartCall(&Call, Binding, NULL, 50))
        return;
    State = WaitForServer("cancel", 50);
    if (!State)
        return;
    CheckPending("cancel", &Call);
    Status = RpcAsyncCancelCall(&Call.State, TRUE);
    ok(Status == RPC_S_OK, "RpcAsyncCancelCall returned %lu\n", Status);
    FinishCall("cancel", &Call, RPC_S_CALL_CANCELLED, 0);
    Status = Answer(State, Server.Result, 50);
    ok(Status == RPC_S_OK, "The answer to a cancelled call returned %lu\n", Status);

    if (!StartCall(&Call, Binding, NULL, 60))
        return;
    State = WaitForServer("cancel request", 60);
    if (!State)
        return;
    Status = RpcAsyncCancelCall(&Call.State, FALSE);
    ok(Status == RPC_S_OK, "RpcAsyncCancelCall returned %lu\n", Status);
    CheckPending("cancel request", &Call);
    Status = Answer(State, Server.Result, 60);
    ok(Status == RPC_S_OK, "The answer returned %lu\n", Status);
    FinishCall("cancel request", &Call, RPC_S_OK, 60);
}

static void TestSharedContext(handle_t Binding, CALL_CONTEXT Context)
{
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call, Other;
    RPC_STATUS Status;
    DWORD Wait;

    if (!StartCall(&Call, Binding, Context, 80))
        return;
    State = WaitForServer("first user", 80);
    if (!State || !StartCall(&Other, Binding, Context, 90))
        return;
    Wait = WaitForSingleObject(Server.Entered, 0);
    ok(Wait == WAIT_TIMEOUT, "Two calls use the context at once, wait %lu\n", Wait);
    CheckPending("first user", &Call);
    CheckPending("second user", &Other);
    Status = Answer(State, Server.Result, 80);
    ok(Status == RPC_S_OK, "The first answer returned %lu\n", Status);
    FinishCall("first user", &Call, RPC_S_OK, 80);
    State = WaitForServer("second user", 90);
    if (!State)
        return;
    Status = Answer(State, Server.Result, 90);
    ok(Status == RPC_S_OK, "The second answer returned %lu\n", Status);
    FinishCall("second user", &Other, RPC_S_OK, 90);
}

static void TestCancelledContext(handle_t Binding, CALL_CONTEXT Context)
{
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call;
    RPC_STATUS Status;

    if (!StartCall(&Call, Binding, Context, 100))
        return;
    State = WaitForServer("cancelled user", 100);
    if (!State)
        return;
    Status = RpcAsyncCancelCall(&Call.State, TRUE);
    ok(Status == RPC_S_OK, "RpcAsyncCancelCall returned %lu\n", Status);
    FinishCall("cancelled user", &Call, RPC_S_CALL_CANCELLED, 0);
    ok(Rundowns == 0, "The context was run down with its call, %ld times\n", Rundowns);
    Answer(State, Server.Result, 100);

    if (!StartCall(&Call, Binding, Context, 110))
        return;
    State = WaitForServer("user after a cancelled one", 110);
    if (!State)
        return;
    Status = Answer(State, Server.Result, 110);
    ok(Status == RPC_S_OK, "The answer returned %lu\n", Status);
    FinishCall("user after a cancelled one", &Call, RPC_S_OK, 110);
}

static void TestWrongSide(handle_t Binding)
{
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call;
    RPC_STATUS Status;
    DWORD Wait;

    if (!StartCall(&Call, Binding, NULL, 120))
        return;
    State = WaitForServer("wrong side", 120);
    if (!State)
        return;
    Status = RpcAsyncGetCallStatus(State);
    ok(Status == RPC_S_OK, "The status on the server is %lu\n", Status);
    Status = RpcAsyncCancelCall(State, TRUE);
    ok(Status == RPC_S_OK, "Cancelling on the server returned %lu\n", Status);
    Status = RpcAsyncAbortCall(&Call.State, TEST_FAULT);
    ok(Status == RPC_S_INVALID_ASYNC_CALL, "Aborting on the client returned %lu\n", Status);
    CheckPending("wrong side", &Call);
    Status = Answer(State, Server.Result, 120);
    ok(Status == RPC_S_OK, "The answer returned %lu\n", Status);
    Wait = WaitForSingleObject(Call.State.u.hEvent, GUARD_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "The call was not reported as finished, wait %lu\n", Wait);
    Status = RpcAsyncCancelCall(&Call.State, TRUE);
    ok(Status == RPC_S_OK, "Cancelling an answered call returned %lu\n", Status);
    FinishCall("cancelled after the answer", &Call, RPC_S_OK, 120);
}

static void TestContext(handle_t Binding)
{
    CALL_CONTEXT Context = NULL;
    PRPC_ASYNC_STATE State;
    CLIENT_CALL Call;
    RPC_STATUS Status;
    long Reply, i;

    InterlockedExchange(&Rundowns, 0);
    Reply = Open(Binding, &Context);
    ok(Reply == 0, "Open returned %ld\n", Reply);
    ok(Context != NULL, "No context\n");
    if (!Context)
        return;
    for (i = 70; i < 73; i++)
    {
        if (!StartCall(&Call, Binding, Context, i))
            break;
        State = WaitForServer("context", i);
        if (!State)
            break;
        CheckPending("context", &Call);
        Status = Answer(State, Server.Result, i);
        ok(Status == RPC_S_OK, "The answer returned %lu\n", Status);
        FinishCall("context", &Call, RPC_S_OK, i);
    }
    TestSharedContext(Binding, Context);
    TestCancelledContext(Binding, Context);
    ok(Rundowns == 0, "The context was run down %ld times\n", Rundowns);
    RpcTryExcept
    {
        Reply = Close(&Context);
        ok(Reply == 0, "Close returned %ld\n", Reply);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(0, "Close raised 0x%lx\n", RpcExceptionCode());
    }
    RpcEndExcept;
    ok(Context == NULL, "The context is still %p\n", Context);
}

static void TestFreedBinding(RPC_BINDING_HANDLE *Binding)
{
    PRPC_ASYNC_STATE State = NULL;
    CLIENT_CALL Call;
    RPC_STATUS Status;

    if (StartCall(&Call, *Binding, NULL, 130))
        State = WaitForServer("freed binding", 130);
    if (State)
    {
        Status = RpcAsyncCancelCall(&Call.State, TRUE);
        ok(Status == RPC_S_OK, "RpcAsyncCancelCall returned %lu\n", Status);
        FinishCall("freed binding", &Call, RPC_S_CALL_CANCELLED, 0);
    }
    Status = RpcBindingFree(Binding);
    ok(Status == RPC_S_OK, "RpcBindingFree returned %lu\n", Status);
    if (State)
    {
        Status = Answer(State, Server.Result, 130);
        ok(Status == RPC_S_OK, "The answer to a client that has gone returned %lu\n", Status);
    }
}

static void TestProtocol(PCWSTR Protseq, PCWSTR Address, PCWSTR Endpoint)
{
    RPC_WSTR StringBinding = NULL;
    RPC_BINDING_HANDLE Binding = NULL;
    RPC_STATUS Status;

    Status = RpcStringBindingComposeW(NULL, (RPC_WSTR)Protseq, (RPC_WSTR)Address, (RPC_WSTR)Endpoint, NULL,
                                      &StringBinding);
    ok(Status == RPC_S_OK, "RpcStringBindingComposeW returned %lu\n", Status);
    Status = RpcBindingFromStringBindingW(StringBinding, &Binding);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %lu\n", Status);
    RpcStringFreeW(&StringBinding);
    if (Status != RPC_S_OK)
        return;
    TestAnswerAtOnce(Binding);
    TestLaterAnswer(Binding);
    TestAbort(Binding);
    TestCancel(Binding);
    TestContext(Binding);
    TestAnswerAtOnce(Binding);
    TestWrongSide(Binding);
    TestFreedBinding(&Binding);
}

START_TEST(AsyncCall)
{
    static const struct
    {
        PCWSTR Protseq;
        PCWSTR Address;
        PCWSTR Endpoint;
    } Protocols[] =
    {
        { L"ncalrpc", NULL, L"LiberNTAsyncCall" },
        { L"ncacn_np", NULL, L"\\pipe\\LiberNTAsyncCall" },
        { L"ncacn_ip_tcp", L"127.0.0.1", L"53152" },
    };
    RPC_STATUS Status;
    UINT i;

    Server.Entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Server.Entered != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Protocols); i++)
    {
        Status = RpcServerUseProtseqEpW((RPC_WSTR)Protocols[i].Protseq, RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                        (RPC_WSTR)Protocols[i].Endpoint, NULL);
        ok(Status == RPC_S_OK, "%ls: %lu\n", Protocols[i].Protseq, Status);
    }
    Status = RpcServerRegisterIfEx((RPC_IF_HANDLE)&ServerInterface, NULL, NULL, RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
                                   RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    ok(Status == RPC_S_OK, "RpcServerRegisterIfEx returned %lu\n", Status);
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok(Status == RPC_S_OK, "RpcServerListen returned %lu\n", Status);

    for (i = 0; i < ARRAYSIZE(Protocols); i++)
        TestProtocol(Protocols[i].Protseq, Protocols[i].Address, Protocols[i].Endpoint);

    Status = RpcMgmtStopServerListening(NULL);
    ok(Status == RPC_S_OK, "RpcMgmtStopServerListening returned %lu\n", Status);
    Status = RpcMgmtWaitServerListen();
    ok(Status == RPC_S_OK, "RpcMgmtWaitServerListen returned %lu\n", Status);
    CloseHandle(Server.Entered);
}
