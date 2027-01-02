/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An asynchronous request that fails before it reaches the network reports exactly one error
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/winhttp/request.c"
#include <hostcheck.h>

#define CONTEXT ((DWORD_PTR)0x1234)
#define PREVIOUS_CONTEXT ((DWORD_PTR)0x5678)
#define COOKIE_ERROR 0xE0000001

static const char Reply[] = "HTTP/1.1 302 Found\r\nLocation: /next\r\nContent-Length: 0\r\n\r\n";

static struct session Session;
static struct connect Connect;
static struct request Request;
static struct netconn Connection;
static ULONG Errors, Completions, ReplyOffset, Submits;
static DWORD_PTR ErrorApi, ErrorContext;
static DWORD Error, CookieError, LastError;
static BOOL RandomWorks, PoolWorks;
static PTP_SIMPLE_CALLBACK Worker;
static PVOID WorkerContext;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbgstr_wn(const WCHAR *String, int Length) { return ""; }
const char *wine_dbgstr_an(const char *String, int Length) { return ""; }

/* The host's own functions take 32-bit characters */
wchar_t *TestDuplicate(const wchar_t *String)
{
    size_t Size = (wcslen(String) + 1) * sizeof(*String);

    return memcpy(malloc(Size), String, Size);
}

unsigned long TestToUlong(const wchar_t *String, wchar_t **End, int Base)
{
    unsigned long Value = 0;

    while (*String >= '0' && *String <= '9')
        Value = Value * 10 + (*String++ - '0');
    if (End)
        *End = (wchar_t *)String;
    return Value;
}

long TestToLong(const wchar_t *String, wchar_t **End, int Base) { return TestToUlong(String, End, Base); }

int WINAPI lstrlenW(LPCWSTR String) { return (int)wcslen(String); }

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    return memcpy(Target, Source, (wcslen(Source) + 1) * sizeof(*Source));
}

struct object_header *addref_object(struct object_header *Header)
{
    ++Header->refs;
    return Header;
}

