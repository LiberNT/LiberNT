/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Mock BITS failures around the production Setup download function
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

typedef int32_t HRESULT;
typedef uint32_t DWORD;
typedef uint32_t ULONG;
typedef uint64_t UINT64;
typedef uintptr_t WPARAM;
typedef void *PVOID;
typedef const char *PCWSTR;
typedef int GUID, IBackgroundCopyManager, IBackgroundCopyJob, IBackgroundCopyError;
typedef int BG_ERROR_CONTEXT;
typedef struct { const char *Name, *Url; } OOBE_APP, *POOBE_APP;
typedef struct { void *hwndProgress; } OOBE_PROGRESS, *POOBE_PROGRESS;
typedef void *PPKGQ_QUEUE;
typedef struct { UINT64 BytesTotal, BytesTransferred; } BG_JOB_PROGRESS;
typedef enum {
    BG_JOB_STATE_QUEUED, BG_JOB_STATE_TRANSFERRED, BG_JOB_STATE_ERROR,
    BG_JOB_STATE_CANCELLED, BG_JOB_STATE_TRANSIENT_ERROR
} BG_JOB_STATE;

#define _In_
#define S_OK ((HRESULT)0)
#define E_FAIL ((HRESULT)0x80004005)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define HRESULT_FROM_WIN32(code) ((HRESULT)(0x80070000u | (code)))
#define CLSCTX_LOCAL_SERVER 0
#define BG_JOB_TYPE_DOWNLOAD 0
#define BG_SIZE_UNKNOWN UINT64_MAX
#define APP_RETRY_DELAY 1
#define APP_NO_PROGRESS_TIMEOUT 1000
#define APP_POLL_INTERVAL 1
#define ERROR_TIMEOUT 1460
#define ERROR_CANCELLED 1223
#define PkgqIsCancelled(queue) ((void)(queue), 0)
#define PkgqReportProgress(queue, index, value) ((void)(queue), (void)(index), (void)(value))
#define min(left, right) ((left) < (right) ? (left) : (right))
#define PBM_SETRANGE32 0
#define PBM_SETPOS 1
#define DPRINT1(...) ((void)0)
#define SendMessageW(a, b, c, d) ((void)(a), (void)(b), (void)(c), (void)(d))

static GUID CLSID_BackgroundCopyManager, IID_IBackgroundCopyManager;
static IBackgroundCopyManager ManagerObject;
static IBackgroundCopyJob JobObject;
static HRESULT StateResult, CompleteResult;
static BG_JOB_STATE JobState;
static unsigned ManagerReleases, JobReleases, Completions, Cancellations;

static HRESULT CreateManager(const GUID *Class, void *Outer, int Context,
                             const GUID *Interface, void **Object)
{
    (void)Class; (void)Outer; (void)Context; (void)Interface;
    *Object = &ManagerObject;
    return S_OK;
}
#define CoCreateInstance CreateManager

static HRESULT CreateJob(IBackgroundCopyManager *Manager, const char *Name,
                         int Type, GUID *Id, IBackgroundCopyJob **Job)
{
    (void)Name; (void)Type; (void)Id;
    assert(Manager == &ManagerObject);
    *Job = &JobObject;
    return S_OK;
}
#define IBackgroundCopyManager_CreateJob CreateJob
#define IBackgroundCopyManager_Release(p) ((void)(p), ++ManagerReleases)
#define IBackgroundCopyJob_Release(p) ((void)(p), ++JobReleases)
#define IBackgroundCopyJob_AddFile(p, url, path) ((void)(p), (void)(url), (void)(path), S_OK)
#define IBackgroundCopyJob_SetMinimumRetryDelay(p, n) ((void)(p), (void)(n), S_OK)
#define IBackgroundCopyJob_SetNoProgressTimeout(p, n) ((void)(p), (void)(n), S_OK)
#define IBackgroundCopyJob_Resume(p) ((void)(p), S_OK)
#define IBackgroundCopyJob_GetProgress(p, progress) ((void)(p), (void)(progress), E_FAIL)
#define IBackgroundCopyJob_GetError(p, error) ((void)(p), (void)(error), E_FAIL)
#define IBackgroundCopyError_GetError(p, context, error) ((void)(p), (void)(context), *(error) = E_FAIL)
#define IBackgroundCopyError_Release(p) ((void)(p))
#define IBackgroundCopyJob_Complete(p) ((void)(p), ++Completions, CompleteResult)
static HRESULT Cancel(IBackgroundCopyJob *Job)
{
    assert(Job == &JobObject);
    ++Cancellations;
    return S_OK;
}
#define IBackgroundCopyJob_Cancel Cancel

static HRESULT GetState(IBackgroundCopyJob *Job, BG_JOB_STATE *State)
{
    assert(Job == &JobObject);
    *State = JobState;
    return StateResult;
}
#define IBackgroundCopyJob_GetState GetState
static DWORD GetTickCount(void) { return 0; }
static void Sleep(DWORD Milliseconds) { (void)Milliseconds; assert(0); }

#include "download-under-test.inc"

int main(void)
{
    const HRESULT Failures[] = {(HRESULT)0x800706ba, (HRESULT)0x80070005};
    OOBE_APP App = {"component", "https://example.invalid/component"};
    OOBE_PROGRESS Progress = {0};
    unsigned Index, FailuresSeen = 0;
    for (Index = 0; Index < sizeof(Failures) / sizeof(Failures[0]) + 2; ++Index) {
        HRESULT Expected, Result;
        ManagerReleases = JobReleases = Completions = Cancellations = 0;
        JobState = BG_JOB_STATE_TRANSFERRED;
        StateResult = Index < 2 ? Failures[Index] : S_OK;
        CompleteResult = Index == 3 ? Failures[1] : S_OK;
        Expected = FAILED(StateResult) ? StateResult : CompleteResult;
        Result = DownloadFile(&App, "component.tmp", &Progress, 0);
        if (Result != Expected) {
            fprintf(stderr, "DownloadFile returned %08x, expected %08x\n",
                    (unsigned)Result, (unsigned)Expected);
            ++FailuresSeen;
        }
        assert(ManagerReleases == 1 && JobReleases == 1 && Cancellations == 0);
        assert(Completions == (unsigned)SUCCEEDED(StateResult));
    }
    return FailuresSeen != 0;
}
