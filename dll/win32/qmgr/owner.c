/*
 * PROJECT:     LiberNT Background Intelligent Transfer Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifies callers and lets jobs act on files as their owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "errhandlingapi.h"
#include "sddl.h"
#include "rpc.h"
#include "rpcdcep.h"
#include "qmgr.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(qmgr);

#define JOB_ACCESS 1

static void *get_token_info(HANDLE token, TOKEN_INFORMATION_CLASS class)
{
    DWORD size = 0;
    void *info;

    GetTokenInformation(token, class, NULL, 0, &size);
    if (!size || !(info = malloc(size))) return NULL;
    if (GetTokenInformation(token, class, info, size, &size)) return info;
    free(info);
    return NULL;
}

static BOOL is_same_group_list(HANDLE token, HANDLE other, TOKEN_INFORMATION_CLASS class)
{
    TOKEN_GROUPS *groups = get_token_info(token, class);
    TOKEN_GROUPS *other_groups = get_token_info(other, class);
    BOOL ret = groups && other_groups && groups->GroupCount == other_groups->GroupCount;
    DWORD i;

    for (i = 0; ret && i < groups->GroupCount; i++)
        ret = groups->Groups[i].Attributes == other_groups->Groups[i].Attributes &&
              EqualSid(groups->Groups[i].Sid, other_groups->Groups[i].Sid);
    free(groups);
    free(other_groups);
    return ret;
}

static BOOL is_same_identity(HANDLE token, HANDLE other)
{
    TOKEN_STATISTICS statistics, other_statistics;
    DWORD size;

    return GetTokenInformation(token, TokenStatistics, &statistics, sizeof(statistics), &size) &&
           GetTokenInformation(other, TokenStatistics, &other_statistics, sizeof(other_statistics), &size) &&
           statistics.AuthenticationId.LowPart == other_statistics.AuthenticationId.LowPart &&
           statistics.AuthenticationId.HighPart == other_statistics.AuthenticationId.HighPart &&
           is_same_group_list(token, other, TokenGroups) &&
           is_same_group_list(token, other, TokenRestrictedSids);
}

HRESULT get_caller_token(HANDLE *token)
{
    HRESULT hr, revert_hr;

    *token = NULL;
    if (FAILED(hr = CoImpersonateClient())) return hr;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, TRUE, token))
        hr = HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(revert_hr = CoRevertToSelf()))
    {
        if (*token) CloseHandle(*token);
        *token = NULL;
        return revert_hr;
    }
    return hr;
}

static HRESULT get_matching_client_process_token(HANDLE caller, HANDLE *ret)
{
    HANDLE process, token;
    HRESULT hr = S_OK;
    RPC_STATUS status;

    if ((status = I_RpcOpenClientProcess(NULL, PROCESS_QUERY_LIMITED_INFORMATION, &process)))
        return HRESULT_FROM_WIN32(status);
    if (!OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(process);
        return hr;
    }
    CloseHandle(process);
    if (!is_same_identity(caller, token))
        hr = E_ACCESSDENIED;
    else if (!DuplicateTokenEx(token, TOKEN_QUERY | TOKEN_IMPERSONATE, NULL, SecurityImpersonation, TokenImpersonation, ret))
        hr = HRESULT_FROM_WIN32(GetLastError());
    CloseHandle(token);
    return hr;
}

static HRESULT create_owner_descriptor(HANDLE token, PSECURITY_DESCRIPTOR *descriptor)
{
    static const WCHAR format[] = L"O:%sG:%sD:(A;;0x1;;;%s)(A;;0x1;;;BA)(A;;0x1;;;SY)S:(ML;;NWNRNX;;;S-1-16-%lu)";
    TOKEN_USER *user = get_token_info(token, TokenUser);
    TOKEN_MANDATORY_LABEL *label = get_token_info(token, TokenIntegrityLevel);
    WCHAR *sid = NULL, sddl[1024];
    HRESULT hr = S_OK;
    DWORD level;

    if (!user || !label || !ConvertSidToStringSidW(user->User.Sid, &sid))
    {
        hr = E_ACCESSDENIED;
    }
    else
    {
        level = *GetSidSubAuthority(label->Label.Sid, *GetSidSubAuthorityCount(label->Label.Sid) - 1);
        swprintf(sddl, ARRAY_SIZE(sddl), format, sid, sid, sid, level);
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, descriptor, NULL))
            hr = HRESULT_FROM_WIN32(GetLastError());
        LocalFree(sid);
    }
    free(user);
    free(label);
    return hr;
}

HRESULT set_job_owner(BackgroundCopyJobImpl *job)
{
    SECURITY_IMPERSONATION_LEVEL level;
    HANDLE caller;
    DWORD size;
    HRESULT hr;

    if (FAILED(hr = get_caller_token(&caller))) return hr;
    if (!GetTokenInformation(caller, TokenImpersonationLevel, &level, sizeof(level), &size))
        hr = HRESULT_FROM_WIN32(GetLastError());
    else if (level >= SecurityImpersonation)
        job->owner_token = caller;
    else if (level == SecurityIdentification)
        hr = get_matching_client_process_token(caller, &job->owner_token);
    else
        hr = E_ACCESSDENIED;
    if (SUCCEEDED(hr))
        hr = create_owner_descriptor(caller, &job->owner_descriptor);
    if (caller != job->owner_token)
        CloseHandle(caller);
    return hr;
}

BOOL is_job_owner(BackgroundCopyJobImpl *job, HANDLE caller)
{
    TOKEN_USER *user = get_token_info(caller, TokenUser);
    BOOL ret, defaulted;
    PSID owner;

    ret = user && GetSecurityDescriptorOwner(job->owner_descriptor, &owner, &defaulted) &&
          EqualSid(owner, user->User.Sid);
    free(user);
    return ret;
}

static BOOL can_access_job(BackgroundCopyJobImpl *job, HANDLE caller)
{
    GENERIC_MAPPING mapping = {JOB_ACCESS, JOB_ACCESS, JOB_ACCESS, JOB_ACCESS};
    PRIVILEGE_SET privileges;
    DWORD granted, size = sizeof(privileges);
    BOOL status;

    return AccessCheck(job->owner_descriptor, caller, JOB_ACCESS, &mapping, &privileges, &size, &granted, &status) &&
           status;
}

BOOL is_administrator(HANDLE caller)
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof(sid);
    BOOL member;

    return CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, sid, &size) &&
           CheckTokenMembership(caller, sid, &member) && member;
}

BOOL can_read_job(BackgroundCopyJobImpl *job, HANDLE caller)
{
    return is_administrator(caller) || can_access_job(job, caller);
}

HRESULT check_job_access(BackgroundCopyJobImpl *job)
{
    HANDLE caller;
    HRESULT hr;

    if (FAILED(hr = get_caller_token(&caller))) return hr;
    EnterCriticalSection(&job->cs);
    if (!job->owner_descriptor) hr = BG_E_INVALID_STATE;
    else if (!can_access_job(job, caller)) hr = E_ACCESSDENIED;
    LeaveCriticalSection(&job->cs);
    CloseHandle(caller);
    return hr;
}

HRESULT impersonate_job_owner(BackgroundCopyJobImpl *job)
{
    HRESULT hr = S_OK;

    EnterCriticalSection(&job->cs);
    if (!job->owner_token)
        hr = BG_E_INVALID_STATE;
    else if (!ImpersonateLoggedOnUser(job->owner_token))
        hr = HRESULT_FROM_WIN32(GetLastError());
    LeaveCriticalSection(&job->cs);
    if (FAILED(hr)) WARN("cannot act as the owner of job %p, hr %#lx\n", job, hr);
    return hr;
}

void stop_impersonation(void)
{
    if (!RevertToSelf())
        RaiseFailFastException(NULL, NULL, 0);
}

BOOL release_job_owner(BackgroundCopyJobImpl *job)
{
    BOOL ret;

    EnterCriticalSection(&job->cs);
    if ((ret = !job->cancelling))
    {
        if (job->owner_token)
            CloseHandle(job->owner_token);
        job->owner_token = NULL;
        LocalFree(job->owner_descriptor);
        job->owner_descriptor = NULL;
    }
    LeaveCriticalSection(&job->cs);
    return ret;
}