void release_object(struct object_header *Header) { --Header->refs; }
struct object_header *grab_object(HINTERNET Handle) { return addref_object((struct object_header *)Handle); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
DWORD WINAPI GetLastError(void) { return ERROR_SUCCESS; }
VOID WINAPI SetLastError(DWORD NewError) { LastError = NewError; }

BOOL WINAPI TrySubmitThreadpoolCallback(PTP_SIMPLE_CALLBACK Function, PVOID Context, PTP_CALLBACK_ENVIRON Environment)
{
    ++Submits;
    Worker = Function;
    WorkerContext = Context;
    return PoolWorks;
}

BOOLEAN WINAPI SystemFunction036(PVOID Buffer, ULONG Length)
{
    memset(Buffer, 0, Length);
    return RandomWorks;
}

void send_callback(struct object_header *Header, DWORD Status, void *Information, DWORD Length)
{
    if (Status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
    {
        ErrorApi = ((WINHTTP_ASYNC_RESULT *)Information)->dwResult;
        Error = ((WINHTTP_ASYNC_RESULT *)Information)->dwError;
        ErrorContext = Header->context;
        ++Errors;
    }
    if (Status == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE || Status == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE)
        ++Completions;
}

DWORD add_cookie_headers(struct request *CookieRequest) { return CookieError; }

#undef netconn_recv
DWORD netconn_recv(struct netconn *Conn, void *Buffer, size_t Length, int Flags, int *Received)
{
    size_t Left = sizeof(Reply) - 1 - ReplyOffset;

    *Received = (int)min(Length, Left);
    memcpy(Buffer, Reply + ReplyOffset, *Received);
    ReplyOffset += *Received;
    return ERROR_SUCCESS;
}

DWORD netconn_set_timeout(struct netconn *Conn, BOOL Send, int Timeout) { return ERROR_SUCCESS; }
void netconn_release(struct netconn *Conn) { }
BOOL netconn_is_valid(struct netconn *Conn) { return Conn != NULL; }
BOOL netconn_is_alive(struct netconn *Conn) { return TRUE; }
BOOL WINAPI WinHttpCrackUrl(LPCWSTR Url, DWORD Length, DWORD Flags, LPURL_COMPONENTSW Components) { return FALSE; }

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, int SourceLength, LPWSTR Target, int TargetLength)
{
    int i, Length = SourceLength < 0 ? (int)strlen(Source) + 1 : SourceLength;

    for (i = 0; Target && i < Length && i < TargetLength; i++)
        Target[i] = (BYTE)Source[i];
    return Length;
}

static void Prepare(void)
{
    static WCHAR Host[] = L"host", Verb[] = L"GET";

    memset(&Request, 0, sizeof(Request));
    Request.hdr.type = WINHTTP_HANDLE_TYPE_REQUEST;
    Request.hdr.context = PREVIOUS_CONTEXT;
    Session.hdr.refs = Connect.hdr.refs = Request.hdr.refs = 1;
    Connect.session = &Session;
    Connect.hdr.flags = WINHTTP_FLAG_ASYNC;
    Connect.hostname = Host;
    Connect.hostport = 80;
    Request.connect = &Connect;
    Request.verb = Verb;
    Request.path = wcsdup(L"/first");
    Request.max_redirects = 10;
    Request.hdr.redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    Request.netconn_stream.data_stream.vtbl = &netconn_stream_vtbl;
    Request.data_stream = &Request.netconn_stream.data_stream;
    list_init(&Request.queue.queued_tasks);
    Errors = Completions = ReplyOffset = Submits = 0;
    ErrorApi = ErrorContext = Error = CookieError = 0;
    LastError = ERROR_SUCCESS;
    RandomWorks = PoolWorks = TRUE;
}

static void CheckError(DWORD_PTR Api, DWORD Expected)
{
    HOST_CHECK(Errors == 1);
    HOST_CHECK(Completions == 0);
    HOST_CHECK(ErrorApi == Api);
    HOST_CHECK(Error == Expected);
    HOST_CHECK(ErrorContext == CONTEXT);
    HOST_CHECK(Request.hdr.refs == 1);
}

static void SendFromWorker(void)
{
    HOST_CHECK(WinHttpSendRequest(&Request, L"X-First: 1", -1, NULL, 0, 0, CONTEXT));
    HOST_CHECK(LastError == ERROR_SUCCESS);
    HOST_CHECK(Submits == 1);
    HOST_CHECK(Errors == 0 && Completions == 0);
    Worker(NULL, WorkerContext);
    HOST_CHECK(list_empty(&Request.queue.queued_tasks));
}

int main(void)
{
    Prepare();
    HOST_CHECK(send_request(&Request, L"abc", 3, NULL, 0, 0, CONTEXT, TRUE) == ERROR_INVALID_PARAMETER);
    CheckError(API_SEND_REQUEST, ERROR_INVALID_PARAMETER);

    Prepare();
    CookieError = COOKIE_ERROR;
    SendFromWorker();
    CheckError(API_SEND_REQUEST, COOKIE_ERROR);

    Prepare();
    Request.flags = REQUEST_FLAG_WEBSOCKET_UPGRADE;
    Request.websocket_set_send_buffer_size = MIN_WEBSOCKET_SEND_BUFFER_SIZE;
    RandomWorks = FALSE;
    SendFromWorker();
    CheckError(API_SEND_REQUEST, ERROR_OUTOFMEMORY);

    Prepare();
    Request.hdr.context = CONTEXT;
    Request.hdr.disable_flags = WINHTTP_DISABLE_COOKIES;
    Request.netconn = &Connection;
    Request.state = REQUEST_STATE_REQUEST_SENT;
    PoolWorks = FALSE;
    HOST_CHECK(receive_response(&Request) == ERROR_SUCCESS);
    HOST_CHECK(Submits == 1);
    HOST_CHECK(Request.redirect_count == 1);
    HOST_CHECK(list_empty(&Request.queue.queued_tasks));
    CheckError(API_RECEIVE_RESPONSE, ERROR_OUTOFMEMORY);

    Prepare();
    Request.hdr.context = CONTEXT;
    Request.hdr.disable_flags = WINHTTP_DISABLE_COOKIES;
    Request.netconn = &Connection;
    Request.state = REQUEST_STATE_REQUEST_SENT;
    HOST_CHECK(receive_response(&Request) == ERROR_SUCCESS);
    HOST_CHECK(Submits == 1);
    HOST_CHECK(!list_empty(&Request.queue.queued_tasks));
    HOST_CHECK(Errors == 0 && Completions == 0);
    HOST_CHECK(Request.hdr.refs == 2);
    return HOST_CHECK_DONE();
}
