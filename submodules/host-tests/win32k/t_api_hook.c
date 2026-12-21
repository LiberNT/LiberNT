/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The user API hook in the kernel: one registration per session, loaded once per registration by each process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/apihook.c"
#include <hostrt.h>

#include "session.h"

#define HOST_TCB_PRIVILEGE 7

typedef struct _HOST_GUI_PROCESS
{
    W32K_PROCESS Process;
    W32K_FULL_PROCESS Full;
    W32K_THREAD Thread;
    ULONG_PTR Eprocess[16];
} HOST_GUI_PROCESS, *PHOST_GUI_PROCESS;

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kApiHookSessionPart };
static HOST_GUI_PROCESS Theme, App, Wow, Csrss;
static PHOST_GUI_PROCESS Current;
static LONG LockDepth;
static ULONG LastError;
static BOOLEAN Tcb = TRUE;
static SE_EXPORTS HostExports;
PSE_EXPORTS SeExports = &HostExports;

static ULONG Callbacks;
static W32K_LOAD_API_HOOK_MODULE_PARAMS LastParams;
static BOOL ClientResult;
static BOOLEAN Nest;
static BOOLEAN NestedLoad;
static PW32K_POOL_LOCK PushedLock;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { LastError = 0x80000000UL | (ULONG)Status; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return Current != NULL ? &Current->Process : NULL; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return Current != NULL ? &Current->Thread : NULL; }

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    LockDepth++;
}

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK(LockDepth == 1);
    LockDepth--;
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Privilege.LowPart == HOST_TCB_PRIVILEGE && Privilege.HighPart == 0);
    HOST_CHECK(Mode == UserMode);
    return Tcb;
}

PVOID NTAPI PsGetProcessWow64Process(PEPROCESS Process)
{
    if (Process == (PEPROCESS)Wow.Eprocess)
        return Wow.Eprocess;
    return NULL;
}

NTSTATUS W32kEnsureThreadState(PW32K_THREAD W32Thread)
{
    HOST_CHECK(LockDepth == 1);
    HOST_CHECK(W32Thread->Process->FullState != NULL);
    return STATUS_SUCCESS;
}

VOID NTAPI W32kPushReleaseLock(PVOID Object, PW32K_LOCK_RELEASE Release, PW32K_POOL_LOCK Lock)
{
    HOST_CHECK_MSG(PushedLock == NULL, "a second load lock is pushed");
    Lock->Pool = Object;
    Lock->Release = Release;
    Lock->Next = NULL;
    PushedLock = Lock;
}

VOID NTAPI W32kPopAndFreePoolLock(PW32K_POOL_LOCK Lock)
{
    HOST_CHECK(Lock == PushedLock);
    PushedLock = NULL;
    Lock->Release(Lock->Pool);
    Lock->Pool = NULL;
}

NTSTATUS W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    HOST_CHECK(Callback == W32kCallbackLoadApiHookModule);
    HOST_CHECK(Length == sizeof(LastParams));
    HOST_CHECK_MSG(LockDepth == 1, "the hook is loaded without the user lock");
    HOST_CHECK_MSG(Current->Full.ApiHookLoading && PushedLock != NULL, "the load is not marked while it runs");
    Callbacks++;
    RtlCopyMemory(&LastParams, Arguments, sizeof(LastParams));
    if (Nest)
    {
        Nest = FALSE;
        NestedLoad = W32kLoadUserApiHook(&Current->Thread);
    }
    *Result = &ClientResult;
    *ResultLength = sizeof(ClientResult);
    return STATUS_SUCCESS;
}

static VOID InitProcess(PHOST_GUI_PROCESS Gui, ULONG Flags)
{
    RtlZeroMemory(Gui, sizeof(*Gui));
    Gui->Process.Process = (PEPROCESS)Gui->Eprocess;
    Gui->Process.Flags = Flags;
    Gui->Process.FullState = &Gui->Full;
    Gui->Full.Process = &Gui->Process;
    Gui->Thread.Process = &Gui->Process;
}

static BOOL Register(PCWSTR Module, PCWSTR Function, PCWSTR WowModule, PCWSTR WowFunction)
{
    UNICODE_STRING Strings[4];

    RtlInitUnicodeString(&Strings[0], Module);
    RtlInitUnicodeString(&Strings[1], Function);
    RtlInitUnicodeString(&Strings[2], WowModule);
    RtlInitUnicodeString(&Strings[3], WowFunction);
    LastError = 0;
    Current = &Theme;
    return NtUserRegisterUserApiHook(Module != NULL ? &Strings[0] : NULL, Function != NULL ? &Strings[1] : NULL,
                                     WowModule != NULL ? &Strings[2] : NULL, WowFunction != NULL ? &Strings[3] : NULL);
}

static BOOL Load(PHOST_GUI_PROCESS Gui, BOOL Answer)
{
    ClientResult = Answer;
    Current = Gui;
    return NtUserLoadUserApiHook();
}

static BOOLEAN Params(PCWSTR Module, PCWSTR Function)
{
    return wcscmp(LastParams.Module, Module) == 0 && wcscmp(LastParams.Function, Function) == 0;
}

