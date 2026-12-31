/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two calls on one TLS session never run inside mbed TLS at once, calls on two sessions may
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include "dll/win32/secur32/schannel_mbedtls.c"
#include <hostcheck.h>

#define RECORD_SIZE 8
#define NO_OWNER -1

typedef struct _CALL
{
    enum schan_funcs Function;
    MBEDTLS_SESSION *Session;
    BYTE Fill;
    BYTE Record[RECORD_SIZE];
    BYTE Data[RECORD_SIZE];
    NTSTATUS Status;
    BOOL Blocked;
    BOOL Finished;
} CALL;

static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static CALL Calls[2];
static MBEDTLS_SESSION Sessions[2];
static const mbedtls_ssl_context *Inside[2];
static PSRWLOCK Held[2];
static BOOL SecondStarted;
static int Overlaps;
static __thread int Self = NO_OWNER;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    pthread_mutex_lock(&Mutex);
    HOST_CHECK_MSG(Self != NO_OWNER && !Held[Self], "a call takes a second lock");
    while (Held[!Self] == Lock)
    {
        Calls[Self].Blocked = TRUE;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &Mutex);
    }
    Held[Self] = Lock;
    pthread_mutex_unlock(&Mutex);
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    pthread_mutex_lock(&Mutex);
    HOST_CHECK_MSG(Held[Self] == Lock, "a call releases a lock it does not hold");
    Held[Self] = NULL;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
}

/* The first call stops here until the second one has finished or waits for a lock */
static void EnterSsl(const mbedtls_ssl_context *Ssl)
{
    pthread_mutex_lock(&Mutex);
    if (Inside[!Self] == Ssl)
        Overlaps++;
    Inside[Self] = Ssl;
    if (Self == 0 && !SecondStarted)
    {
        SecondStarted = TRUE;
        pthread_cond_broadcast(&Changed);
        while (!Calls[1].Blocked && !Calls[1].Finished)
            pthread_cond_wait(&Changed, &Mutex);
    }
    pthread_mutex_unlock(&Mutex);
}

static void LeaveSsl(void)
{
    pthread_mutex_lock(&Mutex);
    Inside[Self] = NULL;
    pthread_mutex_unlock(&Mutex);
}

static int Transfer(mbedtls_ssl_context *Ssl, BYTE *Data, size_t Length, BOOL Write)
{
    MBEDTLS_SESSION *Session = CONTAINING_RECORD(Ssl, MBEDTLS_SESSION, ssl);
    struct schan_transport *Own = Session->transport;
    int Ret = MBEDTLS_ERR_SSL_INTERNAL_ERROR;

    EnterSsl(Ssl);
    if (Session->transport == Own)
        Ret = Write ? schan_push_adapter(Session, Data, Length) : schan_pull_adapter(Session, Data, Length);
    LeaveSsl();
    return Ret;
}

int mbedtls_ssl_write(mbedtls_ssl_context *ssl, const unsigned char *buf, size_t len)
{
    return Transfer(ssl, (BYTE *)buf, len, TRUE);
}

int mbedtls_ssl_read(mbedtls_ssl_context *ssl, unsigned char *buf, size_t len)
{
    return Transfer(ssl, buf, len, FALSE);
}

int mbedtls_ssl_handshake(mbedtls_ssl_context *ssl)
{
    BYTE Flight[RECORD_SIZE];
    int Ret;

    memset(Flight, Calls[Self].Fill, sizeof(Flight));
    Ret = Transfer(ssl, Flight, sizeof(Flight), TRUE);
    return Ret == sizeof(Flight) ? 0 : Ret;
}

int mbedtls_ssl_get_max_out_record_payload(const mbedtls_ssl_context *ssl)
{
    EnterSsl(ssl);
    LeaveSsl();
    return 1234;
}

const char *mbedtls_ssl_get_version(const mbedtls_ssl_context *ssl)
{
    return "";
}

const char *mbedtls_ssl_get_ciphersuite(const mbedtls_ssl_context *ssl)
{
    return "";
}

