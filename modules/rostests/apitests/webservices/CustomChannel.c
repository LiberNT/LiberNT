/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for web services channels with an application transport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <webservices.h>

static char Log[1024];
static int Instance;
static BOOL Asynchronous, EndOfSession;
static HRESULT CreateResult, OpenResult;
static ULONG ProtectionLevel;
static WS_ASYNC_CONTEXT Pending;
static HRESULT PendingResult;
static WS_XML_WRITER *Writer;
static WS_XML_READER *Reader;
static BYTE Stored[2048];
static ULONG StoredSize;
static enum { REPLY_NONE, REPLY_MATCHING, REPLY_UNRELATED, REPLY_WRONG } ReplyKind;

static WS_XML_STRING LocalName = WS_XML_STRING_VALUE("num");
static WS_XML_STRING OtherName = WS_XML_STRING_VALUE("other");
static WS_XML_STRING Namespace = WS_XML_STRING_VALUE("urn:t");
static WS_XML_STRING ActionA = WS_XML_STRING_VALUE("urn:t/a");
static WS_XML_STRING ActionB = WS_XML_STRING_VALUE("urn:t/b");
static WS_ELEMENT_DESCRIPTION Element = { &LocalName, &Namespace, WS_UINT32_TYPE, NULL };
static WS_ELEMENT_DESCRIPTION OtherElement = { &OtherName, &Namespace, WS_UINT32_TYPE, NULL };
static WS_MESSAGE_DESCRIPTION MessageA = { &ActionA, &Element };
static WS_MESSAGE_DESCRIPTION MessageB = { &ActionB, &Element };
static WS_MESSAGE_DESCRIPTION OtherBody = { NULL, &OtherElement };
static WS_MESSAGE_DESCRIPTION AnyAction = { NULL, &Element };

static void Note(const char *Format, ...)
{
    size_t Length = strlen(Log);
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnprintf(Log + Length, sizeof(Log) - Length - 1, Format, Arguments);
    va_end(Arguments);
}

static void CheckLog(int Line, const char *Expected)
{
    ok_(__FILE__, Line)(!strcmp(Log, Expected), "Calls \"%s\", expected \"%s\"\n", Log, Expected);
    Log[0] = 0;
}

static void CheckCalls(int Line, const char *Reading)
{
    char Expected[128];

    sprintf(Expected, "writestart(2,%d) writeend(4,%d) ", Asynchronous, Asynchronous);
    for (; *Reading; Reading = strchr(Reading, ' ') + 1)
    {
        if (!strncmp(Reading, "readstart", 9))
            sprintf(Expected + strlen(Expected), "readstart(1,%d) ", Asynchronous);
        else if (!strncmp(Reading, "readend", 7))
            sprintf(Expected + strlen(Expected), "readend(%d) ", Asynchronous);
        else
            strcat(Expected, "abandon ");
    }
    if (Asynchronous)
        strcat(Expected, "done ");
    CheckLog(Line, Expected);
}

static HRESULT Finish(HRESULT Result, const WS_ASYNC_CONTEXT *Context)
{
    if (!Context || !Asynchronous)
        return Result;
    Pending = *Context;
    PendingResult = Result;
    return WS_S_ASYNC;
}

static void Complete(void)
{
    WS_ASYNC_CONTEXT Context = Pending;

    memset(&Pending, 0, sizeof(Pending));
    Context.callback(PendingResult, WS_LONG_CALLBACK, Context.callbackState);
}

static void CheckInstance(void *Self)
{
    ok(Self == &Instance, "Wrong instance %p\n", Self);
}

static HRESULT CALLBACK CreateCallback(WS_CHANNEL_TYPE Type, const void *Parameters, ULONG Size, void **Self,
                                       WS_ERROR *Error)
{
    Note("create(%x,%lx,%d) ", Type, Size >= sizeof(ULONG) ? *(const ULONG *)Parameters : 0, Error != NULL);
    if (FAILED(CreateResult))
        return CreateResult;
    *Self = &Instance;
    return S_OK;
}

