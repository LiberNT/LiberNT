/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for XML readers that take their input from a callback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <webservices.h>

static WS_XML_READER *Reader;
static char *Data;
static ULONG Total, Position, Chunk, Calls, FailingCall;
static ULONG Sizes[64];
static BOOL Asynchronous;
static WS_ASYNC_CONTEXT Pending;

static HRESULT CALLBACK ReadCallback(void *State, void *Buffer, ULONG Size, ULONG *Actual,
                                     const WS_ASYNC_CONTEXT *Context, WS_ERROR *Error)
{
    ULONG Length = min(Size, Total - Position);

    ok(State == &Data, "Wrong state %p\n", State);
    if (Chunk)
        Length = min(Length, Chunk);
    if (Calls < ARRAYSIZE(Sizes))
        Sizes[Calls] = Size;
    Calls++;
    if (Calls == FailingCall)
        return E_ACCESSDENIED;
    memcpy(Buffer, Data + Position, Length);
    Position += Length;
    *Actual = Length;
    if (!Asynchronous)
        return S_OK;
    ok(Context != NULL, "No context\n");
    Pending = *Context;
    return WS_S_ASYNC;
}

static void CALLBACK UserDone(HRESULT Result, WS_CALLBACK_MODEL Model, void *State)
{
    *(HRESULT *)State = Result;
}

static void SetInput(ULONG Size, ULONG ChunkSize, ULONG BufferSize)
{
    WS_XML_READER_TEXT_ENCODING Encoding = { { WS_XML_READER_ENCODING_TYPE_TEXT }, WS_CHARSET_UTF8 };
    WS_XML_READER_STREAM_INPUT Input = { { WS_XML_READER_INPUT_TYPE_STREAM }, ReadCallback, &Data };
    WS_XML_READER_PROPERTY Property =
        { WS_XML_READER_PROPERTY_STREAM_BUFFER_SIZE, &BufferSize, sizeof(BufferSize) };
    HRESULT hr;

    Data = realloc(Data, Size);
    memset(Data, 'x', Size);
    memcpy(Data, "<a>", 3);
    memcpy(Data + Size - 4, "</a>", 4);
    Total = Size;
    Chunk = ChunkSize;
    Position = Calls = 0;
    memset(Sizes, 0, sizeof(Sizes));
    hr = WsSetInput(Reader, &Encoding.encoding, &Input.input, BufferSize ? &Property : NULL, BufferSize != 0, NULL);
    ok_hex(hr, S_OK);
}

static void CheckSizes(int Line, const ULONG *Expected, ULONG Count)
{
    ULONG i;

    ok_(__FILE__, Line)(Calls == Count, "%lu calls, expected %lu\n", Calls, Count);
    for (i = 0; i < min(Calls, Count); i++)
        ok_(__FILE__, Line)(Sizes[i] == Expected[i], "Call %lu got %lu bytes, expected %lu\n", i, Sizes[i],
                            Expected[i]);
}

static void CheckDocument(int Line)
{
    const WS_XML_NODE *Node = NULL;
    ULONG Before = Calls, Length = 0, i;
    WS_XML_UTF8_TEXT *Text;
    HRESULT hr;
    static const WS_XML_NODE_TYPE Types[] =
    {
        WS_XML_NODE_TYPE_ELEMENT, WS_XML_NODE_TYPE_TEXT, WS_XML_NODE_TYPE_END_ELEMENT, WS_XML_NODE_TYPE_EOF
    };

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        hr = WsReadNode(Reader, NULL);
        ok_(__FILE__, Line)(hr == S_OK, "Node %lu: %lx\n", i, hr);
        if (hr != S_OK)
            return;
        WsGetReaderNode(Reader, &Node, NULL);
        ok_(__FILE__, Line)(Node->nodeType == Types[i], "Node %lu has type %d\n", i, Node->nodeType);
        if (Node->nodeType != WS_XML_NODE_TYPE_TEXT)
            continue;
        Text = (WS_XML_UTF8_TEXT *)((const WS_XML_TEXT_NODE *)Node)->text;
        ok_(__FILE__, Line)(Text->text.textType == WS_XML_TEXT_TYPE_UTF8, "Text type %d\n", Text->text.textType);
        Length = Text->value.length;
        ok_(__FILE__, Line)(Length == Total - 7 && !memcmp(Text->value.bytes, Data + 3, Length),
                            "Wrong text of %lu bytes\n", Length);
    }
    ok_(__FILE__, Line)(Calls == Before, "The parser read from the stream\n");
}

