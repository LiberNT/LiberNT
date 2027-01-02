/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for web services channels over named pipes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <webservices.h>

#define BINDING WS_NAMEDPIPE_CHANNEL_BINDING
#define SESSION WS_CHANNEL_TYPE_DUPLEX_SESSION

typedef struct
{
    LONG Initialized;
    GUID Pipe;
} SHARED_NAME;

typedef struct
{
    WS_CHANNEL *Channel;
    WS_LISTENER *Listener;
    const WCHAR *Url;
    HRESULT Result;
} CALL;

typedef struct
{
    HANDLE Done;
    HRESULT Result;
} ASYNC;

static WS_XML_STRING LocalName = WS_XML_STRING_VALUE("num");
static WS_XML_STRING Namespace = WS_XML_STRING_VALUE("urn:t");
static WS_XML_STRING Action = WS_XML_STRING_VALUE("urn:t/a");
static WS_ELEMENT_DESCRIPTION Element = { &LocalName, &Namespace, WS_UINT32_TYPE, NULL };
static WS_MESSAGE_DESCRIPTION Description = { &Action, &Element };

static WS_STRING String(const WCHAR *Text)
{
    WS_STRING Result = { (ULONG)wcslen(Text), (WCHAR *)Text };
    return Result;
}

static HRESULT OpenListener(const WCHAR *Url, WS_LISTENER **Listener)
{
    WS_STRING Address = String(Url);
    HRESULT hr;

    *Listener = NULL;
    hr = WsCreateListener(SESSION, BINDING, NULL, 0, NULL, Listener, NULL);
    if (FAILED(hr))
        return hr;
    hr = WsOpenListener(*Listener, &Address, NULL, NULL);
    if (FAILED(hr))
    {
        WsFreeListener(*Listener);
        *Listener = NULL;
    }
    return hr;
}

static HRESULT OpenClient(const WCHAR *Url, WS_CHANNEL **Channel)
{
    WS_ENDPOINT_ADDRESS Address = { 0 };
    HRESULT hr;

    *Channel = NULL;
    hr = WsCreateChannel(SESSION, BINDING, NULL, 0, NULL, Channel, NULL);
    if (FAILED(hr))
        return hr;
    Address.url = String(Url);
    hr = WsOpenChannel(*Channel, &Address, NULL, NULL);
    if (FAILED(hr))
    {
        WsFreeChannel(*Channel);
        *Channel = NULL;
    }
    return hr;
}

static HRESULT Send(WS_CHANNEL *Channel, UINT32 Value)
{
    WS_MESSAGE *Message;
    HRESULT hr;

    hr = WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    if (FAILED(hr))
        return hr;
    hr = WsSendMessage(Channel, Message, &Description, WS_WRITE_REQUIRED_VALUE, &Value, sizeof(Value), NULL, NULL);
    WsFreeMessage(Message);
    return hr;
}

static HRESULT Receive(WS_CHANNEL *Channel, WS_RECEIVE_OPTION Option, UINT32 *Value)
{
    const WS_MESSAGE_DESCRIPTION *Descriptions[] = { &Description };
    WS_MESSAGE *Message;
    HRESULT hr;

    *Value = 0;
    hr = WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    if (FAILED(hr))
        return hr;
    hr = WsReceiveMessage(Channel, Message, Descriptions, 1, Option, WS_READ_REQUIRED_VALUE, NULL, Value,
                          sizeof(*Value), NULL, NULL, NULL);
    WsFreeMessage(Message);
    return hr;
}

static DWORD WINAPI AcceptThread(void *Parameter)
{
    CALL *Call = Parameter;

    Call->Result = WsAcceptChannel(Call->Listener, Call->Channel, NULL, NULL);
    return 0;
}

static DWORD WINAPI ClientThread(void *Parameter)
{
    CALL *Call = Parameter;

    Call->Result = OpenClient(Call->Url, &Call->Channel);
    return 0;
}

static void CALLBACK AsyncDone(HRESULT Result, WS_CALLBACK_MODEL Model, void *State)
{
    ASYNC *Async = State;

    Async->Result = Result;
    SetEvent(Async->Done);
}

static void CloseClient(WS_CHANNEL *Channel)
{
    if (!Channel)
        return;
    WsCloseChannel(Channel, NULL, NULL);
    WsFreeChannel(Channel);
}

