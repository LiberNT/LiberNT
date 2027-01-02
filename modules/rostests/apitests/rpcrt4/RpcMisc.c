/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test binding options, object types, interface queries, interface versions,
 *              protocol sequences and call attributes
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
    ok(Status == RPC_S_OK && Value == 1234, "call timeout: %ld, %Iu\n", Status, (size_t)Value);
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
        ok(Report.ClientPID == GetCurrentProcessId(), "client PID %Iu\n", (size_t)Report.ClientPID);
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

#define MAX_SERVERS 2
#define REFUSED 0

#define TEST_INTERFACE_ID {{0x3d5b1c07, 0x92e4, 0x4a6e, {0xb1, 0x58, 0x6e, 0x20, 0xc4, 0x9d, 0x7f, 0x35}}, {1, 0}}

static void Answer(PRPC_MESSAGE Message, DWORD Server)
{
    Message->BufferLength = sizeof(DWORD);
    if (I_RpcGetBuffer(Message) == RPC_S_OK)
        *(DWORD *)Message->Buffer = Server;
}

static void __RPC_STUB FirstServer(PRPC_MESSAGE Message)
{
    Answer(Message, 1);
}

static void __RPC_STUB SecondServer(PRPC_MESSAGE Message)
{
    Answer(Message, 2);
}

static RPC_DISPATCH_FUNCTION Functions[MAX_SERVERS] = { FirstServer, SecondServer };
static RPC_DISPATCH_TABLE DispatchTables[MAX_SERVERS] = { { 1, &Functions[0], 0 }, { 1, &Functions[1], 0 } };

typedef struct
{
    RPC_SERVER_INTERFACE Servers[MAX_SERVERS];
    RPC_CLIENT_INTERFACE Client;
} TEST_INTERFACES;

static const struct
{
    ULONG Count;
    RPC_VERSION Servers[MAX_SERVERS];
    RPC_VERSION Client;
    DWORD Expected;
} VersionTests[] =
{
    { 1, { { 1, 0 } }, { 1, 0 }, 1 },
    { 1, { { 1, 1 } }, { 1, 0 }, 1 },
    { 1, { { 1, 5 } }, { 1, 2 }, 1 },
    { 1, { { 1, 0 } }, { 1, 1 }, REFUSED },
    { 1, { { 2, 0 } }, { 1, 0 }, REFUSED },
    { 1, { { 1, 0 } }, { 2, 0 }, REFUSED },
    { 2, { { 1, 1 }, { 1, 3 } }, { 1, 0 }, 1 },
    { 2, { { 1, 1 }, { 1, 3 } }, { 1, 2 }, 2 },
    { 2, { { 1, 1 }, { 1, 3 } }, { 1, 3 }, 2 },
    { 2, { { 1, 1 }, { 1, 3 } }, { 1, 4 }, REFUSED },
    { 2, { { 1, 3 }, { 1, 1 } }, { 1, 0 }, 1 },
    { 2, { { 1, 3 }, { 1, 1 } }, { 1, 1 }, 1 },
    { 2, { { 2, 0 }, { 1, 1 } }, { 1, 0 }, 2 },
};

static TEST_INTERFACES *CreateInterfaces(void)
{
    static const RPC_SERVER_INTERFACE Server = { sizeof(Server), TEST_INTERFACE_ID, NDR_SYNTAX };
    static const RPC_CLIENT_INTERFACE Client = { sizeof(Client), TEST_INTERFACE_ID, NDR_SYNTAX };
    static ULONG Number;
    TEST_INTERFACES *Interfaces = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Interfaces));
    ULONG i;

    ok(Interfaces != NULL, "No memory for the interfaces\n");
    if (!Interfaces)
        return NULL;
    Number++;
    for (i = 0; i < MAX_SERVERS; i++)
    {
        Interfaces->Servers[i] = Server;
        Interfaces->Servers[i].InterfaceId.SyntaxGUID.Data1 += Number;
        Interfaces->Servers[i].DispatchTable = &DispatchTables[i];
    }
    Interfaces->Client = Client;
    Interfaces->Client.InterfaceId.SyntaxGUID.Data1 += Number;
    return Interfaces;
}

