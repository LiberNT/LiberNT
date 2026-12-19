/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fault-injection tests for NFS daemon ACL SID mapping ownership
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <windows.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#define TEST_SID_SIZE 32
#define MAX_TRACKED_ALLOCS 8

static void *TrackedAllocations[MAX_TRACKED_ALLOCS];
static BOOL TrackedFreed[MAX_TRACKED_ALLOCS];
static int TrackedCount;
static int MallocCalls;
static int FailMallocAtCall;
static int FreeCalls;
static int DoubleFreeCalls;
static int UnknownFreeCalls;
static BOOL FreeClearsLastError;
static int LookupCalls;
static DWORD LookupFirstError;
static BOOL LookupSecondSucceeds;
static DWORD LookupSecondError;
static int CreateSidCalls;
static BOOL CreateSidSecondSucceeds;
static DWORD CreateSidSecondError;

/*
 * With logging enabled the real daemon_debug.c writes and flushes a stream,
 * which is free to change the last-error value. The stub reproduces that
 * side effect on demand so ordering bugs in error capture become visible.
 */
static BOOL LoggingClobbersLastError;

void dprintf(int level, LPCSTR format, ...)
{
    (void)level;
    (void)format;
    if (LoggingClobbersLastError)
        SetLastError(ERROR_INVALID_FUNCTION);
}

void eprintf(LPCSTR format, ...)
{
    (void)format;
    if (LoggingClobbersLastError)
        SetLastError(ERROR_INVALID_FUNCTION);
}

static void *TestMalloc(size_t size)
{
    void *ptr;

    MallocCalls++;
    if (FailMallocAtCall == MallocCalls)
    {
        SetLastError(ERROR_SUCCESS);
        return NULL;
    }

    ptr = malloc(size);
    if (ptr && TrackedCount < MAX_TRACKED_ALLOCS)
    {
        TrackedAllocations[TrackedCount] = ptr;
        TrackedFreed[TrackedCount] = FALSE;
        TrackedCount++;
    }
    return ptr;
}

static void TestFree(void *ptr)
{
    int i;

    if (!ptr)
        return;

    FreeCalls++;
    for (i = 0; i < TrackedCount; i++)
    {
        if (TrackedAllocations[i] == ptr)
        {
            if (TrackedFreed[i])
            {
                DoubleFreeCalls++;
            }
            else
            {
                TrackedFreed[i] = TRUE;
                free(ptr);
            }
            goto out;
        }
    }
    UnknownFreeCalls++;
out:
    if (FreeClearsLastError)
        SetLastError(ERROR_SUCCESS);
}

static BOOL WINAPI TestLookupAccountName(LPCSTR systemName, LPCSTR accountName,
                                         PSID sid, DWORD *sidLen,
                                         LPSTR domain, DWORD *domainLen,
                                         PSID_NAME_USE use)
{
    (void)systemName;
    (void)accountName;

    LookupCalls++;
    if (LookupCalls == 1)
    {
        if (LookupFirstError == ERROR_INSUFFICIENT_BUFFER)
        {
            *sidLen = TEST_SID_SIZE;
            *domainLen = 2;
        }
        SetLastError(LookupFirstError);
        return FALSE;
    }

    if (LookupSecondSucceeds)
    {
        memset(sid, 0x5a, *sidLen);
        if (domain && domainLen && *domainLen >= 2)
        {
            domain[0] = 'D';
            domain[1] = '\0';
        }
        *use = SidTypeUser;
        return TRUE;
    }

    SetLastError(LookupSecondError);
    return FALSE;
}