static void CALLBACK FreeCallback(void *Self)
{
    CheckInstance(Self);
    Note("free ");
}

static HRESULT CALLBACK ResetCallback(void *Self, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("reset ");
    return S_OK;
}

static HRESULT CALLBACK OpenCallback(void *Self, const WS_ENDPOINT_ADDRESS *Address, const WS_ASYNC_CONTEXT *Context,
                                     WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("open(%.*ls,%d) ", (int)Address->url.length, Address->url.chars, Context != NULL);
    return Finish(OpenResult, Context);
}

static HRESULT CALLBACK CloseCallback(void *Self, const WS_ASYNC_CONTEXT *Context, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("close(%d) ", Context != NULL);
    return Finish(S_OK, Context);
}

static HRESULT CALLBACK AbortCallback(void *Self, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("abort ");
    return S_OK;
}

static HRESULT CALLBACK GetCallback(void *Self, WS_CHANNEL_PROPERTY_ID Id, void *Value, ULONG Size, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("get(%d,%lu) ", Id, Size);
    switch (Id)
    {
        case WS_CHANNEL_PROPERTY_TRANSFER_MODE:
            *(WS_TRANSFER_MODE *)Value = 0;
            return S_OK;
        case WS_CHANNEL_PROPERTY_PROTECTION_LEVEL:
            *(ULONG *)Value = ProtectionLevel;
            return S_OK;
        case WS_CHANNEL_PROPERTY_ENVELOPE_VERSION:
            *(WS_ENVELOPE_VERSION *)Value = WS_ENVELOPE_VERSION_SOAP_1_2;
            return S_OK;
        case WS_CHANNEL_PROPERTY_ADDRESSING_VERSION:
            *(WS_ADDRESSING_VERSION *)Value = WS_ADDRESSING_VERSION_1_0;
            return S_OK;
        case WS_CHANNEL_PROPERTY_STATE:
            *(ULONG *)Value = 0x1234;
            return S_OK;
        default:
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
}

static HRESULT CALLBACK SetCallback(void *Self, WS_CHANNEL_PROPERTY_ID Id, const void *Value, ULONG Size,
                                    WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("set(%d,%lu) ", Id, Size);
    return S_OK;
}

static ULONG MessageState(WS_MESSAGE *Message)
{
    WS_MESSAGE_STATE State = 99;

    WsGetMessageProperty(Message, WS_MESSAGE_PROPERTY_STATE, &State, sizeof(State), NULL);
    return State;
}

static HRESULT CALLBACK WriteStartCallback(void *Self, WS_MESSAGE *Message, const WS_ASYNC_CONTEXT *Context,
                                           WS_ERROR *Error)
{
    WS_XML_WRITER_BUFFER_OUTPUT Output = { { WS_XML_WRITER_OUTPUT_TYPE_BUFFER } };
    WS_XML_WRITER_TEXT_ENCODING Encoding = { { WS_XML_WRITER_ENCODING_TYPE_TEXT }, WS_CHARSET_UTF8 };
    HRESULT hr;

    CheckInstance(Self);
    Note("writestart(%lu,%d) ", MessageState(Message), Context != NULL);
    hr = WsSetOutput(Writer, &Encoding.encoding, &Output.output, NULL, 0, NULL);
    if (hr == S_OK)
        hr = WsWriteEnvelopeStart(Message, Writer, NULL, NULL, NULL);
    return Finish(hr, Context);
}

static void MakeReply(void)
{
    static const char Request[] = "a:MessageID>", Reply[] = "a:RelatesTo>";
    char *Position;

    Stored[min(StoredSize, sizeof(Stored) - 1)] = 0;
    Position = strstr((char *)Stored, Request);
    ok(Position != NULL, "No message identifier in %s\n", Stored);
    if (!Position)
        return;
    if (ReplyKind == REPLY_WRONG)
        Position[sizeof(Request) - 1 + 10] ^= 1;
    while ((Position = strstr((char *)Stored, Request)))
        memcpy(Position, Reply, sizeof(Reply) - 1);
}

static HRESULT CALLBACK WriteEndCallback(void *Self, WS_MESSAGE *Message, const WS_ASYNC_CONTEXT *Context,
                                         WS_ERROR *Error)
{
    WS_BYTES Bytes = { 0 };
    HRESULT hr;

    CheckInstance(Self);
    Note("writeend(%lu,%d) ", MessageState(Message), Context != NULL);
    hr = WsWriteEnvelopeEnd(Message, NULL);
    if (hr == S_OK)
        hr = WsGetWriterProperty(Writer, WS_XML_WRITER_PROPERTY_BYTES, &Bytes, sizeof(Bytes), NULL);
    if (hr == S_OK && Bytes.length <= sizeof(Stored))
    {
        memcpy(Stored, Bytes.bytes, Bytes.length);
        StoredSize = Bytes.length;
        if (ReplyKind == REPLY_MATCHING || ReplyKind == REPLY_WRONG)
            MakeReply();
    }
    return Finish(hr, Context);
}

static HRESULT CALLBACK ReadStartCallback(void *Self, WS_MESSAGE *Message, const WS_ASYNC_CONTEXT *Context,
                                          WS_ERROR *Error)
{
    WS_XML_READER_BUFFER_INPUT Input = { { WS_XML_READER_INPUT_TYPE_BUFFER }, Stored, StoredSize };
    WS_XML_READER_TEXT_ENCODING Encoding = { { WS_XML_READER_ENCODING_TYPE_TEXT }, WS_CHARSET_AUTO };
    HRESULT hr;

    CheckInstance(Self);
    Note("readstart(%lu,%d) ", MessageState(Message), Context != NULL);
    if (EndOfSession)
        return Finish(WS_S_END, Context);
    hr = WsSetInput(Reader, &Encoding.encoding, &Input.input, NULL, 0, NULL);
    if (hr == S_OK)
        hr = WsReadEnvelopeStart(Message, Reader, NULL, NULL, NULL);
    return Finish(hr, Context);
}

static HRESULT CALLBACK ReadEndCallback(void *Self, WS_MESSAGE *Message, const WS_ASYNC_CONTEXT *Context,
                                        WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("readend(%d) ", Context != NULL);
    return Finish(WsReadEnvelopeEnd(Message, NULL), Context);
}

static HRESULT CALLBACK AbandonCallback(void *Self, WS_MESSAGE *Message, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("abandon ");
    return S_OK;
}

static HRESULT CALLBACK ShutdownCallback(void *Self, const WS_ASYNC_CONTEXT *Context, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("shutdown(%d) ", Context != NULL);
    return Finish(S_OK, Context);
}

static const WS_CUSTOM_CHANNEL_CALLBACKS Callbacks =
{
    CreateCallback, FreeCallback, ResetCallback, OpenCallback, CloseCallback, AbortCallback, GetCallback, SetCallback,
    WriteStartCallback, WriteEndCallback, ReadStartCallback, ReadEndCallback, AbandonCallback, ShutdownCallback
};

static HRESULT Create(ULONG First, ULONG Count, WS_CHANNEL **Channel)
{
    static ULONG Parameter = 0xabcd, BufferSize = 4096;
    WS_CHANNEL_PROPERTY Properties[] =
    {
        { WS_CHANNEL_PROPERTY_CUSTOM_CHANNEL_PARAMETERS, &Parameter, sizeof(Parameter) },
        { WS_CHANNEL_PROPERTY_CUSTOM_CHANNEL_CALLBACKS, (void *)&Callbacks, sizeof(Callbacks) },
        { WS_CHANNEL_PROPERTY_MAX_BUFFERED_MESSAGE_SIZE, &BufferSize, sizeof(BufferSize) },
    };

    *Channel = NULL;
    return WsCreateChannel(WS_CHANNEL_TYPE_DUPLEX_SESSION, WS_CUSTOM_CHANNEL_BINDING, &Properties[First], Count, NULL,
                           Channel, NULL);
}

static void CALLBACK UserDone(HRESULT Result, WS_CALLBACK_MODEL Model, void *State)
{
    *(HRESULT *)State = Result;
    Note("done ");
}

static void Test_Create(void)
{
    WS_CHANNEL *Channel;
    ULONG Value;
    HRESULT hr;

    hr = WsCreateChannel(WS_CHANNEL_TYPE_DUPLEX_SESSION, WS_CUSTOM_CHANNEL_BINDING, NULL, 0, NULL, &Channel, NULL);
    ok_hex(hr, E_INVALIDARG);
    hr = Create(0, 1, &Channel);
    ok_hex(hr, E_INVALIDARG);
    CheckLog(__LINE__, "");

    CreateResult = E_ACCESSDENIED;
    hr = Create(1, 1, &Channel);
    ok_hex(hr, E_ACCESSDENIED);
    CheckLog(__LINE__, "create(7,0,0) ");
    CreateResult = S_OK;

    ProtectionLevel = 0;
    hr = Create(1, 1, &Channel);
    ok_hex(hr, E_INVALIDARG);
    CheckLog(__LINE__, "create(7,0,0) get(18,4) get(38,4) free ");
    ProtectionLevel = WS_PROTECTION_LEVEL_NONE;

    hr = Create(1, 2, &Channel);
    ok_hex(hr, E_INVALIDARG);
    CheckLog(__LINE__, "create(7,0,0) get(18,4) get(38,4) get(5,4) get(6,4) free ");

    hr = Create(0, 2, &Channel);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "create(7,abcd,0) get(18,4) get(38,4) get(5,4) get(6,4) ");
    if (!Channel)
        return;

    Value = 0;
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_CHANNEL_TYPE, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    ok_dec(Value, WS_CHANNEL_TYPE_DUPLEX_SESSION);
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_ENVELOPE_VERSION, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    ok_dec(Value, WS_ENVELOPE_VERSION_SOAP_1_2);
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_ADDRESSING_VERSION, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    ok_dec(Value, WS_ADDRESSING_VERSION_1_0);
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_TRANSFER_MODE, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_PROTECTION_LEVEL, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    ok_dec(Value, WS_PROTECTION_LEVEL_NONE);
    CheckLog(__LINE__, "");
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_STATE, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    ok_hex(Value, 0x1234);
    hr = WsGetChannelProperty(Channel, WS_CHANNEL_PROPERTY_SEND_TIMEOUT, &Value, sizeof(Value), NULL);
    ok_hex(hr, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    hr = WsSetChannelProperty(Channel, WS_CHANNEL_PROPERTY_SEND_TIMEOUT, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "get(8,4) get(13,4) set(13,4) ");
    WsFreeChannel(Channel);
    CheckLog(__LINE__, "free ");
}

static void Test_Calls(void)
{
    static WCHAR Url[] = L"custom://x/y";
    const WS_MESSAGE_DESCRIPTION *Descriptions[] = { &MessageB, &MessageA, &OtherBody };
    const WS_MESSAGE_DESCRIPTION *Any[] = { &AnyAction };
    const WS_MESSAGE_DESCRIPTION *WrongBody[] = { &OtherBody, &MessageA };
    WS_ENDPOINT_ADDRESS Address = { 0 };
    WS_ASYNC_CONTEXT Context;
    WS_CHANNEL *Channel;
    WS_MESSAGE *Message;
    HRESULT hr, Result;
    UINT32 Value;
    ULONG Index;

    hr = Create(1, 1, &Channel);
    ok_hex(hr, S_OK);
    if (!Channel)
        return;
    Log[0] = 0;
    Address.url.chars = Url;
    Address.url.length = ARRAYSIZE(Url) - 1;
    Context.callback = UserDone;
    Context.callbackState = &Result;

    OpenResult = E_ACCESSDENIED;
    hr = WsOpenChannel(Channel, &Address, NULL, NULL);
    ok_hex(hr, E_ACCESSDENIED);
    OpenResult = S_OK;
    hr = WsOpenChannel(Channel, &Address, NULL, NULL);
    ok_hex(hr, S_OK);
    hr = WsOpenChannel(Channel, &Address, &Context, NULL);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "open(custom://x/y,0) open(custom://x/y,0) open(custom://x/y,1) ");

    for (Asynchronous = FALSE; Asynchronous <= TRUE; Asynchronous++)
    {
        winetest_push_context("async %d", Asynchronous);
        hr = WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
        ok_hex(hr, S_OK);
        CheckLog(__LINE__, "");
        Value = 7;
        Result = E_PENDING;
        hr = WsSendMessage(Channel, Message, &MessageA, WS_WRITE_REQUIRED_VALUE, &Value, sizeof(Value),
                           Asynchronous ? &Context : NULL, NULL);
        if (Asynchronous)
        {
            ok_hex(hr, WS_S_ASYNC);
            CheckLog(__LINE__, "writestart(2,1) ");
            Complete();
            CheckLog(__LINE__, "writeend(4,1) ");
            ok_hex(Result, E_PENDING);
            Complete();
            CheckLog(__LINE__, "done ");
            ok_hex(Result, S_OK);
        }
        else
        {
            ok_hex(hr, S_OK);
            CheckLog(__LINE__, "writestart(2,0) writeend(4,0) ");
        }
        ok_dec(MessageState(Message), WS_MESSAGE_STATE_DONE);
        WsFreeMessage(Message);
        Stored[min(StoredSize, sizeof(Stored) - 1)] = 0;
        ok(strstr((char *)Stored, "urn:t/a</a:Action>") != NULL, "No action in %s\n", Stored);
        ok(strstr((char *)Stored, "<a:To") == NULL, "Unexpected address in %s\n", Stored);
        ok(strstr((char *)Stored, ">7</num>") != NULL, "No body in %s\n", Stored);

        WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
        Value = 0;
        Index = 99;
        Result = E_PENDING;
        hr = WsReceiveMessage(Channel, Message, Descriptions, 3, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE,
                              NULL, &Value, sizeof(Value), &Index, Asynchronous ? &Context : NULL, NULL);
        if (Asynchronous)
        {
            ok_hex(hr, WS_S_ASYNC);
            CheckLog(__LINE__, "readstart(1,1) ");
            Complete();
            CheckLog(__LINE__, "readend(1) ");
            Complete();
            CheckLog(__LINE__, "done ");
            ok_hex(Result, S_OK);
        }
        else
        {
            ok_hex(hr, S_OK);
            CheckLog(__LINE__, "readstart(1,0) readend(0) ");
        }
        ok_dec(Value, 7);
        ok_dec(Index, 1);
        ok_dec(MessageState(Message), WS_MESSAGE_STATE_DONE);
        WsFreeMessage(Message);
        winetest_pop_context();
    }
    Asynchronous = FALSE;

    WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    Value = 0;
    hr = WsReceiveMessage(Channel, Message, Any, 1, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE, NULL, &Value,
                          sizeof(Value), NULL, NULL, NULL);
    ok_hex(hr, S_OK);
    ok_dec(Value, 7);
    CheckLog(__LINE__, "readstart(1,0) readend(0) ");
    WsFreeMessage(Message);

    WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    hr = WsReceiveMessage(Channel, Message, Descriptions, 1, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE, NULL,
                          &Value, sizeof(Value), &Index, NULL, NULL);
    ok_hex(hr, WS_E_INVALID_FORMAT);
    CheckLog(__LINE__, "readstart(1,0) abandon ");
    WsFreeMessage(Message);

    WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    hr = WsReceiveMessage(Channel, Message, WrongBody, 2, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE, NULL,
                          &Value, sizeof(Value), &Index, NULL, NULL);
    ok_hex(hr, WS_E_INVALID_FORMAT);
    CheckLog(__LINE__, "readstart(1,0) abandon ");
    WsFreeMessage(Message);

    EndOfSession = TRUE;
    WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    hr = WsReceiveMessage(Channel, Message, Descriptions, 3, WS_RECEIVE_OPTIONAL_MESSAGE, WS_READ_REQUIRED_VALUE, NULL,
                          &Value, sizeof(Value), &Index, NULL, NULL);
    ok_hex(hr, WS_S_END);
    hr = WsReceiveMessage(Channel, Message, Descriptions, 3, WS_RECEIVE_REQUIRED_MESSAGE, WS_READ_REQUIRED_VALUE, NULL,
                          &Value, sizeof(Value), &Index, NULL, NULL);
    ok_hex(hr, WS_E_INVALID_FORMAT);
    CheckLog(__LINE__, "readstart(1,0) readstart(1,0) ");
    WsFreeMessage(Message);
    EndOfSession = FALSE;

    WsCreateMessageForChannel(Channel, NULL, 0, &Message, NULL);
    hr = WsWriteMessageStart(Channel, Message, NULL, NULL);
    ok_hex(hr, WS_E_INVALID_OPERATION);
    CheckLog(__LINE__, "writestart(1,0) ");
    hr = WsReadMessageStart(Channel, Message, NULL, NULL);
    ok_hex(hr, S_OK);
    WsFreeMessage(Message);
    CheckLog(__LINE__, "readstart(1,0) ");

    Asynchronous = TRUE;
    Result = E_PENDING;
    hr = WsShutdownSessionChannel(Channel, &Context, NULL);
    ok_hex(hr, WS_S_ASYNC);
    Complete();
    ok_hex(Result, S_OK);
    CheckLog(__LINE__, "shutdown(1) done ");
    Asynchronous = FALSE;
    hr = WsAbortChannel(Channel, NULL);
    ok_hex(hr, S_OK);
    hr = WsCloseChannel(Channel, NULL, NULL);
    ok_hex(hr, S_OK);
    hr = WsResetChannel(Channel, NULL);
    ok_hex(hr, S_OK);
    WsFreeChannel(Channel);
    CheckLog(__LINE__, "abort close(0) reset free ");
}

