/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test unexpected() and its per-thread handler
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>

typedef void (__cdecl *HANDLER)(void);
typedef HANDLER (__cdecl *PFN_SET_HANDLER)(HANDLER);
typedef HANDLER (__cdecl *PFN_GET_HANDLER)(void);
typedef void (__cdecl *PFN_UNEXPECTED)(void);

static PFN_SET_HANDLER pSetUnexpected;
static PFN_GET_HANDLER pGetUnexpected;
static PFN_UNEXPECTED pUnexpected;
static LONG HandlerCalls;
static HANDLER SeenByThread;

static void __cdecl
TestHandler(void)
{
    InterlockedIncrement(&HandlerCalls);
    ExitThread(0);
}

static DWORD WINAPI
UnexpectedThread(PVOID Param)
{
    pSetUnexpected(TestHandler);
    SeenByThread = pGetUnexpected();
    pUnexpected();
    return 1;
}

static DWORD WINAPI
OtherThread(PVOID Param)
{
    *(HANDLER *)Param = pGetUnexpected();
    return 0;
}

START_TEST(unexpected_handler)
{
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    HANDLER Previous, Other = (HANDLER)1;
    HANDLE Thread;
    DWORD Code = 0xdeadbeef;

    if (!Ucrt)
        Ucrt = LoadLibraryW(L"ucrtbase.dll");
    pSetUnexpected = (PFN_SET_HANDLER)GetProcAddress(Ucrt, "set_unexpected");
    pGetUnexpected = (PFN_GET_HANDLER)GetProcAddress(Ucrt, "_get_unexpected");
    pUnexpected = (PFN_UNEXPECTED)GetProcAddress(Ucrt, "unexpected");
    ok(pSetUnexpected && pGetUnexpected && pUnexpected, "ucrtbase lacks set_unexpected/_get_unexpected/unexpected\n");
    if (!pSetUnexpected || !pGetUnexpected || !pUnexpected)
        return;

    Previous = pGetUnexpected();
    Thread = CreateThread(NULL, 0, UnexpectedThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Code);
    CloseHandle(Thread);
    ok(HandlerCalls == 1, "the unexpected handler was called %ld times\n", HandlerCalls);
    ok(Code == 0, "the thread exit code is %lu: unexpected() returned or the handler did not run\n", Code);
    ok(SeenByThread == TestHandler, "_get_unexpected returned %p in the thread, expected %p\n", SeenByThread, TestHandler);
    ok(pGetUnexpected() == Previous, "set_unexpected in another thread changed this thread's handler\n");

    Thread = CreateThread(NULL, 0, OtherThread, &Other, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(Other != TestHandler, "a new thread inherited the handler of another thread\n");
}
