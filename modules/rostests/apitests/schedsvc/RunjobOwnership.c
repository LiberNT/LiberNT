/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Running-job allocation ownership tests for the scheduler service
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <ntstatus.h>

#include "wine/list.h"
#include "atsvc.h"
#include "mstask.h"
#include "schedsvc_private.h"

/*
 * wine/debug.h cannot be combined with the test framework, so the logging
 * macros the production source uses become no-ops and the channel macro is
 * pre-defined; debugstr_w only survives inside discarded macro arguments.
 */
#define __WINE_DEBUG_H
#define WINE_DEFAULT_DEBUG_CHANNEL(channel)
static __inline void csa3_logsink(const char *fmt, ...)
{
    (void)fmt;
}
#define TRACE(...) csa3_logsink(__VA_ARGS__)
#define WARN(...) csa3_logsink(__VA_ARGS__)
#define FIXME(...) csa3_logsink(__VA_ARGS__)
#define ERR(...) csa3_logsink(__VA_ARGS__)
#define debugstr_w(x) ""

/*
 * The harness counts CRT allocations, controls process creation and exit
 * status, and records handle closes. The production source is compiled in
 * below the interposition macros, batch-2 style.
 */

static int MallocOutstanding;

static void *TestMalloc(size_t size)
{
    void *mem = malloc(size);
    if (mem != NULL)
        MallocOutstanding++;
    return mem;
}

static void TestFree(void *mem)
{
    if (mem != NULL)
        MallocOutstanding--;
    free(mem);
}

static BOOL CreateProcessResult;
static DWORD CreatedPid;
static DWORD ExitCodeToReturn;
static int ProcessQueueAdds;

static BOOL WINAPI TestCreateProcessW(LPCWSTR app, LPWSTR cmdline,
                                      LPSECURITY_ATTRIBUTES pattr, LPSECURITY_ATTRIBUTES tattr,
                                      BOOL inherit, DWORD flags, LPVOID env, LPCWSTR dir,
                                      LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
{
    (void)app;
    (void)cmdline;
    (void)pattr;
    (void)tattr;
    (void)inherit;
    (void)flags;
    (void)env;
    (void)dir;
    (void)si;

    if (!CreateProcessResult)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    pi->hProcess = (HANDLE)0x500;
    pi->hThread = (HANDLE)0x501;
    pi->dwProcessId = CreatedPid;
    pi->dwThreadId = 1;
    return TRUE;
}

static BOOL WINAPI TestCloseHandle(HANDLE handle)
{
    (void)handle;
    return TRUE;
}

static BOOL WINAPI TestGetExitCodeProcess(HANDLE process, LPDWORD code)
{
    (void)process;
    *code = ExitCodeToReturn;
    return TRUE;
}

static BOOL WINAPI TestTerminateProcess(HANDLE process, UINT code)
{
    (void)process;
    (void)code;
    return TRUE;
}

void add_process_to_queue(HANDLE hproc)
{
    (void)hproc;
    ProcessQueueAdds++;
}

#define malloc TestMalloc
#define free TestFree
#define CreateProcessW TestCreateProcessW
#define CloseHandle TestCloseHandle
#define GetExitCodeProcess TestGetExitCodeProcess
#define TerminateProcess TestTerminateProcess

#include "atsvc.c"

#undef TerminateProcess
#undef GetExitCodeProcess
#undef CloseHandle
#undef CreateProcessW
#undef free
#undef malloc

static void ResetHarness(void)
{
    MallocOutstanding = 0;
    CreateProcessResult = FALSE;
    CreatedPid = 4242;
    ExitCodeToReturn = 0;
    ProcessQueueAdds = 0;
}

static void LinkJob(struct job_t *job, WCHAR *name, WCHAR *command)
{
    static const BYTE uuid_bytes[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

    memset(job, 0, sizeof(*job));
    job->info.JobId = 1;
    job->name = name;
    job->params = NULL;
    job->curdir = NULL;
    job->info.Command = command;
    memcpy(&job->data.uuid, uuid_bytes, sizeof(UUID));
    job->data.flags = 0x04000000;
    job->instance_count = 0;

    list_add_tail(&at_job_list, &job->entry);
}

static void UnlinkJob(struct job_t *job)
{
    list_remove(&job->entry);
}

/*
 * Process creation fails: the service must release the running-job record
 * it allocated for the attempt. Before the fix the record leaked on every
 * failed start.
 */
static void TestCreateFailureReleasesRunjob(void)
{
    static WCHAR jobname[] = L"Z:\\nonexistent-csa3\\job1.job";
    static WCHAR command[] = L"x.exe";
    struct job_t job;

    ResetHarness();
    LinkJob(&job, jobname, command);
    CreateProcessResult = FALSE;

    check_task_state();

    ok(MallocOutstanding == 0,
       "failed process creation must not leak the running-job record, %d outstanding\n",
       MallocOutstanding);
    ok(ProcessQueueAdds == 0,
       "no process is queued when creation fails, got %d\n", ProcessQueueAdds);
    ok(job.data.status == SCHED_S_TASK_HAS_NOT_RUN,
       "the job must be marked as not run, status 0x%x\n", job.data.status);

    UnlinkJob(&job);
}

/*
 * Process creation succeeds: exactly one running-job record is kept, and
 * reaping the finished process must release it again.
 */
static void TestCreateSuccessReapReleasesRunjob(void)
{
    static WCHAR jobname[] = L"Z:\\nonexistent-csa3\\job2.job";
    static WCHAR command[] = L"x.exe";
    struct job_t job;
    int outstandingAfterStart;

    ResetHarness();
    LinkJob(&job, jobname, command);
    CreateProcessResult = TRUE;
    CreatedPid = 4242;

    check_task_state();

    outstandingAfterStart = MallocOutstanding;
    ok(outstandingAfterStart == 1,
       "a successful start keeps exactly one running-job record, got %d\n",
       outstandingAfterStart);
    ok(ProcessQueueAdds == 1,
       "the created process is queued once, got %d\n", ProcessQueueAdds);
    ok(job.instance_count == 1,
       "the job counts its instance, got %u\n", job.instance_count);

    ExitCodeToReturn = 0;
    update_process_status(4242);

    ok(MallocOutstanding == 0,
       "reaping the finished process must release the record, %d outstanding\n",
       MallocOutstanding);
    ok(job.instance_count == 0,
       "the job instance count returns to zero, got %u\n", job.instance_count);

    UnlinkJob(&job);
}

START_TEST(RunjobOwnership)
{
    TestCreateFailureReleasesRunjob();
    TestCreateSuccessReapReleasesRunjob();
}