static void Test_RequestReply(void)
{
    static const struct
    {
        int Kind;
        BOOL End;
        WS_MESSAGE_DESCRIPTION *Description;
        HRESULT Expected;
        UINT32 Value;
        const char *Calls;
    } Tests[] =
    {
        { REPLY_MATCHING, FALSE, &MessageA, S_OK, 9, "readstart readend " },
        { REPLY_MATCHING, FALSE, &AnyAction, S_OK, 9, "readstart readend " },
        { REPLY_NONE, FALSE, &MessageA, WS_E_INVALID_FORMAT, 9, "readstart readend " },
        { REPLY_WRONG, FALSE, &MessageA, WS_E_INVALID_FORMAT, 9, "readstart readend " },
        { REPLY_MATCHING, FALSE, &MessageB, WS_E_INVALID_FORMAT, 0, "readstart abandon " },
        { REPLY_MATCHING, TRUE, &MessageA, WS_E_INVALID_FORMAT, 0, "readstart " },
    };
    WS_ASYNC_CONTEXT Context;
    WS_MESSAGE *Request, *Reply;
    WS_CHANNEL *Channel;
    HRESULT hr, Result;
    UINT32 Value, Answer;
    unsigned int i;

    hr = Create(1, 1, &Channel);
    ok_hex(hr, S_OK);
    if (!Channel)
        return;
    Log[0] = 0;
    Context.callback = UserDone;
    Context.callbackState = &Result;

    for (i = 0; i < 2 * ARRAYSIZE(Tests); i++)
    {
        unsigned int Test = i / 2;

        Asynchronous = i & 1;
        winetest_push_context("reply %u async %d", Test, Asynchronous);
        ReplyKind = Tests[Test].Kind;
        EndOfSession = Tests[Test].End;
        WsCreateMessageForChannel(Channel, NULL, 0, &Request, NULL);
        WsCreateMessageForChannel(Channel, NULL, 0, &Reply, NULL);
        Value = 9;
        Answer = 0;
        Result = E_PENDING;
        hr = WsRequestReply(Channel, Request, &MessageA, WS_WRITE_REQUIRED_VALUE, &Value, sizeof(Value), Reply,
                            Tests[Test].Description, WS_READ_REQUIRED_VALUE, NULL, &Answer, sizeof(Answer),
                            Asynchronous ? &Context : NULL, NULL);
        if (Asynchronous)
        {
            ok_hex(hr, WS_S_ASYNC);
            while (Pending.callback)
                Complete();
            hr = Result;
        }
        ok_hex(hr, Tests[Test].Expected);
        ok_dec(Answer, Tests[Test].Value);
        CheckCalls(__LINE__, Tests[Test].Calls);
        WsFreeMessage(Reply);
        WsFreeMessage(Request);
        winetest_pop_context();
    }
    ReplyKind = REPLY_NONE;
    EndOfSession = FALSE;
    Asynchronous = FALSE;

    ReplyKind = REPLY_UNRELATED;
    WsCreateMessageForChannel(Channel, NULL, 0, &Request, NULL);
    WsCreateMessageForChannel(Channel, NULL, 0, &Reply, NULL);
    WsInitializeMessage(Request, WS_REQUEST_MESSAGE, NULL, NULL);
    Value = 11;
    hr = WsSendReplyMessage(Channel, Reply, &MessageB, WS_WRITE_REQUIRED_VALUE, &Value, sizeof(Value), Request, NULL,
                            NULL);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "writestart(2,0) writeend(4,0) ");
    Stored[min(StoredSize, sizeof(Stored) - 1)] = 0;
    ok(strstr((char *)Stored, "RelatesTo") != NULL, "No relation in %s\n", Stored);
    ok(strstr((char *)Stored, "MessageID") == NULL, "Unexpected identifier in %s\n", Stored);
    WsFreeMessage(Reply);
    WsFreeMessage(Request);
    ReplyKind = REPLY_NONE;
    WsFreeChannel(Channel);
    CheckLog(__LINE__, "free ");
}

