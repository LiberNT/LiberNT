/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test binding options, object types, interface queries, protocol sequences and call attributes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#include <rpcdcep.h>
#include <rpcasync.h>

#define ENDPOINT L"LiberNTRpcMisc"

struct call_report
{
    RPC_STATUS TestCancel;
    RPC_STATUS ServerTestCancel;
    RPC_STATUS Attributes;
    RPC_STATUS BadVersion;
    ULONG ProtocolSequence;
    ULONG IsClientLocal;
    ULONG_PTR ClientPID;
    ULONG AuthenticationLevel;
    GUID InterfaceUuid;
};

static void __RPC_STUB ServerReport(PRPC_MESSAGE Message)
{
    struct call_report Report;
    RPC_CALL_ATTRIBUTES_V2_W Attributes;

    ZeroMemory(&Report, sizeof(Report));
    Report.TestCancel = RpcTestCancel();
    Report.ServerTestCancel = RpcServerTestCancel(NULL);
    ZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Version = 2;
    Attributes.Flags = RPC_QUERY_CLIENT_PID | RPC_QUERY_IS_CLIENT_LOCAL;
    Report.Attributes = RpcServerInqCallAttributesW(NULL, &Attributes);
    Report.ProtocolSequence = Attributes.ProtocolSequence;
    Report.IsClientLocal = Attributes.IsClientLocal;
    Report.ClientPID = (ULONG_PTR)Attributes.ClientPID;
    Report.AuthenticationLevel = Attributes.AuthenticationLevel;
    Report.InterfaceUuid = Attributes.InterfaceUuid;
    Attributes.Version = 99;
    Report.BadVersion = RpcServerInqCallAttributesW(NULL, &Attributes);

    Message->BufferLength = sizeof(Report);
    if (I_RpcGetBuffer(Message) == RPC_S_OK)
        memcpy(Message->Buffer, &Report, sizeof(Report));
}

static RPC_DISPATCH_FUNCTION ServerFunctions[] = { ServerReport };
static RPC_DISPATCH_TABLE ServerDispatchTable = { ARRAYSIZE(ServerFunctions), ServerFunctions, 0 };

#define INTERFACE_ID {{0x6e3c8b52, 0x1d7a, 0x4f90, {0xb2, 0x61, 0x7c, 0x0e, 0x4a, 0x93, 0x58, 0x1f}}, {1, 0}}
#define UNREGISTERED_ID {{0x6e3c8b53, 0x1d7a, 0x4f90, {0xb2, 0x61, 0x7c, 0x0e, 0x4a, 0x93, 0x58, 0x1f}}, {1, 0}}
#define NDR_SYNTAX {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}}

static int DefaultEpv;
static RPC_PROTSEQ_ENDPOINT IfEndpoints[] = { { (unsigned char *)"ncalrpc", (unsigned char *)"LiberNTRpcMiscIf" } };

static RPC_SERVER_INTERFACE ServerInterface =
{
    sizeof(RPC_SERVER_INTERFACE), INTERFACE_ID, NDR_SYNTAX, &ServerDispatchTable, 0, NULL, &DefaultEpv, NULL, 0
};

static RPC_SERVER_INTERFACE EndpointInterface =
{
    sizeof(RPC_SERVER_INTERFACE), UNREGISTERED_ID, NDR_SYNTAX, &ServerDispatchTable, ARRAYSIZE(IfEndpoints), IfEndpoints, NULL, NULL, 0
};

static RPC_SERVER_INTERFACE NoEndpointInterface =
{
    sizeof(RPC_SERVER_INTERFACE), UNREGISTERED_ID, NDR_SYNTAX, &ServerDispatchTable, 0, NULL, NULL, NULL, 0
};

static RPC_CLIENT_INTERFACE ClientInterface =
{
    sizeof(RPC_CLIENT_INTERFACE), INTERFACE_ID, NDR_SYNTAX, NULL, 0, NULL, 0, NULL, 0
};