static BOOL WINAPI TestCreateWellKnownSid(WELL_KNOWN_SID_TYPE type, PSID domainSid,
                                          PSID sid, DWORD *sidLen)
{
    (void)type;
    (void)domainSid;

    CreateSidCalls++;
    if (CreateSidCalls == 1)
    {
        *sidLen = TEST_SID_SIZE;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    if (CreateSidSecondSucceeds)
    {
        memset(sid, 0x4b, *sidLen);
        return TRUE;
    }

    SetLastError(CreateSidSecondError);
    return FALSE;
}

#undef LookupAccountName
#define LookupAccountName TestLookupAccountName
#define CreateWellKnownSid TestCreateWellKnownSid
#define malloc TestMalloc
#define free TestFree
#include "acl.c"
#undef free
#undef malloc
#undef CreateWellKnownSid
#undef LookupAccountName

char localdomain_name[NFS41_HOSTNAME_LEN];

void print_windows_access_mask(int on, ACCESS_MASK mask)
{
    (void)on;
    (void)mask;
}

void print_nfs_access_mask(int on, int mask)
{
    (void)on;
    (void)mask;
}

void print_hexbuf_no_asci(int on, unsigned char *title, unsigned char *buf, int len)
{
    (void)on;
    (void)title;
    (void)buf;
    (void)len;
}

const char *nfs_error_string(int status)
{
    (void)status;
    return "nfs-test-error";
}

int safe_read(unsigned char **pos, uint32_t *remaining, void *dest, uint32_t dest_len)
{
    (void)pos;
    (void)remaining;
    (void)dest;
    (void)dest_len;
    return ERROR_NOT_SUPPORTED;
}

int safe_write(unsigned char **pos, uint32_t *remaining, void *dest, uint32_t dest_len)
{
    (void)pos;
    (void)remaining;
    (void)dest;
    (void)dest_len;
    return ERROR_NOT_SUPPORTED;
}

int nfs_to_windows_error(int status, int default_error)
{
    (void)status;
    return default_error;
}

void nfsacl41_free(nfsacl41 *acl)
{
    (void)acl;
}

int nfs41_getattr(nfs41_session *session, nfs41_path_fh *file,
                  bitmap4 *attr_request, nfs41_file_info *info)
{
    (void)session;
    (void)file;
    (void)attr_request;
    (void)info;
    return NFS4ERR_IO;
}

int nfs41_setattr(nfs41_session *session, nfs41_path_fh *file,
                  stateid_arg *stateid, nfs41_file_info *info)
{
    (void)session;
    (void)file;
    (void)stateid;
    (void)info;
    return NFS4ERR_IO;
}

int nfs41_delegation_return(nfs41_session *session, nfs41_path_fh *file,
#ifndef __LIBERNT__
                            enum open_delegation_type4 access,
#else
                            int access,
#endif
                            bool_t truncate)
{
    (void)session;
    (void)file;
    (void)access;
    (void)truncate;
    return NFS4_OK;
}

void nfs41_open_stateid_arg(nfs41_open_state *state, struct __stateid_arg *arg)
{
    (void)state;
    (void)arg;
}

static void ResetFakes(void)
{
    LoggingClobbersLastError = FALSE;
    memset(TrackedAllocations, 0, sizeof(TrackedAllocations));
    memset(TrackedFreed, 0, sizeof(TrackedFreed));
    TrackedCount = 0;
    MallocCalls = 0;
    FailMallocAtCall = 0;
    FreeCalls = 0;
    DoubleFreeCalls = 0;
    UnknownFreeCalls = 0;
    FreeClearsLastError = FALSE;
    LookupCalls = 0;
    LookupFirstError = ERROR_SUCCESS;
    LookupSecondSucceeds = FALSE;
    LookupSecondError = ERROR_INVALID_PARAMETER;
    CreateSidCalls = 0;
    CreateSidSecondSucceeds = FALSE;
    CreateSidSecondError = ERROR_INVALID_PARAMETER;
}

static void TestCreateSidFailure(BOOL clearLastError)
{
    DWORD sidLen = 0;
    PSID sid = (PSID)(ULONG_PTR)0xdeadbeef;
    int status;

    ResetFakes();
    LookupFirstError = ERROR_NONE_MAPPED;
    CreateSidSecondError = ERROR_INVALID_PARAMETER;
    FreeClearsLastError = clearLastError;

    status = map_name_2_sid(&sidLen, &sid, "unmapped-test-account");
    ok(status == ERROR_INVALID_PARAMETER,
       "clear-last-error %d: status %d, expected %d\n",
       clearLastError, status, ERROR_INVALID_PARAMETER);
    ok(sid == NULL,
       "clear-last-error %d: output SID is %p\n", clearLastError, sid);
    ok(FreeCalls == 1,
       "clear-last-error %d: %d frees, expected 1\n", clearLastError, FreeCalls);
    ok(DoubleFreeCalls == 0,
       "clear-last-error %d: %d double frees\n", clearLastError, DoubleFreeCalls);
    ok(UnknownFreeCalls == 0,
       "clear-last-error %d: %d unknown frees\n", clearLastError, UnknownFreeCalls);
}

static void TestAllocationFailure(void)
{
    DWORD sidLen = 0;
    PSID sid = (PSID)(ULONG_PTR)0xdeadbeef;
    int status;

    ResetFakes();
    LookupFirstError = ERROR_INSUFFICIENT_BUFFER;
    LookupSecondSucceeds = TRUE;
    FailMallocAtCall = 1;

    status = map_name_2_sid(&sidLen, &sid, "allocation-failure-account");
    ok(status == ERROR_OUTOFMEMORY,
       "malloc failure: status %d, expected %d\n", status, ERROR_OUTOFMEMORY);
    ok(sid == NULL, "malloc failure: output SID is %p\n", sid);
    ok(MallocCalls == 1, "malloc failure: %d malloc calls\n", MallocCalls);
    ok(FreeCalls == 0, "malloc failure: %d frees\n", FreeCalls);
}

/*
 * The second LookupAccountName call fails after the domain buffer was
 * allocated. The failure status must reach the caller even when free()
 * clobbers the last-error value, so it has to be captured before free().
 */
static void TestSecondLookupFailure(BOOL clearLastError)
{
    DWORD sidLen = 0;
    PSID sid = (PSID)(ULONG_PTR)0xdeadbeef;
    int status;

    ResetFakes();
    LookupFirstError = ERROR_INSUFFICIENT_BUFFER;
    LookupSecondSucceeds = FALSE;
    LookupSecondError = ERROR_ACCESS_DENIED;
    FreeClearsLastError = clearLastError;

    status = map_name_2_sid(&sidLen, &sid, "failing-lookup-account");
    ok(status == ERROR_ACCESS_DENIED,
       "clear-last-error %d: status %d, expected %d - the lookup error must survive free()\n",
       clearLastError, status, ERROR_ACCESS_DENIED);
    ok(sid == NULL,
       "clear-last-error %d: output SID is %p\n", clearLastError, sid);
    ok(FreeCalls == 2,
       "clear-last-error %d: %d frees, expected the domain buffer and the SID\n",
       clearLastError, FreeCalls);
    ok(DoubleFreeCalls == 0,
       "clear-last-error %d: %d double frees\n", clearLastError, DoubleFreeCalls);
    ok(UnknownFreeCalls == 0,
       "clear-last-error %d: %d unknown frees\n", clearLastError, UnknownFreeCalls);
}

static void TestLookupSuccess(void)
{
    DWORD sidLen = 0;
    PSID sid = NULL;
    int status;

    ResetFakes();
    LookupFirstError = ERROR_INSUFFICIENT_BUFFER;
    LookupSecondSucceeds = TRUE;

    status = map_name_2_sid(&sidLen, &sid, "lookup-success-account");
    ok(status == ERROR_SUCCESS, "lookup success: status %d\n", status);
    ok(sid != NULL, "lookup success: output SID is NULL\n");
    ok(FreeCalls == 1, "lookup success: %d frees, expected the domain buffer\n", FreeCalls);
    ok(DoubleFreeCalls == 0, "lookup success: %d double frees\n", DoubleFreeCalls);
    free(sid);
}

static void TestUnknownSidSuccess(void)
{
    DWORD sidLen = 0;
    PSID sid = NULL;
    int status;

    ResetFakes();
    LookupFirstError = ERROR_NONE_MAPPED;
    CreateSidSecondSucceeds = TRUE;

    status = map_name_2_sid(&sidLen, &sid, "unknown-success-account");
    ok(status == ERROR_SUCCESS, "unknown SID success: status %d\n", status);
    ok(sid != NULL, "unknown SID success: output SID is NULL\n");
    ok(FreeCalls == 0, "unknown SID success: %d frees\n", FreeCalls);
    ok(DoubleFreeCalls == 0, "unknown SID success: %d double frees\n", DoubleFreeCalls);
    free(sid);
}

/*
 * The sizing-call error must be captured before any diagnostic output:
 * with logging enabled the write can change the last-error value, and the
 * required-buffer and unmapped-name decisions must still be made from the
 * status the API actually returned.
 */
static void TestLoggingClobberedLastError(void)
{
    DWORD sidLen = 0;
    PSID sid = NULL;
    int status;

    /* required-buffer path: the first lookup sizing error is read after
       diagnostic output, yet must still drive the buffer allocation */
    ResetFakes();
    LookupFirstError = ERROR_INSUFFICIENT_BUFFER;
    LookupSecondSucceeds = TRUE;
    LoggingClobbersLastError = TRUE;

    status = map_name_2_sid(&sidLen, &sid, "clobbered-buffer-account");
    ok(status == ERROR_SUCCESS,
       "logging clobber (buffer): status %d, expected %d - the sizing error must survive dprintf\n",
       status, ERROR_SUCCESS);
    ok(sid != NULL,
       "logging clobber (buffer): output SID is NULL\n");
    ok(FreeCalls == 1,
       "logging clobber (buffer): %d frees, expected the domain buffer\n", FreeCalls);
    free(sid);

    /* unmapped-name path: the unknown-SID fallback must still reach
       create_unknownsid and hand back owned memory */
    sid = NULL;
    sidLen = 0;
    ResetFakes();
    LookupFirstError = ERROR_NONE_MAPPED;
    CreateSidSecondSucceeds = TRUE;
    LoggingClobbersLastError = TRUE;

    status = map_name_2_sid(&sidLen, &sid, "clobbered-unknown-account");
    ok(status == ERROR_SUCCESS,
       "logging clobber (unmapped): status %d, expected %d - the unmapped decision must survive dprintf\n",
       status, ERROR_SUCCESS);
    ok(sid != NULL,
       "logging clobber (unmapped): output SID is NULL\n");
    ok(FreeCalls == 0,
       "logging clobber (unmapped): %d frees\n", FreeCalls);
    free(sid);
}

START_TEST(AclMap)
{
    TestCreateSidFailure(TRUE);
    TestCreateSidFailure(FALSE);
    TestSecondLookupFailure(TRUE);
    TestSecondLookupFailure(FALSE);
    TestAllocationFailure();
    TestLookupSuccess();
    TestUnknownSidSuccess();
    TestLoggingClobberedLastError();
}