static void CloseListener(WS_LISTENER *Listener)
{
    if (!Listener)
        return;
    WsCloseListener(Listener, NULL, NULL);
    WsFreeListener(Listener);
}

static HANDLE OpenName(const char *Suffix, SHARED_NAME *Name)
{
    char Path[400];
    SHARED_NAME *View;
    HANDLE Section;

    memset(Name, 0, sizeof(*Name));
    sprintf(Path, "Global\\net.pipe:%s", Suffix);
    Section = OpenFileMappingA(FILE_MAP_READ, FALSE, Path);
    if (!Section)
    {
        sprintf(Path, "Local\\net.pipe:%s", Suffix);
        Section = OpenFileMappingA(FILE_MAP_READ, FALSE, Path);
    }
    if (!Section)
        return NULL;
    View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, sizeof(*View));
    if (View)
    {
        *Name = *View;
        UnmapViewOfFile(View);
    }
    return Section;
}

static HANDLE PublishName(const char *Suffix, HANDLE *Pipe)
{
    static const GUID Id = { 0x5d1b1a44, 0x9a3e, 0x4f0e, { 0x8c, 0x61, 0x10, 0x32, 0x54, 0x76, 0x98, 0xba } };
    char Path[400];
    SHARED_NAME *View;
    HANDLE Section;

    *Pipe = CreateNamedPipeA("\\\\.\\pipe\\5d1b1a44-9a3e-4f0e-8c61-1032547698ba", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                             PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 65536, 65536, 0, NULL);
    sprintf(Path, "Local\\net.pipe:%s", Suffix);
    Section = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, Path);
    View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
    View->Pipe = Id;
    InterlockedExchange(&View->Initialized, 1);
    UnmapViewOfFile(View);
    return Section;
}

static DWORD Transfer(HANDLE Pipe, BOOL Write, void *Buffer, DWORD Size)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0;
    BOOL Result;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Write)
        Result = WriteFile(Pipe, Buffer, Size, NULL, &Overlapped);
    else
        Result = ReadFile(Pipe, Buffer, Size, NULL, &Overlapped);
    if (Result || GetLastError() == ERROR_IO_PENDING)
        Result = GetOverlappedResult(Pipe, &Overlapped, &Done, TRUE);
    ok(Result, "%s failed with %lu\n", Write ? "Write" : "Read", GetLastError());
    CloseHandle(Overlapped.hEvent);
    return Done;
}

static void CheckRead(int Line, HANDLE Pipe, const BYTE *Expected, DWORD Size)
{
    BYTE Buffer[1024];
    DWORD Read = Transfer(Pipe, FALSE, Buffer, sizeof(Buffer));

    ok_(__FILE__, Line)(Read == Size, "Read %lu bytes, expected %lu\n", Read, Size);
    ok_(__FILE__, Line)(Read == Size && !memcmp(Buffer, Expected, Size), "Wrong bytes\n");
}

static void CheckEnvelope(int Line, HANDLE Pipe, BYTE Value)
{
    static const BYTE End[] = { 0x01, 0x01 };
    BYTE Buffer[1024] = { 0 };
    DWORD Read = Transfer(Pipe, FALSE, Buffer, sizeof(Buffer));

    ok_(__FILE__, Line)(Read > 6, "Read %lu bytes\n", Read);
    if (Read <= 6)
        return;
    ok_(__FILE__, Line)(Buffer[0] == 6, "Wrong record type %u\n", Buffer[0]);
    ok_(__FILE__, Line)(Buffer[1] == Read - 2, "Size %u in a frame of %lu bytes\n", Buffer[1], Read);
    ok_(__FILE__, Line)(Buffer[2] < Buffer[1], "Wrong dictionary size %u\n", Buffer[2]);
    ok_(__FILE__, Line)(Buffer[Read - 4] == 0x89, "Wrong text record %x\n", Buffer[Read - 4]);
    ok_(__FILE__, Line)(Buffer[Read - 3] == Value, "Wrong value %u\n", Buffer[Read - 3]);
    ok_(__FILE__, Line)(!memcmp(&Buffer[Read - 2], End, sizeof(End)), "Wrong end of the envelope\n");
}