static BOOL Register(RPC_SERVER_INTERFACE *Server, USHORT Minor, UUID *Type)
{
    RPC_STATUS Status;

    Server->InterfaceId.SyntaxVersion.MinorVersion = Minor;
    Status = RpcServerRegisterIfEx(Server, Type, NULL, RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
                                   RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    ok_long(Status, RPC_S_OK);
    return Status == RPC_S_OK;
}

static void Unregister(RPC_SERVER_INTERFACE *Server, UUID *Type)
{
    ok_long(RpcServerUnregisterIf(Server, Type, TRUE), RPC_S_OK);
}

static RPC_BINDING_HANDLE Bind(PCWSTR Protseq, PCWSTR Endpoint)
{
    RPC_BINDING_HANDLE Binding = NULL;
    RPC_WSTR StringBinding;
    RPC_STATUS Status;

    Status = RpcStringBindingComposeW(NULL, (RPC_WSTR)Protseq, NULL, (RPC_WSTR)Endpoint, NULL, &StringBinding);
    ok_long(Status, RPC_S_OK);
    if (Status != RPC_S_OK)
        return NULL;
    Status = RpcBindingFromStringBindingW(StringBinding, &Binding);
    ok_long(Status, RPC_S_OK);
    RpcStringFreeW(&StringBinding);
    return Status == RPC_S_OK ? Binding : NULL;
}

static RPC_STATUS Call(RPC_BINDING_HANDLE Binding, RPC_CLIENT_INTERFACE *Client, DWORD *Server)
{
    RPC_MESSAGE Message = { 0 };
    RPC_STATUS Status;

    *Server = REFUSED;
    Message.Handle = Binding;
    Message.DataRepresentation = NDR_LOCAL_DATA_REPRESENTATION;
    Message.RpcInterfaceInformation = Client;
    Message.BufferLength = sizeof(DWORD);
    Status = I_RpcGetBuffer(&Message);
    if (Status != RPC_S_OK)
        return Status;
    *(DWORD *)Message.Buffer = 0;
    Status = I_RpcSendReceive(&Message);
    if (Status != RPC_S_OK)
        return Status;
    ok_long(Message.BufferLength, sizeof(DWORD));
    if (Message.BufferLength == sizeof(DWORD))
        *Server = *(DWORD *)Message.Buffer;
    I_RpcFreeBuffer(&Message);
    return RPC_S_OK;
}

static void TestVersions(PCWSTR Protseq, PCWSTR Endpoint)
{
    TEST_INTERFACES *Interfaces;
    RPC_BINDING_HANDLE Binding;
    ULONG i, Registered;
    RPC_STATUS Status;
    DWORD Server;

    for (i = 0; i < ARRAYSIZE(VersionTests); i++)
    {
        winetest_push_context("%ls test %lu", Protseq, i);
        Interfaces = CreateInterfaces();
        if (!Interfaces)
        {
            winetest_pop_context();
            continue;
        }
        for (Registered = 0; Registered < VersionTests[i].Count; Registered++)
        {
            RPC_SERVER_INTERFACE *Interface = &Interfaces->Servers[Registered];

            Interface->InterfaceId.SyntaxVersion = VersionTests[i].Servers[Registered];
            if (!Register(Interface, VersionTests[i].Servers[Registered].MinorVersion, NULL))
                break;
        }
        Interfaces->Client.InterfaceId.SyntaxVersion = VersionTests[i].Client;
        if (Registered == VersionTests[i].Count && (Binding = Bind(Protseq, Endpoint)))
        {
            Status = Call(Binding, &Interfaces->Client, &Server);
            ok_long(Status, VersionTests[i].Expected == REFUSED ? RPC_S_UNKNOWN_IF : RPC_S_OK);
            ok_long(Server, VersionTests[i].Expected);
            ok_long(RpcBindingFree(&Binding), RPC_S_OK);
        }
        while (Registered)
            Unregister(&Interfaces->Servers[--Registered], NULL);
        winetest_pop_context();
    }
}

static void TestUnregister(PCWSTR Protseq, PCWSTR Endpoint, USHORT KeptMinor)
{
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    RPC_SERVER_INTERFACE Other;
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    DWORD Server;

    if (!Interfaces || !Register(&Interfaces->Servers[0], 1, NULL))
        return;
    if (!Register(&Interfaces->Servers[1], KeptMinor, NULL))
    {
        Unregister(&Interfaces->Servers[0], NULL);
        return;
    }

    Other = Interfaces->Servers[0];
    Other.InterfaceId.SyntaxVersion.MinorVersion = 2;
    ok_long(RpcServerUnregisterIf(&Other, NULL, TRUE), RPC_S_UNKNOWN_IF);

    Binding = Bind(Protseq, Endpoint);
    if (Binding)
    {
        Status = Call(Binding, &Interfaces->Client, &Server);
        ok_long(Status, RPC_S_OK);
        ok_long(Server, 1);
    }
    Unregister(&Interfaces->Servers[0], NULL);
    if (Binding)
    {
        Status = Call(Binding, &Interfaces->Client, &Server);
        ok_long(Status, RPC_S_UNKNOWN_IF);
        ok_long(Server, REFUSED);
        ok_long(RpcBindingFree(&Binding), RPC_S_OK);
    }
    Unregister(&Interfaces->Servers[1], NULL);
}

static void TestRegisterAgain(PCWSTR Protseq, PCWSTR Endpoint, BOOL UnregisterBoth, BOOL FirstTyped)
{
    static UUID Type = { 0xb5d1e27a, 0x0f46, 0x4c93, { 0x9a, 0x3b, 0xc8, 0x15, 0x6d, 0x70, 0x2e, 0xf4 } };
    UUID *FirstType = FirstTyped ? &Type : NULL;
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    BOOL Registered[MAX_SERVERS];
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    USHORT Minor;
    DWORD Server;

    if (!Interfaces)
        return;
    Registered[0] = Register(&Interfaces->Servers[0], 1, FirstType);
    Registered[1] = Register(&Interfaces->Servers[1], 3, NULL);
    if (Registered[0] && Registered[1])
    {
        Unregister(&Interfaces->Servers[0], FirstType);
        if (UnregisterBoth)
        {
            Unregister(&Interfaces->Servers[1], NULL);
            Registered[1] = Register(&Interfaces->Servers[1], 3, NULL);
        }
        Registered[0] = Register(&Interfaces->Servers[0], 1, NULL);
        FirstType = NULL;
        for (Minor = 0; Minor <= 3; Minor++)
        {
            winetest_push_context("%ls both %d typed %d client 1.%u", Protseq, UnregisterBoth, FirstTyped, Minor);
            Interfaces->Client.InterfaceId.SyntaxVersion.MinorVersion = Minor;
            Binding = Bind(Protseq, Endpoint);
            if (Binding)
            {
                Status = Call(Binding, &Interfaces->Client, &Server);
                ok_long(Status, RPC_S_OK);
                ok_long(Server, Minor <= 1 ? 1 : 2);
                ok_long(RpcBindingFree(&Binding), RPC_S_OK);
            }
            winetest_pop_context();
        }
    }
    if (Registered[1])
        Unregister(&Interfaces->Servers[1], NULL);
    if (Registered[0])
        Unregister(&Interfaces->Servers[0], FirstType);
}

static void TestManagerType(PCWSTR Protseq, PCWSTR Endpoint, BOOL FirstTyped, USHORT SecondMinor)
{
    static UUID Object = { 0x21a7c3f0, 0x58d4, 0x4b0e, { 0x8c, 0x11, 0x3e, 0x90, 0x6b, 0x52, 0xd7, 0x04 } };
    static UUID Type = { 0x6e02f9b5, 0x1c3a, 0x47d8, { 0xa5, 0x6f, 0x70, 0x2d, 0x84, 0xe1, 0x39, 0xcb } };
    UUID *FirstType = FirstTyped ? &Type : NULL, *SecondType = FirstTyped ? NULL : &Type;
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    BOOL UseObject;
    DWORD Server;

    if (!Interfaces)
        return;
    Status = RpcObjectSetType(&Object, &Type);
    ok_long(Status, RPC_S_OK);
    if (Status != RPC_S_OK)
        return;
    if (Register(&Interfaces->Servers[0], 1, FirstType))
    {
        if (Register(&Interfaces->Servers[1], SecondMinor, SecondType))
        {
            for (UseObject = FALSE; UseObject <= TRUE; UseObject++)
            {
                winetest_push_context("%ls first typed %d second 1.%u object %d", Protseq, FirstTyped, SecondMinor, UseObject);
                Binding = Bind(Protseq, Endpoint);
                Status = Binding && UseObject ? RpcBindingSetObject(Binding, &Object) : RPC_S_OK;
                ok_long(Status, RPC_S_OK);
                if (Binding && Status == RPC_S_OK)
                {
                    Status = Call(Binding, &Interfaces->Client, &Server);
                    if (UseObject == FirstTyped)
                        ok_long(Status, RPC_S_OK);
                    else
                        ok(Status == RPC_S_UNSUPPORTED_TYPE || Status == RPC_S_UNKNOWN_IF,
                           "The call returned %ld\n", Status);
                    ok_long(Server, UseObject == FirstTyped ? 1 : REFUSED);
                }
                if (Binding)
                    ok_long(RpcBindingFree(&Binding), RPC_S_OK);
                winetest_pop_context();
            }
            Unregister(&Interfaces->Servers[1], SecondType);
        }
        Unregister(&Interfaces->Servers[0], FirstType);
    }
    ok_long(RpcObjectSetType(&Object, NULL), RPC_S_OK);
}

static void TestTransferSyntax(PCWSTR Protseq, PCWSTR Endpoint, USHORT ServerMinor, USHORT ClientMinor, BOOL Accepted)
{
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    DWORD Server;

    if (!Interfaces)
        return;
    Interfaces->Servers[0].TransferSyntax.SyntaxVersion.MinorVersion = ServerMinor;
    Interfaces->Client.TransferSyntax.SyntaxVersion.MinorVersion = ClientMinor;
    if (!Register(&Interfaces->Servers[0], 0, NULL))
        return;
    Binding = Bind(Protseq, Endpoint);
    if (Binding)
    {
        Status = Call(Binding, &Interfaces->Client, &Server);
        if (Accepted)
            ok_long(Status, RPC_S_OK);
        else
            ok(Status == RPC_S_UNSUPPORTED_TRANS_SYN || Status == RPC_S_SERVER_UNAVAILABLE,
               "%ls transfer syntax 2.%u for 2.%u: %ld\n", Protseq, ServerMinor, ClientMinor, Status);
        ok_long(Server, Accepted ? 1 : REFUSED);
        ok_long(RpcBindingFree(&Binding), RPC_S_OK);
    }
    Unregister(&Interfaces->Servers[0], NULL);
}

static void TestOtherTransferSyntax(PCWSTR Protseq, PCWSTR Endpoint)
{
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    DWORD Server;

    if (!Interfaces)
        return;
    Interfaces->Servers[0].TransferSyntax.SyntaxVersion.MajorVersion++;
    if (!Register(&Interfaces->Servers[0], 1, NULL))
        return;
    if (Register(&Interfaces->Servers[1], 3, NULL))
    {
        Binding = Bind(Protseq, Endpoint);
        if (Binding)
        {
            Status = Call(Binding, &Interfaces->Client, &Server);
            ok_long(Status, RPC_S_OK);
            ok_long(Server, 2);
            ok_long(RpcBindingFree(&Binding), RPC_S_OK);
        }
        Unregister(&Interfaces->Servers[1], NULL);
    }
    Unregister(&Interfaces->Servers[0], NULL);
}

static void TestGroup(PCWSTR EndpointName)
{
    TEST_INTERFACES *Interfaces = CreateInterfaces();
    RPC_INTERFACE_TEMPLATEW Interface = { 0 };
    RPC_ENDPOINT_TEMPLATEW Endpoint = { 0 };
    RPC_INTERFACE_GROUP Group = NULL;
    RPC_BINDING_HANDLE Binding;
    RPC_STATUS Status;
    DWORD Server;

    if (!Interfaces)
        return;
    Interfaces->Servers[0].InterfaceId.SyntaxVersion.MinorVersion = 1;
    Interface.IfSpec = &Interfaces->Servers[0];
    Interface.MaxCalls = RPC_C_LISTEN_MAX_CALLS_DEFAULT;
    Interface.MaxRpcSize = (unsigned int)-1;
    Interface.Flags = RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH;
    Endpoint.ProtSeq = (RPC_WSTR)L"ncalrpc";
    Endpoint.Endpoint = (RPC_WSTR)EndpointName;
    Endpoint.Backlog = RPC_C_PROTSEQ_MAX_REQS_DEFAULT;
    Status = RpcServerInterfaceGroupCreateW(&Interface, 1, &Endpoint, 1, INFINITE, NULL, NULL, &Group);
    ok_long(Status, RPC_S_OK);
    if (Status != RPC_S_OK)
        return;
    Status = RpcServerInterfaceGroupActivate(Group);
    ok_long(Status, RPC_S_OK);
    if (Status == RPC_S_OK && (Binding = Bind(L"ncalrpc", EndpointName)))
    {
        Status = Call(Binding, &Interfaces->Client, &Server);
        ok_long(Status, RPC_S_OK);
        ok_long(Server, 1);
        ok_long(RpcServerInterfaceGroupDeactivate(Group, FALSE), RPC_S_SERVER_TOO_BUSY);
        ok_long(RpcBindingFree(&Binding), RPC_S_OK);
    }
    ok_long(RpcServerInterfaceGroupClose(Group), RPC_S_OK);
}

START_TEST(InterfaceVersion)
{
    static const PCWSTR Protseqs[] = { L"ncalrpc", L"ncacn_np" };
    WCHAR Endpoints[ARRAYSIZE(Protseqs)][64], GroupEndpoint[64];
    BOOL Opened[ARRAYSIZE(Protseqs)];
    RPC_STATUS Status;
    ULONG i;

    swprintf(GroupEndpoint, ARRAYSIZE(GroupEndpoint), L"LiberNTVersionGroup%lu", GetCurrentProcessId());
    swprintf(Endpoints[0], ARRAYSIZE(Endpoints[0]), L"LiberNTInterfaceVersion%lu", GetCurrentProcessId());
    swprintf(Endpoints[1], ARRAYSIZE(Endpoints[1]), L"\\pipe\\LiberNTInterfaceVersion%lu", GetCurrentProcessId());

    TestGroup(GroupEndpoint);

    for (i = 0; i < ARRAYSIZE(Protseqs); i++)
    {
        Status = RpcServerUseProtseqEpW((RPC_WSTR)Protseqs[i], RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                        (RPC_WSTR)Endpoints[i], NULL);
        ok_long(Status, RPC_S_OK);
        Opened[i] = Status == RPC_S_OK;
    }
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok_long(Status, RPC_S_OK);
    if (Status != RPC_S_OK)
        return;
    for (i = 0; i < ARRAYSIZE(Protseqs); i++)
    {
        PCWSTR Protseq = Protseqs[i], Endpoint = Endpoints[i];

        if (!Opened[i])
            continue;
        TestVersions(Protseq, Endpoint);
        TestUnregister(Protseq, Endpoint, 3);
        TestUnregister(Protseq, Endpoint, 0);
        TestRegisterAgain(Protseq, Endpoint, FALSE, FALSE);
        TestRegisterAgain(Protseq, Endpoint, TRUE, FALSE);
        TestRegisterAgain(Protseq, Endpoint, FALSE, TRUE);
        TestManagerType(Protseq, Endpoint, TRUE, 3);
        TestManagerType(Protseq, Endpoint, TRUE, 0);
        TestManagerType(Protseq, Endpoint, FALSE, 0);
        TestTransferSyntax(Protseq, Endpoint, 0, 0, TRUE);
        TestTransferSyntax(Protseq, Endpoint, 1, 0, TRUE);
        TestTransferSyntax(Protseq, Endpoint, 0, 1, FALSE);
        TestOtherTransferSyntax(Protseq, Endpoint);
    }
    ok_long(RpcMgmtStopServerListening(NULL), RPC_S_OK);
    ok_long(RpcMgmtWaitServerListen(), RPC_S_OK);
}