static NTSTATUS Invoke(CALL *Call)
{
    schan_session Session = (ULONG_PTR)Call->Session;
    SecBuffer Buffer = { RECORD_SIZE, SECBUFFER_TOKEN, Call->Record };
    SecBufferDesc Desc = { SECBUFFER_VERSION, 1, &Buffer };
    ULONG Offset = 0, InputOffset = 0, Length = RECORD_SIZE;
    int Index = -1;
    struct send_params Send = { Session, &Desc, Call->Data, RECORD_SIZE, &Index, &Offset };
    struct recv_params Receive = { Session, &Desc, RECORD_SIZE, Call->Data, &Length };
    struct handshake_params Handshake = { Session, NULL, 0, &Desc, &InputOffset, &Index, &Offset };
    struct session_params Query = { Session };

    switch (Call->Function)
    {
        case unix_send: return schan_backend_call(unix_send, &Send);
        case unix_recv: return schan_backend_call(unix_recv, &Receive);
        case unix_handshake: return schan_backend_call(unix_handshake, &Handshake);
        default: return schan_backend_call(Call->Function, &Query);
    }
}

static PVOID Thread(PVOID Argument)
{
    CALL *Call = Argument;

    Self = (int)(Call - Calls);
    if (Self == 1)
    {
        pthread_mutex_lock(&Mutex);
        while (!SecondStarted)
            pthread_cond_wait(&Changed, &Mutex);
        pthread_mutex_unlock(&Mutex);
    }
    Call->Status = Invoke(Call);
    pthread_mutex_lock(&Mutex);
    Call->Finished = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
    return NULL;
}

static void CheckCall(const char *Name, const CALL *Call)
{
    NTSTATUS Expected = Call->Function == unix_get_max_message_size ? 1234 : SEC_E_OK;
    BYTE Filled[RECORD_SIZE];

    HOST_CHECK_MSG(Call->Status == Expected, "%s: call %d returned %#x", Name, (int)(Call - Calls), (unsigned)Call->Status);
    memset(Filled, Call->Fill, sizeof(Filled));
    if (Call->Function != unix_get_max_message_size)
        HOST_CHECK_MSG(!memcmp(Call->Function == unix_recv ? Call->Data : Call->Record, Filled, sizeof(Filled)),
                       "%s: call %d has other data", Name, (int)(Call - Calls));
}

static void Race(const char *Name, enum schan_funcs First, enum schan_funcs Second, BOOL SameSession)
{
    pthread_t Threads[2];
    int i;

    memset(Calls, 0, sizeof(Calls));
    memset(Sessions, 0, sizeof(Sessions));
    SecondStarted = FALSE;
    Overlaps = 0;
    for (i = 0; i < 2; i++)
    {
        Calls[i].Function = i ? Second : First;
        Calls[i].Session = &Sessions[SameSession ? 0 : i];
        Calls[i].Fill = 0xa0 + i;
        memset(Calls[i].Function == unix_recv ? Calls[i].Record : Calls[i].Data, Calls[i].Fill, RECORD_SIZE);
    }
    for (i = 0; i < 2; i++)
        pthread_create(&Threads[i], NULL, Thread, &Calls[i]);
    for (i = 0; i < 2; i++)
        pthread_join(Threads[i], NULL);

    HOST_CHECK_MSG(Overlaps == 0, "%s: both calls were inside mbed TLS on one session", Name);
    HOST_CHECK_MSG(Calls[1].Blocked == SameSession, "%s: the second call %s", Name, Calls[1].Blocked ? "waited" : "did not wait");
    HOST_CHECK_MSG(!Held[0] && !Held[1], "%s: a lock is still held", Name);
    HOST_CHECK_MSG(!Sessions[0].transport && !Sessions[1].transport, "%s: a transport is still set", Name);
    CheckCall(Name, &Calls[0]);
    CheckCall(Name, &Calls[1]);
}

int main(void)
{
    Race("receive inside send", unix_send, unix_recv, TRUE);
    Race("send inside receive", unix_recv, unix_send, TRUE);
    Race("send inside handshake", unix_handshake, unix_send, TRUE);
    Race("handshake inside receive", unix_recv, unix_handshake, TRUE);
    Race("query inside handshake", unix_handshake, unix_get_max_message_size, TRUE);
    Race("receive during send on another session", unix_send, unix_recv, FALSE);
    return HOST_CHECK_DONE();
}