static void Test_Types(void)
{
    static const WS_CHANNEL_TYPE Types[] =
    {
        WS_CHANNEL_TYPE_INPUT, WS_CHANNEL_TYPE_OUTPUT, WS_CHANNEL_TYPE_INPUT_SESSION, WS_CHANNEL_TYPE_OUTPUT_SESSION,
        WS_CHANNEL_TYPE_DUPLEX, WS_CHANNEL_TYPE_DUPLEX_SESSION, WS_CHANNEL_TYPE_REQUEST, WS_CHANNEL_TYPE_REPLY
    };
    WS_CHANNEL_PROPERTY Property;
    WS_LISTENER *Listener;
    WS_CHANNEL *Channel;
    WS_ENCODING Encoding;
    ULONG i, Size = 4096;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        HRESULT Expected = Types[i] == SESSION ? S_OK : E_INVALIDARG;

        Channel = NULL;
        hr = WsCreateChannel(Types[i], BINDING, NULL, 0, NULL, &Channel, NULL);
        ok(hr == Expected, "Channel type %x: 0x%08lx\n", Types[i], hr);
        if (Channel)
            WsFreeChannel(Channel);
        Listener = NULL;
        hr = WsCreateListener(Types[i], BINDING, NULL, 0, NULL, &Listener, NULL);
        ok(hr == Expected, "Listener type %x: 0x%08lx\n", Types[i], hr);
        if (Listener)
            WsFreeListener(Listener);
    }

    Property.id = WS_CHANNEL_PROPERTY_MAX_SESSION_DICTIONARY_SIZE;
    Property.value = &Size;
    Property.valueSize = sizeof(Size);
    Channel = NULL;
    hr = WsCreateChannel(SESSION, BINDING, &Property, 1, NULL, &Channel, NULL);
    ok_hex(hr, S_OK);
    if (Channel)
    {
        Size = 0;
        hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_MAX_SESSION_DICTIONARY_SIZE, &Size, sizeof(Size), NULL);
        ok_hex(hr, S_OK);
        ok_dec(Size, 4096);
        hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_ENCODING, &Encoding, sizeof(Encoding), NULL);
        ok_hex(hr, S_OK);
        ok_dec(Encoding, WS_ENCODING_XML_BINARY_SESSION_1);
        WsFreeChannel(Channel);
    }
}

