/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks what an x64 image imports from ntdll, directly and through DLLs that forward to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>

typedef EXCEPTION_DISPOSITION (*HANDLER)(PEXCEPTION_RECORD, PVOID, PCONTEXT, PDISPATCHER_CONTEXT);

DECLSPEC_IMPORT EXCEPTION_DISPOSITION __C_specific_handler(PEXCEPTION_RECORD, PVOID, PCONTEXT, PDISPATCHER_CONTEXT);

DECLSPEC_IMPORT USHORT NlsAnsiCodePage;

static LONG Checks, Failures;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static EXCEPTION_DISPOSITION CallHandler(HANDLER Handler)
{
    static struct { ULONG Count; } Scopes;
    EXCEPTION_RECORD Record = { STATUS_ACCESS_VIOLATION };
    DISPATCHER_CONTEXT Dispatcher = { 0 };
    CONTEXT Context = { 0 };
    ULONG_PTR Frame[8] = { 0 };

    Dispatcher.ImageBase = (ULONG_PTR)GetModuleHandleW(NULL);
    Dispatcher.ControlPc = (ULONG_PTR)CallHandler;
    Dispatcher.HandlerData = &Scopes;
    return Handler(&Record, Frame, &Context, &Dispatcher);
}

int main(void)
{
    static const PCWSTR Exporters[] = { L"vcruntime140.dll", L"ucrtbase.dll", L"kernel32.dll", L"ntdll.dll" };
    EXCEPTION_DISPOSITION Disposition;
    HANDLER Handler;
    ULONG i;

    Disposition = CallHandler(__C_specific_handler);
    ok(Disposition == ExceptionContinueSearch, "imported: %d\n", Disposition);

    ok(NlsAnsiCodePage == GetACP(), "NlsAnsiCodePage is %u, expected %u\n", NlsAnsiCodePage, GetACP());

    for (i = 0; i < ARRAYSIZE(Exporters); i++)
    {
        Handler = (HANDLER)GetProcAddress(GetModuleHandleW(Exporters[i]), "__C_specific_handler");
        ok(Handler != NULL, "%ls has no __C_specific_handler\n", Exporters[i]);
        if (!Handler)
            continue;
        Disposition = CallHandler(Handler);
        ok(Disposition == ExceptionContinueSearch, "%ls: %d\n", Exporters[i], Disposition);
    }

    printf("forwarder_chain_parity: %ld tests executed, %ld failures\n", Checks, Failures);
    return Failures != 0;
}