static void
TestBindingOptions(void)
{
    RPC_BINDING_HANDLE Binding = NULL;
    unsigned int Timeout = 0xdead;
    ULONG_PTR Value = 0;
    RPC_WSTR Name = (RPC_WSTR)0xdeadbeef;
    RPC_STATUS Status;
    ULONG Level = 0xdead;

    ok(RpcBindingFromStringBindingW((RPC_WSTR)L"ncalrpc:[" ENDPOINT L"]", &Binding) == RPC_S_OK, "binding failed\n");
    ok(RpcMgmtInqComTimeout(Binding, &Timeout) == RPC_S_OK && Timeout == RPC_C_BINDING_DEFAULT_TIMEOUT, "default timeout %u\n", Timeout);
    ok(RpcMgmtSetComTimeout(Binding, 7) == RPC_S_OK, "setting the timeout failed\n");
    ok(RpcMgmtInqComTimeout(Binding, &Timeout) == RPC_S_OK && Timeout == 7, "timeout %u\n", Timeout);
    ok(RpcMgmtSetComTimeout(Binding, RPC_C_BINDING_INFINITE_TIMEOUT) == RPC_S_OK, "the infinite timeout failed\n");
    Status = RpcMgmtSetComTimeout(Binding, RPC_C_BINDING_INFINITE_TIMEOUT + 1);
    ok(Status == RPC_S_INVALID_TIMEOUT, "timeout 11: %ld\n", Status);
    ok(RpcMgmtInqComTimeout(Binding, &Timeout) == RPC_S_OK && Timeout == RPC_C_BINDING_INFINITE_TIMEOUT, "timeout after a bad value %u\n", Timeout);
    Status = RpcMgmtInqComTimeout(NULL, &Timeout);
    ok(Status == RPC_S_INVALID_BINDING, "NULL binding: %ld\n", Status);

    ok(RpcBindingSetOption(Binding, RPC_C_OPT_CALL_TIMEOUT, 1234) == RPC_S_OK, "RpcBindingSetOption failed\n");
    Status = RpcBindingInqOption(Binding, RPC_C_OPT_CALL_TIMEOUT, &Value);
    ok(Status == RPC_S_OK && Value == 1234, "call timeout: %ld, %Iu\n", Status, (UINT_PTR)Value);
    Status = RpcBindingInqOption(Binding, 0x7fff, &Value);
    ok(Status == RPC_S_INVALID_ARG, "unknown option: %ld\n", Status);
    Status = RpcBindingInqOption(NULL, RPC_C_OPT_CALL_TIMEOUT, &Value);
    ok(Status == RPC_S_INVALID_BINDING, "NULL binding: %ld\n", Status);

    Status = RpcNsBindingInqEntryNameW(Binding, 0, &Name);
    ok(Status == RPC_S_CANNOT_SUPPORT && Name == (RPC_WSTR)0xdeadbeef, "entry name: %ld, %p\n", Status, Name);
    Status = RpcNsBindingInqEntryNameW(Binding, 5, &Name);
    ok(Status == RPC_S_CANNOT_SUPPORT, "syntax 5: %ld\n", Status);

    Status = RpcMgmtInqDefaultProtectLevel(RPC_C_AUTHN_WINNT, &Level);
    ok(Status == RPC_S_OK && Level >= RPC_C_PROTECT_LEVEL_NONE && Level <= RPC_C_PROTECT_LEVEL_PKT_PRIVACY, "NTLM: %ld, %lu\n", Status, Level);
    trace("default NTLM protection level %lu\n", Level);
    Status = RpcMgmtInqDefaultProtectLevel(0x1234, &Level);
    ok(Status == RPC_S_OK, "unknown service: %ld\n", Status);

    RpcBindingFree(&Binding);
}

static LONG InqFnCalls;

static void __RPC_USER ObjectInqFn(UUID *Object, UUID *Type, RPC_STATUS *Status)
{
    InterlockedIncrement(&InqFnCalls);
    memset(Type, 0x77, sizeof(*Type));
    *Status = RPC_S_OK;
}