static void Test_Names(void)
{
    static const struct
    {
        const WCHAR *Url;
        HRESULT Result;
        const char *Name;
    } Tests[] =
    {
        { L"net.pipe://localhost/lnt/Probe", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9QUk9CRS8=" },
        { L"net.pipe://localhost/lnt/Probe/", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9QUk9CRS8=" },
        { L"net.pipe://+/lnt/plus", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9QTFVTLw==" },
        { L"net.pipe://*/lnt/star", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9TVEFSLw==" },
        { L"net.pipe://localhost", S_OK, "EbmV0LnBpcGU6Ly8rLw==" },
        { L"net.pipe://LOCALHOST/A%20b", S_OK, "EbmV0LnBpcGU6Ly8rL0EgQi8=" },
        { L"net.pipe://127.0.0.1/lnt/ip", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9JUC8=" },
        { L"net.pipe://otherhost/lnt/x", S_OK, "EbmV0LnBpcGU6Ly8rL0xOVC9YLw==" },
        { L"net.pipe://localhost/q?a=1", S_OK, "EbmV0LnBpcGU6Ly8rL1Ev" },
        { L"net.pipe://localhost:99/lnt/port", WS_E_INVALID_FORMAT, NULL },
        { L"net.pipe://localhost/long/01234567890123456789012345678901234567890123456789012345678901234567890123456789"
          L"01234567890123456789012345678901234567890123456789012345678901234567890123456789", S_OK,
          "Hesaf9N5RQCOsxiG7w0lL3w7R4SA=" },
    };
    SHARED_NAME First, Second;
    WS_LISTENER *Listener, *Other;
    HANDLE Section;
    WCHAR Url[160];
    ULONG i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%ls", Tests[i].Url);
        hr = OpenListener(Tests[i].Url, &Listener);
        ok_hex(hr, Tests[i].Result);
        if (Tests[i].Name)
        {
            Section = OpenName(Tests[i].Name, &First);
            ok(Section != NULL, "No shared name\n");
            ok_dec(First.Initialized, 1);
            ok((First.Pipe.Data3 >> 12) == 4, "Not a random identifier\n");
            if (Section)
                CloseHandle(Section);
        }
        CloseListener(Listener);
        if (Tests[i].Name)
        {
            Section = OpenName(Tests[i].Name, &Second);
            ok(Section == NULL, "The name outlives its listener\n");
            if (Section)
                CloseHandle(Section);
        }
        winetest_pop_context();
    }

    for (i = 0; i < 2; i++)
    {
        wcscpy(Url, L"net.pipe://localhost/");
        while (wcslen(Url) < 134 + i)
            wcscat(Url, L"a");
        hr = OpenListener(Url, &Listener);
        ok_hex(hr, S_OK);
        Section = OpenName(i ? "HVRR/z82IUtgTAUFZ5jaL96Z5t/4=" :
                           "EbmV0LnBpcGU6Ly8rL0FBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQ"
                           "UFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBLw==", &First);
        ok(Section != NULL, "No shared name for %u characters\n", (UINT)wcslen(Url));
        if (Section)
            CloseHandle(Section);
        CloseListener(Listener);
    }

    hr = OpenListener(L"net.pipe://localhost/dup", &Listener);
    ok_hex(hr, S_OK);
    hr = OpenListener(L"net.pipe://LocalHost/DUP", &Other);
    ok_hex(hr, (HRESULT)0x803d000a);
    CloseListener(Other);
    hr = OpenListener(L"net.pipe://localhost/dup/sub", &Other);
    ok_hex(hr, S_OK);
    CloseListener(Other);
    CloseListener(Listener);
}

static void Test_OpenErrors(void)
{
    static const struct
    {
        const WCHAR *Url;
        HRESULT Result;
    } Tests[] =
    {
        { L"net.pipe://localhost/none", WS_E_ENDPOINT_NOT_FOUND },
        { L"net.pipe://otherhost/none", WS_E_ENDPOINT_NOT_FOUND },
        { L"net.pipe://127.0.0.1/none", WS_E_ENDPOINT_NOT_FOUND },
        { L"net.pipe://+/none", WS_E_INVALID_ENDPOINT_URL },
        { L"net.pipe://*/none", WS_E_INVALID_ENDPOINT_URL },
        { L"net.tcp://localhost:2017/none", WS_E_INVALID_ENDPOINT_URL },
    };
    WS_CHANNEL *Channel;
    ULONG i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        hr = OpenClient(Tests[i].Url, &Channel);
        ok(hr == Tests[i].Result, "%ls: 0x%08lx\n", Tests[i].Url, hr);
        CloseClient(Channel);
    }
}

static void Test_ClientBytes(void)
{
    static const BYTE Preamble[] = "\x00\x01\x00\x01\x02\x02\x1cnet.pipe://localhost/raw/Sub\x03\x08\x0c";
    static BYTE Envelope[] = "\x06\x2e\x00\x56\x02\x0b\x01" "a\x06\x0b\x01s\x04\x56\x08\x44\x0a\x1e\x00\x82\x99"
        "\x07urn:t/a\x01\x56\x0e\x40\x03num\x08\x05urn:t\x89\x05\x01\x01";
    static const struct
    {
        const char *Name;
        BYTE Answer;
        HRESULT Result;
    } Tests[] =
    {
        { "EbmV0LnBpcGU6Ly8rL1JBVy9TVUIv", 0x0b, S_OK },
        { "EbmV0LnBpcGU6Ly8rL1JBVy8=", 0x0b, S_OK },
        { "EbmV0LnBpcGU6Ly8rLw==", 0x0b, S_OK },
        { "EbmV0LnBpcGU6Ly8rL1JBVy8=", 0x08, WS_E_OTHER },
    };
    static const BYTE End[] = { 7 };
    HANDLE Pipe, Section;
    UINT32 Value;
    ULONG i;
    HRESULT hr;
    BYTE Byte;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        CALL Call = { NULL, NULL, L"net.pipe://localhost/raw/Sub", E_PENDING };
        OVERLAPPED Connect = { 0 };
        HANDLE Handles[2];

        winetest_push_context("%lu", i);
        Section = PublishName(Tests[i].Name, &Pipe);
        Connect.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        ConnectNamedPipe(Pipe, &Connect);
        Handles[0] = Connect.hEvent;
        Handles[1] = CreateThread(NULL, 0, ClientThread, &Call, 0, NULL);
        if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The client did not connect: 0x%08lx\n", Call.Result);
            CancelIo(Pipe);
        }
        else
        {
            CheckRead(__LINE__, Pipe, Preamble, sizeof(Preamble) - 1);
            Byte = Tests[i].Answer;
            ok_dec(Transfer(Pipe, TRUE, &Byte, 1), 1);
            if (Tests[i].Result != S_OK)
            {
                FlushFileBuffers(Pipe);
                DisconnectNamedPipe(Pipe);
            }
            WaitForSingleObject(Handles[1], INFINITE);
            ok_hex(Call.Result, Tests[i].Result);
        }
        if (Call.Channel)
        {
            hr = Send(Call.Channel, 7);
            ok_hex(hr, S_OK);
            CheckEnvelope(__LINE__, Pipe, 7);
            ok_dec(Transfer(Pipe, TRUE, Envelope, sizeof(Envelope) - 1), sizeof(Envelope) - 1);
            hr = Receive(Call.Channel, WS_RECEIVE_REQUIRED_MESSAGE, &Value);
            ok_hex(hr, S_OK);
            ok_dec(Value, 5);
            hr = WsShutdownSessionChannel(Call.Channel, NULL, NULL);
            ok_hex(hr, S_OK);
            CheckRead(__LINE__, Pipe, End, sizeof(End));
            Byte = 7;
            ok_dec(Transfer(Pipe, TRUE, &Byte, 1), 1);
            hr = Receive(Call.Channel, WS_RECEIVE_OPTIONAL_MESSAGE, &Value);
            ok_hex(hr, WS_S_END);
            hr = WsCloseChannel(Call.Channel, NULL, NULL);
            ok_hex(hr, S_OK);
            WsFreeChannel(Call.Channel);
        }
        WaitForSingleObject(Handles[1], INFINITE);
        CloseHandle(Handles[1]);
        CloseHandle(Pipe);
        CloseHandle(Connect.hEvent);
        CloseHandle(Section);
        winetest_pop_context();
    }
}

static HANDLE ConnectRaw(const char *Name)
{
    SHARED_NAME Shared;
    char Path[100];
    HANDLE Section, Pipe;
    DWORD Mode = PIPE_READMODE_MESSAGE;

    Section = OpenName(Name, &Shared);
    if (Section)
        CloseHandle(Section);
    sprintf(Path, "\\\\.\\pipe\\%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", Shared.Pipe.Data1,
            Shared.Pipe.Data2, Shared.Pipe.Data3, Shared.Pipe.Data4[0], Shared.Pipe.Data4[1], Shared.Pipe.Data4[2],
            Shared.Pipe.Data4[3], Shared.Pipe.Data4[4], Shared.Pipe.Data4[5], Shared.Pipe.Data4[6],
            Shared.Pipe.Data4[7]);
    do
    {
        Pipe = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (Pipe == INVALID_HANDLE_VALUE)
            SwitchToThread();
    }
    while (Pipe == INVALID_HANDLE_VALUE && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PIPE_BUSY));
    SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL);
    return Pipe;
}