static VOID TestRegister(VOID)
{
    UNICODE_STRING Empty = { 0, 0, NULL };

    Tcb = FALSE;
    HOST_CHECK_MSG(!Register(L"uxtheme.dll", L"ThemeInitApiHook", NULL, NULL) && LastError == ERROR_ACCESS_DENIED,
                   "a caller without the TCB privilege registers the hook");
    Tcb = TRUE;
    HOST_CHECK_MSG(!Register(NULL, L"ThemeInitApiHook", NULL, NULL) && LastError == ERROR_INVALID_PARAMETER,
                   "a hook without a module is taken");
    HOST_CHECK_MSG(!Register(L"uxtheme.dll", L"ThemeInitApiHook", L"uxtheme.dll", NULL) &&
                   LastError == ERROR_INVALID_PARAMETER, "a WoW64 module without its routine is taken");
    Current = &Theme;
    LastError = 0;
    HOST_CHECK_MSG(!NtUserRegisterUserApiHook(&Empty, &Empty, NULL, NULL) && LastError != 0,
                   "an empty module name is taken");
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);

    HOST_CHECK(Register(L"uxtheme.dll", L"ThemeInitApiHook", NULL, NULL));
    HOST_CHECK_MSG(!Register(L"other.dll", L"Init", NULL, NULL) && LastError == ERROR_ACCESS_DENIED,
                   "a second hook replaces the registered one");
}

static VOID TestLoadOnce(VOID)
{
    Callbacks = 0;
    HOST_CHECK_MSG(Load(&App, TRUE), "the registered hook does not load");
    HOST_CHECK(Callbacks == 1 && Params(L"uxtheme.dll", L"ThemeInitApiHook"));
    HOST_CHECK_MSG(App.Full.ApiHookLoaded && !App.Full.ApiHookLoading, "the process does not record the hook");
    HOST_CHECK_MSG(Load(&App, FALSE) && Callbacks == 1, "a process loads the same registration twice");

    HOST_CHECK_MSG(!Load(&Wow, TRUE) && Callbacks == 1, "a WoW64 process gets a hook registered without a WoW64 module");
    HOST_CHECK_MSG(!Load(&Csrss, TRUE) && Callbacks == 1, "csrss loads the hook");

    Nest = TRUE;
    HOST_CHECK(Load(&Theme, TRUE));
    HOST_CHECK_MSG(Callbacks == 2 && !NestedLoad, "a load nested in the hook's own load calls the client again");
}

static VOID TestFailedLoad(VOID)
{
    HOST_GUI_PROCESS Broken;

    InitProcess(&Broken, 0);
    Callbacks = 0;
    HOST_CHECK_MSG(!Load(&Broken, FALSE) && Callbacks == 1 && !Broken.Full.ApiHookLoaded,
                   "a module that does not load counts as loaded");
    HOST_CHECK_MSG(!Load(&Broken, TRUE) && Callbacks == 1, "a failed load is retried for the same registration");
}

static VOID TestUnregister(VOID)
{
    Current = &App;
    HOST_CHECK_MSG(!NtUserUnregisterUserApiHook() && LastError == ERROR_ACCESS_DENIED,
                   "a process that did not register the hook removes it");
    Current = &Theme;
    HOST_CHECK(NtUserUnregisterUserApiHook());
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "the names of a removed hook are kept");

    Callbacks = 0;
    HOST_CHECK_MSG(!Load(&App, TRUE), "the removed hook stays loaded");
    HOST_CHECK_MSG(Callbacks == 1 && Params(L"", L""), "the process is not told to unload the hook");
    HOST_CHECK(!App.Full.ApiHookLoaded);
    HOST_CHECK_MSG(!Load(&App, TRUE) && Callbacks == 1, "the process is told to unload twice");
    HOST_CHECK_MSG(!Load(&Wow, TRUE) && Callbacks == 1, "a process that never loaded the hook is told to unload it");
}

static VOID TestWow64AndOwnerExit(VOID)
{
    HOST_CHECK(Register(L"uxtheme.dll", L"ThemeInitApiHook", L"C:\\Windows\\SysWOW64\\uxtheme.dll", L"ThemeInitApiHook"));
    Callbacks = 0;
    HOST_CHECK(Load(&Wow, TRUE));
    HOST_CHECK_MSG(Callbacks == 1 && Params(L"C:\\Windows\\SysWOW64\\uxtheme.dll", L"ThemeInitApiHook"),
                   "a WoW64 process does not get the WoW64 module");
    HOST_CHECK(Load(&App, TRUE) && Callbacks == 2 && Params(L"uxtheme.dll", L"ThemeInitApiHook"));

    LockDepth++;
    W32kApiHookProcessExit(&App.Process);
    HOST_CHECK_MSG(W32kApiHookState()->Owner == &Theme.Process, "another process's exit removes the hook");
    W32kApiHookProcessExit(&Theme.Process);
    HOST_CHECK_MSG(W32kApiHookState()->Owner == NULL, "the hook outlives the process that registered it");
    LockDepth--;
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);

    HOST_CHECK_MSG(!Load(&Wow, TRUE) && Callbacks == 3 && Params(L"", L""),
                   "the owner's exit leaves the hook loaded");
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    HostExports.SeTcbPrivilege.LowPart = HOST_TCB_PRIVILEGE;
    InitProcess(&Theme, 0);
    InitProcess(&App, 0);
    InitProcess(&Wow, 0);
    InitProcess(&Csrss, W32K_PROCESS_CSRSS);

    TestRegister();
    TestLoadOnce();
    TestFailedLoad();
    TestUnregister();
    TestWow64AndOwnerExit();
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK(PushedLock == NULL);
    return HOST_CHECK_DONE();
}
