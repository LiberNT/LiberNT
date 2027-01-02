/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A read that completes after its job was cancelled writes only to memory the transfer still owns
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/qmgr/file.c"
#include <hostcheck.h>

#define SESSION ((HINTERNET)1)
#define CONNECTION ((HINTERNET)2)
#define REQUEST ((HINTERNET)3)

BackgroundCopyManagerImpl globalMgr;
static BackgroundCopyJobImpl Job;
static WINHTTP_STATUS_CALLBACK Callback;
static DWORD_PTR Context;
static DWORD CallbackFlags, PendingSize;
static void *PendingBuffer;
static ULONG Reads, JobReferences;

static ULONG WINAPI JobAddRef(IBackgroundCopyJob4 *Interface) { return ++JobReferences; }
static ULONG WINAPI JobRelease(IBackgroundCopyJob4 *Interface) { return --JobReferences; }
static IBackgroundCopyJob4Vtbl JobVtbl = { .AddRef = JobAddRef, .Release = JobRelease };

BOOL transitionJobState(BackgroundCopyJobImpl *job, BG_JOB_STATE from, BG_JOB_STATE to)
{
    if (job->state != from)
        return FALSE;
    job->state = to;
    return TRUE;
}

/* The file of the job is opened as its owner (owner.c) */
HRESULT impersonate_job_owner(BackgroundCopyJobImpl *job) { return S_OK; }
void stop_impersonation(void) { }
void notify_job(BackgroundCopyJobImpl *job, ULONG event) { }
void notify_job_state(BackgroundCopyJobImpl *job, BG_JOB_STATE state) { }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetLastError(void) { return ERROR_SUCCESS; }
VOID WINAPI SetLastError(DWORD Error) { }
ULONGLONG WINAPI GetTickCount64(void) { return 0; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    return &Job;
}

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    return PendingBuffer ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
}

HINTERNET WINAPI WinHttpOpen(LPCWSTR Agent, DWORD Access, LPCWSTR Proxy, LPCWSTR Bypass, DWORD Flags)
{
    HOST_CHECK(Flags & WINHTTP_FLAG_ASYNC);
    return SESSION;
}

HINTERNET WINAPI WinHttpConnect(HINTERNET Session, LPCWSTR Server, INTERNET_PORT Port, DWORD Reserved)
{
    return CONNECTION;
}

HINTERNET WINAPI WinHttpOpenRequest(HINTERNET Connect, LPCWSTR Verb, LPCWSTR Path, LPCWSTR Version, LPCWSTR Referrer,
                                    LPCWSTR *Types, DWORD Flags)
{
    return REQUEST;
}

WINHTTP_STATUS_CALLBACK WINAPI WinHttpSetStatusCallback(HINTERNET Handle, WINHTTP_STATUS_CALLBACK Function, DWORD Flags,
                                                        DWORD_PTR Reserved)
{
    Callback = Function;
    CallbackFlags = Flags;
    return NULL;
}

BOOL WINAPI WinHttpSetOption(HINTERNET Handle, DWORD Option, LPVOID Buffer, DWORD Length)
{
    HOST_CHECK(Option == WINHTTP_OPTION_CONTEXT_VALUE && Length == sizeof(Context));
    Context = *(DWORD_PTR *)Buffer;
    return TRUE;
}

BOOL WINAPI WinHttpSendRequest(HINTERNET Request, LPCWSTR Headers, DWORD HeadersLength, LPVOID Optional,
                               DWORD OptionalLength, DWORD Total, DWORD_PTR RequestContext)
{
    Context = RequestContext;
    return TRUE;
}

BOOL WINAPI WinHttpReceiveResponse(HINTERNET Request, LPVOID Reserved) { return TRUE; }
BOOL WINAPI WinHttpCloseHandle(HINTERNET Handle) { return TRUE; }

BOOL WINAPI WinHttpReadData(HINTERNET Request, LPVOID Buffer, DWORD Size, LPDWORD Read)
{
    ++Reads;
    PendingBuffer = Buffer;
    PendingSize = Size;
    return TRUE;
}

static __attribute__((noinline)) void CompletePendingRead(void)
{
    volatile BYTE Stack[65536];
    ULONG i, Overwritten = 0;

    for (i = 0; i < sizeof(Stack); i++)
        Stack[i] = 0;
    memset(PendingBuffer, 0xAA, PendingSize);
    for (i = 0; i < sizeof(Stack); i++)
        Overwritten += Stack[i] != 0;
    HOST_CHECK(Overwritten == 0);
}

int main(void)
{
    static WCHAR Remote[] = L"http://host/file", Local[] = L"C:\\file", Host[] = L"host", Path[] = L"/file";
    URL_COMPONENTSW Url = { .nScheme = INTERNET_SCHEME_HTTP, .lpszHostName = Host, .lpszUrlPath = Path };
    BackgroundCopyFileImpl File = { .info = { Remote, Local }, .owner = &Job, .ref = 1 };
    HINTERNET Request = REQUEST;
    LONG References;

    File.IBackgroundCopyFile2_iface.lpVtbl = &BackgroundCopyFile2Vtbl;
    Job.IBackgroundCopyJob4_iface.lpVtbl = &JobVtbl;
    Job.state = BG_JOB_STATE_CONNECTING; /* processFile has claimed the job */
    JobReferences = 1;

    HOST_CHECK(!transfer_file_http(&File, &Url, Local));
    HOST_CHECK(Reads == 1);
    HOST_CHECK(Job.state == BG_JOB_STATE_CANCELLED);

    CompletePendingRead();
    HOST_CHECK(CallbackFlags & WINHTTP_CALLBACK_FLAG_HANDLES);
    References = File.ref;
    Callback(REQUEST, Context, WINHTTP_CALLBACK_STATUS_READ_COMPLETE, PendingBuffer, PendingSize);
    HOST_CHECK(File.ref == References);
    Callback(REQUEST, Context, WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING, &Request, sizeof(Request));
    HOST_CHECK(File.ref == References - 1);
    HOST_CHECK(Job.state == BG_JOB_STATE_CANCELLED);
    HOST_CHECK(JobReferences == 1);
    return HOST_CHECK_DONE();
}