static void Test_ServerBytes(void)
{
    static const BYTE Preamble[] = "\x00\x01\x00\x01\x02\x02\x19net.pipe://localhost/raw2\x03\x08";
    static const BYTE Ack[] = { 0x0b };
    static const BYTE Envelope[] = "\x06\x4e\x00\x56\x02\x0b\x01" "a\x06\x0b\x01s\x04\x56\x08\x44\x0c\x1e\x00\x82\x99"
        "\x19net.pipe://localhost/raw2\x44\x0a\x1e\x00\x82\x99\x07urn:t/a\x01\x56\x0e\x40\x03num\x08\x05urn:t"
        "\x89\x07\x01\x01";
    CALL Call = { NULL, NULL, NULL, E_PENDING };
    DWORD Flags = 0, Out = 0, In = 0, Instances = 0, Written;
    HANDLE Pipe, Thread;
    UINT32 Value;
    HRESULT hr;
    BYTE Byte;

    hr = OpenListener(L"net.pipe://localhost/raw2", &Call.Listener);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    WsCreateChannelForListener(Call.Listener, NULL, 0, &Call.Channel, NULL);
    Thread = CreateThread(NULL, 0, AcceptThread, &Call, 0, NULL);
    Pipe = ConnectRaw("EbmV0LnBpcGU6Ly8rL1JBVzIv");
    ok(GetNamedPipeInfo(Pipe, &Flags, &Out, &In, &Instances), "GetNamedPipeInfo failed with %lu\n", GetLastError());
    ok_hex(Flags & PIPE_TYPE_MESSAGE, PIPE_TYPE_MESSAGE);
    ok_dec(Out, 65536);
    ok_dec(In, 65536);
    ok_dec(Instances, PIPE_UNLIMITED_INSTANCES);
    CloseHandle(Pipe);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok_hex(Call.Result, WS_E_ENDPOINT_DISCONNECTED);
    WsFreeChannel(Call.Channel);

    WsCreateChannelForListener(Call.Listener, NULL, 0, &Call.Channel, NULL);
    Thread = CreateThread(NULL, 0, AcceptThread, &Call, 0, NULL);
    Pipe = ConnectRaw("EbmV0LnBpcGU6Ly8rL1JBVzIv");
    ok(WriteFile(Pipe, Preamble, sizeof(Preamble) - 1, &Written, NULL), "Write failed with %lu\n", GetLastError());
    ok_dec(WaitForSingleObject(Thread, 0), WAIT_TIMEOUT);
    Byte = 0x0c;
    ok(WriteFile(Pipe, &Byte, 1, &Written, NULL), "Write failed with %lu\n", GetLastError());
    CheckRead(__LINE__, Pipe, Ack, sizeof(Ack));
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok_hex(Call.Result, S_OK);

    hr = Send(Call.Channel, 5);
    ok_hex(hr, S_OK);
    CheckEnvelope(__LINE__, Pipe, 5);
    ok(WriteFile(Pipe, Envelope, sizeof(Envelope) - 1, &Written, NULL), "Write failed with %lu\n", GetLastError());
    hr = Receive(Call.Channel, WS_RECEIVE_REQUIRED_MESSAGE, &Value);
    ok_hex(hr, S_OK);
    ok_dec(Value, 7);
    Byte = 7;
    ok(WriteFile(Pipe, &Byte, 1, &Written, NULL), "Write failed with %lu\n", GetLastError());
    hr = Receive(Call.Channel, WS_RECEIVE_OPTIONAL_MESSAGE, &Value);
    ok_hex(hr, WS_S_END);
    CloseHandle(Pipe);
    hr = Receive(Call.Channel, WS_RECEIVE_OPTIONAL_MESSAGE, &Value);
    ok_hex(hr, WS_S_END);
    hr = Send(Call.Channel, 5);
    ok_hex(hr, WS_E_ENDPOINT_DISCONNECTED);
    CloseClient(Call.Channel);
    CloseListener(Call.Listener);
}