static HRESULT CALLBACK CreateListenerCallback(WS_CHANNEL_TYPE Type, const void *Parameters, ULONG Size, void **Self,
                                               WS_ERROR *Error)
{
    Note("lcreate(%x,%lu) ", Type, Size);
    *Self = &Instance;
    return S_OK;
}

static void CALLBACK FreeListenerCallback(void *Self)
{
    CheckInstance(Self);
    Note("lfree ");
}

static HRESULT CALLBACK ResetListenerCallback(void *Self, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lreset ");
    return S_OK;
}

static HRESULT CALLBACK OpenListenerCallback(void *Self, const WS_STRING *Url, const WS_ASYNC_CONTEXT *Context,
                                             WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lopen(%.*ls) ", (int)Url->length, Url->chars);
    return S_OK;
}

static HRESULT CALLBACK CloseListenerCallback(void *Self, const WS_ASYNC_CONTEXT *Context, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lclose ");
    return S_OK;
}

static HRESULT CALLBACK AbortListenerCallback(void *Self, WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("labort ");
    return S_OK;
}

static HRESULT CALLBACK GetListenerCallback(void *Self, WS_LISTENER_PROPERTY_ID Id, void *Value, ULONG Size,
                                            WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lget(%d) ", Id);
    return S_OK;
}