START_TEST(StreamReader)
{
    static const ULONG Exact[] = { 4096 };
    static const ULONG Two[] = { 4096, 4096 };
    static const ULONG Large[] = { 4096, 4096, 8192, 16384, 32768 };
    static const ULONG Chunks[] = { 4096, 3096, 2096, 1096, 96, 4096 };
    static const ULONG Small[] = { 1024, 1024, 2048, 4096 };
    static const ULONG SmallAll[] = { 1024, 1024, 2048, 4096, 8192, 16384 };
    static const ULONG Whole[] = { 65536 };
    static const ULONG Short[] = { 4096, 4096, 8192, 7384 };
    static const ULONG Steps[] = { 4096, 4096, 8192, 16384 };
    static const ULONG Deferred[] = { 4096, 96, 4096, 96, 8192 };
    WS_ASYNC_CONTEXT Context, Current;
    HRESULT hr, Result = E_PENDING;
    BOOL Found;

    setvbuf(stdout, NULL, _IONBF, 0);
    hr = WsCreateReader(NULL, 0, &Reader, NULL);
    ok_hex(hr, S_OK);

    SetInput(4096, 0, 0);
    hr = WsFillReader(Reader, 4096, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Exact, ARRAYSIZE(Exact));
    CheckDocument(__LINE__);

    SetInput(4097, 0, 0);
    hr = WsFillReader(Reader, 4097, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Two, ARRAYSIZE(Two));
    CheckDocument(__LINE__);

    SetInput(4097, 1000, 0);
    hr = WsFillReader(Reader, 4097, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Chunks, ARRAYSIZE(Chunks));
    CheckDocument(__LINE__);

    SetInput(51943, 0, 0);
    hr = WsFillReader(Reader, 51943, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Large, ARRAYSIZE(Large));
    CheckDocument(__LINE__);

    SetInput(20000, 0, 1024);
    hr = WsFillReader(Reader, 5000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Small, ARRAYSIZE(Small));
    hr = WsFillReader(Reader, 20000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, SmallAll, ARRAYSIZE(SmallAll));
    CheckDocument(__LINE__);

    SetInput(20000, 0, 65536);
    hr = WsFillReader(Reader, 20000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Whole, ARRAYSIZE(Whole));
    CheckDocument(__LINE__);
    WsFreeReader(Reader);
    hr = WsCreateReader(NULL, 0, &Reader, NULL);
    ok_hex(hr, S_OK);

    SetInput(9000, 0, 0);
    hr = WsFillReader(Reader, 50000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Short, ARRAYSIZE(Short));
    CheckDocument(__LINE__);

    SetInput(20000, 0, 0);
    hr = WsFillReader(Reader, 100, NULL, NULL);
    ok_hex(hr, S_OK);
    hr = WsFillReader(Reader, 3000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Exact, ARRAYSIZE(Exact));
    hr = WsFillReader(Reader, 9000, NULL, NULL);
    ok_hex(hr, S_OK);
    hr = WsFillReader(Reader, 20000, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckSizes(__LINE__, Steps, ARRAYSIZE(Steps));
    CheckDocument(__LINE__);

    SetInput(3000, 0, 0);
    hr = WsFillReader(Reader, 0, NULL, NULL);
    ok_hex(hr, S_OK);
    ok_dec(Calls, 0);
    hr = WsReadToStartElement(Reader, NULL, NULL, &Found, NULL);
    ok_hex(hr, WS_E_QUOTA_EXCEEDED);
    ok_dec(Calls, 0);

    SetInput(3000, 1000, 0);
    FailingCall = 2;
    hr = WsFillReader(Reader, 3000, NULL, NULL);
    ok_hex(hr, E_ACCESSDENIED);
    ok_dec(Calls, 2);
    FailingCall = 0;

    Context.callback = UserDone;
    Context.callbackState = &Result;
    SetInput(9000, 0, 0);
    hr = WsFillReader(Reader, 9000, &Context, NULL);
    ok_hex(hr, S_OK);
    ok_hex(Result, E_PENDING);
    CheckDocument(__LINE__);

    SetInput(9000, 4000, 0);
    Asynchronous = TRUE;
    hr = WsFillReader(Reader, 9000, &Context, NULL);
    ok_hex(hr, WS_S_ASYNC);
    while (Pending.callback)
    {
        ok_hex(Result, E_PENDING);
        Current = Pending;
        Pending.callback = NULL;
        Current.callback(S_OK, WS_LONG_CALLBACK, Current.callbackState);
        if (Result != E_PENDING)
            break;
    }
    ok_hex(Result, S_OK);
    Asynchronous = FALSE;
    CheckSizes(__LINE__, Deferred, ARRAYSIZE(Deferred));
    CheckDocument(__LINE__);

    WsFreeReader(Reader);
    free(Data);
}