static void Test_Pair(void)
{
    static const WCHAR *Clients[] = { L"net.pipe://localhost/pair", L"net.pipe://localhost/pair",
                                      L"net.pipe://otherhost/PAIR/more" };
    const WS_MESSAGE_DESCRIPTION *Descriptions[] = { &Description };
    WS_CHANNEL *Client[3] = { NULL, NULL, NULL };
    WS_LISTENER *Listener;
    CALL Call[3];
    WS_ASYNC_CONTEXT Context;
    WS_MESSAGE *Message;
    ASYNC Async;
    HANDLE Thread;
    UINT32 Value, i;
    HRESULT hr;

    hr = OpenListener(L"net.pipe://localhost/pair", &Listener);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    for (i = 0; i < 3; i++)
    {
        Call[i].Listener = Listener;
        Call[i].Result = E_PENDING;
        hr = WsCreateChannelForListener(Listener, NULL, 0, &Call[i].Channel, NULL);
        ok_hex(hr, S_OK);
        Thread = CreateThread(NULL, 0, AcceptThread, &Call[i], 0, NULL);
        hr = OpenClient(Clients[i], &Client[i]);
        ok(hr == S_OK, "Client %u: 0x%08lx\n", i, hr);
        if (FAILED(hr))
            WsCloseListener(Listener, NULL, NULL);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(Call[i].Result == S_OK, "Accept %u: 0x%08lx\n", i, Call[i].Result);
        if (FAILED(hr) || FAILED(Call[i].Result))
            goto Cleanup;
    }

    for (i = 0; i < 6; i++)
    {
        hr = Send(Client[i % 2], 100 + i);
        ok_hex(hr, S_OK);
        hr = Receive(Call[i % 2].Channel, WS_RECEIVE_REQUIRED_MESSAGE, &Value);
        ok_hex(hr, S_OK);
        ok_dec(Value, 100 + i);
        hr = Send(Call[i % 2].Channel, 200 + i);
        ok_hex(hr, S_OK);
        hr = Receive(Client[i % 2], WS_RECEIVE_REQUIRED_MESSAGE, &Value);
        ok_hex(hr, S_OK);
        ok_dec(Value, 200 + i);
    }

    Async.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.callback = AsyncDone;
    Context.callbackState = &Async;
    hr = WsCreateMessageForChannel(Client[0], NULL, 0, &Message, NULL);
    ok_hex(hr, S_OK);
    Async.Result = E_PENDING;
    hr = WsReceiveMessage(Client[0], Message, Descriptions, 1, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE,
                          NULL, &Value, sizeof(Value), NULL, &Context, NULL);
    ok_hex(hr, WS_S_ASYNC);
    hr = Send(Client[0], 300);
    ok_hex(hr, S_OK);
    hr = Receive(Call[0].Channel, WS_RECEIVE_REQUIRED_MESSAGE, &i);
    ok_hex(hr, S_OK);
    ok_dec(i, 300);
    hr = Send(Call[0].Channel, 301);
    ok_hex(hr, S_OK);
    WaitForSingleObject(Async.Done, INFINITE);
    ok_hex(Async.Result, S_OK);
    ok_dec(Value, 301);
    WsFreeMessage(Message);

    hr = WsCreateMessageForChannel(Client[0], NULL, 0, &Message, NULL);
    ok_hex(hr, S_OK);
    Async.Result = E_PENDING;
    hr = WsReceiveMessage(Client[0], Message, Descriptions, 1, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE,
                          NULL, &Value, sizeof(Value), NULL, &Context, NULL);
    ok_hex(hr, WS_S_ASYNC);
    hr = WsAbortChannel(Client[0], NULL);
    ok_hex(hr, S_OK);
    WaitForSingleObject(Async.Done, INFINITE);
    ok_hex(Async.Result, WS_E_OPERATION_ABORTED);
    WsFreeMessage(Message);
    CloseHandle(Async.Done);
    hr = Receive(Call[0].Channel, WS_RECEIVE_OPTIONAL_MESSAGE, &Value);
    ok_hex(hr, WS_E_ENDPOINT_DISCONNECTED);

    hr = WsShutdownSessionChannel(Client[1], NULL, NULL);
    ok_hex(hr, S_OK);
    hr = Receive(Call[1].Channel, WS_RECEIVE_REQUIRED_MESSAGE, &Value);
    ok_hex(hr, WS_E_INVALID_FORMAT);

Cleanup:
    for (i = 0; i < 3; i++)
    {
        CloseClient(Client[i]);
        CloseClient(Call[i].Channel);
        if (!Client[i])
            break;
    }
    CloseListener(Listener);
}