static HRESULT CALLBACK SetListenerCallback(void *Self, WS_LISTENER_PROPERTY_ID Id, const void *Value, ULONG Size,
                                            WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lset(%d) ", Id);
    return S_OK;
}

static HRESULT CALLBACK CreateForListenerCallback(void *Self, const void *Parameters, ULONG Size, void **ChannelSelf,
                                                  WS_ERROR *Error)
{
    CheckInstance(Self);
    Note("lchannel(%lu) ", Size);
    *ChannelSelf = &Instance;
    return S_OK;
}

static HRESULT CALLBACK AcceptCallback(void *Self, void *ChannelSelf, const WS_ASYNC_CONTEXT *Context, WS_ERROR *Error)
{
    CheckInstance(Self);
    CheckInstance(ChannelSelf);
    Note("laccept ");
    return S_OK;
}

static void Test_Listener(void)
{
    static const WS_CUSTOM_LISTENER_CALLBACKS ListenerCallbacks =
    {
        CreateListenerCallback, FreeListenerCallback, ResetListenerCallback, OpenListenerCallback,
        CloseListenerCallback, AbortListenerCallback, GetListenerCallback, SetListenerCallback,
        CreateForListenerCallback, AcceptCallback
    };
    static WCHAR Text[] = L"custom://ab";
    WS_LISTENER_PROPERTY Property =
        { WS_LISTENER_PROPERTY_CUSTOM_LISTENER_CALLBACKS, (void *)&ListenerCallbacks, sizeof(ListenerCallbacks) };
    WS_CHANNEL_PROPERTY ChannelProperty =
        { WS_CHANNEL_PROPERTY_CUSTOM_CHANNEL_CALLBACKS, (void *)&Callbacks, sizeof(Callbacks) };
    WS_STRING Url = { ARRAYSIZE(Text) - 1, Text };
    WS_LISTENER *Listener = NULL;
    WS_CHANNEL *Channel = NULL;
    ULONG Value = 0;
    HRESULT hr;

    hr = WsCreateListener(WS_CHANNEL_TYPE_DUPLEX_SESSION, WS_CUSTOM_CHANNEL_BINDING, NULL, 0, NULL, &Listener, NULL);
    ok_hex(hr, E_INVALIDARG);
    hr = WsCreateListener(WS_CHANNEL_TYPE_DUPLEX_SESSION, WS_CUSTOM_CHANNEL_BINDING, &Property, 1, NULL, &Listener,
                          NULL);
    ok_hex(hr, S_OK);
    if (hr != S_OK)
        return;
    hr = WsOpenListener(Listener, &Url, NULL, NULL);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "lcreate(7,0) lopen(custom://ab) ");

    hr = WsCreateChannelForListener(Listener, NULL, 0, &Channel, NULL);
    ok_hex(hr, E_INVALIDARG);
    CheckLog(__LINE__, "");
    hr = WsCreateChannelForListener(Listener, &ChannelProperty, 1, &Channel, NULL);
    ok_hex(hr, S_OK);
    CheckLog(__LINE__, "lchannel(0) get(18,4) get(38,4) get(5,4) get(6,4) ");
    hr = WsAcceptChannel(Listener, Channel, NULL, NULL);
    ok_hex(hr, S_OK);
    WsFreeChannel(Channel);
    CheckLog(__LINE__, "laccept free ");

    hr = WsGetListenerProperty(Listener, WS_LISTENER_PROPERTY_STATE, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    hr = WsSetListenerProperty(Listener, WS_LISTENER_PROPERTY_CONNECT_TIMEOUT, &Value, sizeof(Value), NULL);
    ok_hex(hr, S_OK);
    hr = WsCloseListener(Listener, NULL, NULL);
    ok_hex(hr, S_OK);
    hr = WsResetListener(Listener, NULL);
    ok_hex(hr, S_OK);
    WsFreeListener(Listener);
    CheckLog(__LINE__, "lget(2) lset(6) lclose lreset lfree ");
}

START_TEST(CustomChannel)
{
    HRESULT hr;

    setvbuf(stdout, NULL, _IONBF, 0);
    ProtectionLevel = WS_PROTECTION_LEVEL_NONE;
    hr = WsCreateWriter(NULL, 0, &Writer, NULL);
    ok_hex(hr, S_OK);
    hr = WsCreateReader(NULL, 0, &Reader, NULL);
    ok_hex(hr, S_OK);
    Test_Create();
    Test_Calls();
    Test_RequestReply();
    Test_Listener();
    WsFreeReader(Reader);
    WsFreeWriter(Writer);
}
