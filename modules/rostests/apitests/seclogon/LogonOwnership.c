/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Profile handle ownership tests for the seclogon RPC server
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * wine/debug.h cannot be combined with the test framework's wine/test.h, so
 * the production source's debug output is compiled away: the include guard is
 * predefined and the macros the file uses become no-ops.
 */
#define __WINE_DEBUG_H
#define WINE_DEFAULT_DEBUG_CHANNEL(channel)
#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#define FIXME(...) do { } while (0)
#define ERR(...) do { } while (0)

#include "precomp.h"

/*
 * The harness records every profile unload and every handle close. The stack
 * below the caller is sprayed with a nonzero pattern before the server
 * routine runs, so a local variable the server reads without initializing it
 * shows up filled with the pattern instead of zeros.
 */
static int UnloadUserProfileCalls;
static HANDLE LastUnloadedProfile;
static HANDLE LastUnloadToken;

static BOOL WINAPI TestUnloadUserProfile(HANDLE token, HANDLE profile)
{
    UnloadUserProfileCalls++;
    LastUnloadToken = token;
    LastUnloadedProfile = profile;
    return TRUE;
}

static int CloseHandleCalls;

static BOOL WINAPI TestCloseHandle(HANDLE handle)
{
    CloseHandleCalls++;
    (void)handle;
    return TRUE;
}

static int ImpersonateResult;

static RPC_STATUS WINAPI TestRpcImpersonateClient(RPC_BINDING_HANDLE binding)
{
    (void)binding;
    return ImpersonateResult;
}

static RPC_STATUS WINAPI TestRpcRevertToSelf(void)
{
    return RPC_S_OK;
}

static BOOL WINAPI TestOpenThreadToken(HANDLE thread, DWORD access, BOOL self, PHANDLE token)
{
    (void)thread;
    (void)access;
    (void)self;
    *token = (HANDLE)0x111;
    return TRUE;
}

static BOOL WINAPI TestGetTokenInformation(HANDLE token, TOKEN_INFORMATION_CLASS cls,
                                           PVOID buffer, DWORD length, PDWORD retlen)
{
    (void)token;
    (void)cls;
    memset(buffer, 0, length);
    *retlen = length;
    return TRUE;
}

static HANDLE WINAPI TestOpenProcess(DWORD access, BOOL inherit, DWORD pid)
{
    (void)access;
    (void)inherit;
    (void)pid;
    return (HANDLE)0x222;
}

static BOOL LogonUserResult;
static BOOL LoadUserProfileResult;
static BOOL CreateProcessAsUserResult;

static BOOL WINAPI TestLogonUserW(LPWSTR user, LPWSTR domain, LPWSTR password,
                                  DWORD logonType, DWORD logonProvider, PHANDLE token)
{
    (void)user;
    (void)domain;
    (void)password;
    (void)logonType;
    (void)logonProvider;
    *token = (HANDLE)0x333;
    if (!LogonUserResult)
        SetLastError(ERROR_LOGON_FAILURE);
    return LogonUserResult;
}

static BOOL WINAPI TestSetTokenInformation(HANDLE token, TOKEN_INFORMATION_CLASS cls,
                                           PVOID buffer, DWORD length)
{
    (void)token;
    (void)cls;
    (void)buffer;
    (void)length;
    return TRUE;
}

static BOOL WINAPI TestLoadUserProfileW(HANDLE token, LPPROFILEINFOW profile)
{
    (void)token;
    if (!LoadUserProfileResult)
    {
        SetLastError(ERROR_NO_SUCH_USER);
        return FALSE;
    }
    profile->hProfile = (HANDLE)0x444;
    return TRUE;
}

static BOOL WINAPI TestCreateEnvironmentBlock(LPVOID *env, HANDLE token, BOOL inherit)
{
    (void)token;
    (void)inherit;
    *env = malloc(16);
    return TRUE;
}

static BOOL WINAPI TestDestroyEnvironmentBlock(LPVOID env)
{
    free(env);
    return TRUE;
}

static BOOL WINAPI TestCreateProcessAsUserW(HANDLE token, LPCWSTR app, LPWSTR cmdline,
                                            LPSECURITY_ATTRIBUTES pattr, LPSECURITY_ATTRIBUTES tattr,
                                            BOOL inherit, DWORD flags, LPVOID env, LPCWSTR dir,
                                            LPSTARTUPINFOW si, LPPROCESS_INFORMATION pi)
{
    (void)token;
    (void)app;
    (void)cmdline;
    (void)pattr;
    (void)tattr;
    (void)inherit;
    (void)flags;
    (void)env;
    (void)dir;
    (void)si;
    (void)pi;
    if (!CreateProcessAsUserResult)
        SetLastError(ERROR_FILE_NOT_FOUND);
    return CreateProcessAsUserResult;
}

static BOOL WINAPI TestDuplicateHandle(HANDLE srcProc, HANDLE src, HANDLE dstProc,
                                       PHANDLE dst, DWORD access, BOOL inherit, DWORD opts)
{
    (void)srcProc;
    (void)src;
    (void)dstProc;
    (void)access;
    (void)inherit;
    (void)opts;
    *dst = NULL;
    return TRUE;
}