static void Test_CloseWhileAccepting(void)
{
    CALL Call = { NULL, NULL, NULL, E_PENDING };
    WS_ASYNC_CONTEXT Context;
    ASYNC Async;
    HRESULT hr;

    hr = OpenListener(L"net.pipe://localhost/wait", &Call.Listener);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    WsCreateChannelForListener(Call.Listener, NULL, 0, &Call.Channel, NULL);
    Async.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Async.Result = E_PENDING;
    Context.callback = AsyncDone;
    Context.callbackState = &Async;
    hr = WsAcceptChannel(Call.Listener, Call.Channel, &Context, NULL);
    ok_hex(hr, WS_S_ASYNC);
    hr = WsCloseListener(Call.Listener, NULL, NULL);
    ok_hex(hr, S_OK);
    WaitForSingleObject(Async.Done, INFINITE);
    ok_hex(Async.Result, WS_E_OPERATION_ABORTED);
    CloseHandle(Async.Done);
    WsFreeChannel(Call.Channel);
    WsFreeListener(Call.Listener);
}

START_TEST(NamedPipe)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    trace("types\n");
    Test_Types();
    trace("names\n");
    Test_Names();
    trace("open errors\n");
    Test_OpenErrors();
    trace("client bytes\n");
    Test_ClientBytes();
    trace("server bytes\n");
    Test_ServerBytes();
    trace("pair\n");
    Test_Pair();
    trace("close while accepting\n");
    Test_CloseWhileAccepting();
}