static void
TestObjectTypes(void)
{
    UUID Nil = { 0 }, Object = { 0x11223344, 0x5566, 0x7788, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    UUID Type = { 0x99aabbcc, 0xddee, 0xff00, { 8, 7, 6, 5, 4, 3, 2, 1 } }, Out;
    RPC_STATUS Status;
    BYTE Expected[sizeof(UUID)];

    memset(&Out, 0xcc, sizeof(Out));
    ok(RpcObjectInqType(&Nil, &Out) == RPC_S_OK && !memcmp(&Out, &Nil, sizeof(Out)), "the nil object has a type\n");
    Status = RpcObjectInqType(&Object, &Out);
    ok(Status == RPC_S_OBJECT_NOT_FOUND, "an unknown object: %ld\n", Status);
    ok(RpcObjectSetType(&Object, &Type) == RPC_S_OK, "RpcObjectSetType failed\n");
    ok(RpcObjectInqType(&Object, &Out) == RPC_S_OK && !memcmp(&Out, &Type, sizeof(Out)), "the registered type was not returned\n");
    ok(RpcObjectSetType(&Object, NULL) == RPC_S_OK, "clearing the type failed\n");

    ok(RpcObjectSetInqFn(ObjectInqFn) == RPC_S_OK, "RpcObjectSetInqFn failed\n");
    InqFnCalls = 0;
    Status = RpcObjectInqType(&Object, &Out);
    memset(Expected, 0x77, sizeof(Expected));
    ok(Status == RPC_S_OK && InqFnCalls == 1 && !memcmp(&Out, Expected, sizeof(Out)), "inquiry function: %ld, %ld calls\n", Status, InqFnCalls);
    ok(RpcObjectSetInqFn(NULL) == RPC_S_OK, "clearing the inquiry function failed\n");
    Status = RpcObjectInqType(&Object, &Out);
    ok(Status == RPC_S_OBJECT_NOT_FOUND && InqFnCalls == 1, "after clearing the function: %ld\n", Status);
}

static void
TestServer(void)
{
    RPC_POLICY Policy = { sizeof(Policy), 0, 0 };
    RPC_BINDING_HANDLE Binding = NULL;
    UUID MgrType = { 0x1, 0x2, 0x3, { 4, 5, 6, 7, 8, 9, 10, 11 } };
    RPC_MGR_EPV *Epv = NULL;
    RPC_IF_ID_VECTOR *Vector = NULL;
    RPC_STATUS Status;
    RPC_MESSAGE Message;
    struct call_report Report;

    Status = RpcServerInqIf(&ServerInterface, NULL, &Epv);
    ok(Status == RPC_S_UNKNOWN_IF, "an unregistered interface: %ld\n", Status);
    ok(RpcServerRegisterIf(&ServerInterface, NULL, NULL) == RPC_S_OK, "RpcServerRegisterIf failed\n");
    Status = RpcServerInqIf(&ServerInterface, NULL, &Epv);
    ok(Status == RPC_S_OK && Epv == (RPC_MGR_EPV *)&DefaultEpv, "registered interface: %ld, %p\n", Status, Epv);
    Status = RpcServerInqIf(&ServerInterface, &MgrType, &Epv);
    ok(Status == RPC_S_UNKNOWN_MGR_TYPE, "unknown manager type: %ld\n", Status);

    Status = RpcServerUseProtseqIfW((RPC_WSTR)L"ncalrpc", 10, &NoEndpointInterface, NULL);
    ok(Status == RPC_S_PROTSEQ_NOT_SUPPORTED, "an interface without endpoints: %ld\n", Status);
    Status = RpcServerUseProtseqIfW((RPC_WSTR)L"ncalrpc", 10, &EndpointInterface, NULL);
    ok(Status == RPC_S_OK, "the interface's ncalrpc endpoint: %ld\n", Status);
    Status = RpcServerUseProtseqIfExA((RPC_CSTR)"ncacn_np", 10, &EndpointInterface, NULL, &Policy);
    ok(Status == RPC_S_PROTSEQ_NOT_SUPPORTED, "a protocol sequence the interface lacks: %ld\n", Status);
    Status = RpcServerUseAllProtseqsIf(10, &EndpointInterface, NULL);
    ok(Status == RPC_S_NO_PROTSEQS, "all of the interface's endpoints, already in use: %ld\n", Status);
    Status = RpcServerUseProtseqExW((RPC_WSTR)L"ncalrpc", 10, NULL, &Policy);
    ok(Status == RPC_S_OK, "a dynamic ncalrpc endpoint: %ld\n", Status);

    ok(RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", 10, (RPC_WSTR)ENDPOINT, NULL) == RPC_S_OK, "RpcServerUseProtseqEpW failed\n");
    ok(RpcServerListen(1, 10, TRUE) == RPC_S_OK, "RpcServerListen failed\n");

    ok(RpcBindingFromStringBindingW((RPC_WSTR)L"ncalrpc:[" ENDPOINT L"]", &Binding) == RPC_S_OK, "binding failed\n");
    ZeroMemory(&Message, sizeof(Message));
    Message.Handle = Binding;
    Message.RpcInterfaceInformation = &ClientInterface;
    Message.ProcNum = 0;
    Message.BufferLength = 0;
    Status = I_RpcGetBuffer(&Message);
    if (Status == RPC_S_OK) Status = I_RpcSendReceive(&Message);
    ok(Status == RPC_S_OK && Message.BufferLength >= sizeof(Report), "the call failed: %ld, %u\n", Status, Message.BufferLength);
    if (Status == RPC_S_OK && Message.BufferLength >= sizeof(Report))
    {
        memcpy(&Report, Message.Buffer, sizeof(Report));
        ok(Report.TestCancel == RPC_S_CALL_IN_PROGRESS, "RpcTestCancel in a call: %ld\n", Report.TestCancel);
        ok(Report.ServerTestCancel == RPC_S_CALL_IN_PROGRESS, "RpcServerTestCancel in a call: %ld\n", Report.ServerTestCancel);
        ok(Report.Attributes == RPC_S_OK, "RpcServerInqCallAttributesW: %ld\n", Report.Attributes);
        ok(Report.BadVersion == RPC_S_INVALID_ARG, "version 99: %ld\n", Report.BadVersion);
        ok(Report.ProtocolSequence == 3, "protocol sequence %lu\n", Report.ProtocolSequence);
        ok(Report.IsClientLocal == rcclLocal, "client locality %lu\n", Report.IsClientLocal);
        ok(Report.ClientPID == GetCurrentProcessId(), "client PID %Iu\n", (UINT_PTR)Report.ClientPID);
        ok(Report.AuthenticationLevel == RPC_C_AUTHN_LEVEL_PKT_PRIVACY, "authentication level %lu\n", Report.AuthenticationLevel);
        ok(!memcmp(&Report.InterfaceUuid, &ClientInterface.InterfaceId.SyntaxGUID, sizeof(GUID)), "interface UUID\n");
        I_RpcFreeBuffer(&Message);
    }
    RpcBindingFree(&Binding);

    ok(RpcMgmtStopServerListening(NULL) == RPC_S_OK, "RpcMgmtStopServerListening failed\n");
    RpcMgmtWaitServerListen();
    ok(RpcServerUnregisterIf(&ServerInterface, NULL, TRUE) == RPC_S_OK, "RpcServerUnregisterIf failed\n");

    Status = RpcTestCancel();
    ok(Status == RPC_S_NO_CALL_ACTIVE, "RpcTestCancel outside a call: %ld\n", Status);
    Status = RpcServerTestCancel(NULL);
    ok(Status == RPC_S_NO_CALL_ACTIVE, "RpcServerTestCancel outside a call: %ld\n", Status);
    {
        RPC_CALL_ATTRIBUTES_V2_W Attributes = { 2 };
        Status = RpcServerInqCallAttributesW(NULL, &Attributes);
        ok(Status == RPC_S_NO_CALL_ACTIVE, "RpcServerInqCallAttributesW outside a call: %ld\n", Status);
    }
    RpcServerYield();
    ok(RpcIfIdVectorFree(&Vector) == RPC_S_OK && Vector == NULL, "freeing a NULL vector\n");
}

START_TEST(RpcMisc)
{
    TestBindingOptions();
    TestObjectTypes();
    TestServer();
}