#define UnloadUserProfile TestUnloadUserProfile
#define CloseHandle TestCloseHandle
#define RpcImpersonateClient TestRpcImpersonateClient
#define RpcRevertToSelf TestRpcRevertToSelf
#define OpenThreadToken TestOpenThreadToken
#define GetTokenInformation TestGetTokenInformation
#define OpenProcess TestOpenProcess
#define LogonUserW TestLogonUserW
#define SetTokenInformation TestSetTokenInformation
#define LoadUserProfileW TestLoadUserProfileW
#define CreateEnvironmentBlock TestCreateEnvironmentBlock
#define DestroyEnvironmentBlock TestDestroyEnvironmentBlock
#define CreateProcessAsUserW TestCreateProcessAsUserW
#define DuplicateHandle TestDuplicateHandle

HINSTANCE hDllInstance;
PSVCHOST_GLOBAL_DATA lpServiceGlobals;

#include "rpcserver.c"

#undef DuplicateHandle
#undef CreateProcessAsUserW
#undef DestroyEnvironmentBlock
#undef CreateEnvironmentBlock
#undef LoadUserProfileW
#undef SetTokenInformation
#undef LogonUserW
#undef OpenProcess
#undef GetTokenInformation
#undef OpenThreadToken
#undef RpcRevertToSelf
#undef RpcImpersonateClient
#undef CloseHandle
#undef UnloadUserProfile

static void ResetHarness(void)
{
    UnloadUserProfileCalls = 0;
    LastUnloadedProfile = NULL;
    LastUnloadToken = NULL;
    CloseHandleCalls = 0;
    ImpersonateResult = RPC_S_OK;
    LogonUserResult = TRUE;
    LoadUserProfileResult = TRUE;
    CreateProcessAsUserResult = TRUE;
}

#ifdef __GNUC__
__attribute__((noinline))
#endif
static void PoisonStackRegion(void)
{
    volatile unsigned char buf[8192];
    unsigned i;

    for (i = 0; i < sizeof(buf); i++)
        buf[i] = 0xA5;
}

static SECL_REQUEST *MakeRequest(void)
{
    SECL_REQUEST *request = calloc(1, sizeof(*request));

    request->dwProcessId = 1234;
    request->hToken = 0;
    request->dwLogonFlags = LOGON_WITH_PROFILE;
    return request;
}

/*
 * The caller cannot be opened, so the server leaves before touching the
 * profile. Nothing was ever loaded, so nothing may be unloaded.
 */
static void TestOpenCallerFailure(void)
{
    SECL_REQUEST *request = MakeRequest();
    SECL_RESPONSE response;

    ResetHarness();
    memset(&response, 0, sizeof(response));
    ImpersonateResult = RPC_S_ACCESS_DENIED;

    PoisonStackRegion();
    SeclCreateProcessWithLogonW(NULL, request, &response);

    ok(response.dwError == ERROR_ACCESS_DENIED,
       "error is access denied, got %lu\n", response.dwError);
    ok(UnloadUserProfileCalls == 0,
       "no profile unload without a loaded profile, got %d (handle %p)\n",
       UnloadUserProfileCalls, LastUnloadedProfile);

    free(request);
}

/*
 * The profile load itself fails, so again nothing may be unloaded. This path
 * behaves the same before and after the initialization fix and pins the
 * ownership contract for the paths that do reach the profile load.
 */
static void TestProfileLoadFailure(void)
{
    SECL_REQUEST *request = MakeRequest();
    SECL_RESPONSE response;

    ResetHarness();
    memset(&response, 0, sizeof(response));
    LoadUserProfileResult = FALSE;

    SeclCreateProcessWithLogonW(NULL, request, &response);

    ok(response.dwError == ERROR_NO_SUCH_USER,
       "error is propagated, got %lu\n", response.dwError);
    ok(UnloadUserProfileCalls == 0,
       "no profile unload when the load failed, got %d\n", UnloadUserProfileCalls);

    free(request);
}

/*
 * The profile is loaded and process creation fails: the server owns the
 * loaded profile and must unload exactly the handle the load produced.
 */
static void TestProcessCreateFailure(void)
{
    SECL_REQUEST *request = MakeRequest();
    SECL_RESPONSE response;

    ResetHarness();
    memset(&response, 0, sizeof(response));
    CreateProcessAsUserResult = FALSE;

    SeclCreateProcessWithLogonW(NULL, request, &response);

    ok(response.dwError == ERROR_FILE_NOT_FOUND,
       "error is propagated, got %lu\n", response.dwError);
    ok(UnloadUserProfileCalls == 1,
       "the loaded profile is unloaded exactly once, got %d\n", UnloadUserProfileCalls);
    ok(LastUnloadedProfile == (HANDLE)0x444,
       "the unloaded handle is the loaded one: %p\n", LastUnloadedProfile);
    ok(LastUnloadToken == (HANDLE)0x333,
       "the profile is unloaded against the logon token: %p\n", LastUnloadToken);
    ok(CloseHandleCalls >= 2,
       "the token and the caller process handle are closed: %d\n", CloseHandleCalls);

    free(request);
}

START_TEST(LogonOwnership)
{
    TestOpenCallerFailure();
    TestProfileLoadFailure();
    TestProcessCreateFailure();
}
