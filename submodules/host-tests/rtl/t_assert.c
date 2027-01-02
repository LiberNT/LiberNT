/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What RtlAssert does with each answer to its prompt, and with no answer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "sdk/lib/rtl/assert.c"
#include <hostcheck.h>
#include <setjmp.h>

#define PROMPT_LIMIT 8

static const char *Script;
static ULONG PromptFlags;
static BOOLEAN DebuggerEnabled = TRUE;
static ULONG Reports, Prompts, Breaks, ContextHints, ProcessEnds, ThreadEnds, NoAnswers;
static ULONG PromptBufferSize;
static NTSTATUS Raised;
static char LastReport[256];
static jmp_buf Escape;

enum
{
    ESCAPE_RAISED = 1,
    ESCAPE_ASKED_FOREVER
};

static ULONG RecordPrint(const char *Format, va_list Arguments)
{
    if (strcmp(Format, "\n*** Assertion failed: %s%s\n***   Source File: %s, line %lu\n\n") == 0)
    {
        PSTR Message = va_arg(Arguments, PSTR);
        PSTR Assertion = va_arg(Arguments, PSTR);
        PSTR File = va_arg(Arguments, PSTR);
        ULONG Line = va_arg(Arguments, ULONG);

        Reports++;
        snprintf(LastReport, sizeof(LastReport), Format, Message, Assertion, File, (unsigned long)Line);
    }
    else if (strncmp(Format, "Execute '.cxr", 13) == 0)
    {
        ContextHints++;
    }
    else if (strncmp(Format, "*** No answer", 13) == 0)
    {
        NoAnswers++;
    }
    return 0;
}

ULONG DbgPrint(const char *Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    RecordPrint(Format, Arguments);
    va_end(Arguments);
    return 0;
}

ULONG DbgPrintEx(ULONG ComponentId, ULONG Level, const char *Format, ...)
{
    va_list Arguments;

    HOST_CHECK(ComponentId == DPFLTR_DEFAULT_ID);
    HOST_CHECK(Level == DPFLTR_ERROR_LEVEL);
    va_start(Arguments, Format);
    RecordPrint(Format, Arguments);
    va_end(Arguments);
    return 0;
}

BOOLEAN RtlpKernelDebuggerEnabled(VOID)
{
    return DebuggerEnabled;
}

ULONG DbgPrompt(PCCH Prompt, PCH Response, ULONG MaximumResponseLength)
{
    HOST_CHECK(Prompt != NULL);
    PromptBufferSize = MaximumResponseLength;

    Prompts++;
    if (Prompts > PROMPT_LIMIT)
        longjmp(Escape, ESCAPE_ASKED_FOREVER);

    /* A script that ran out is a prompt nobody answers: the response is left as it was */
    if (*Script == '\0')
        return 0;

    Response[0] = *Script++;
    Response[1] = '\n';
    return 2;
}

VOID DbgBreakPoint(VOID)
{
    Breaks++;
}

VOID RtlCaptureContext(PCONTEXT Context)
{
    Context->ContextFlags = 0;
}

ULONG RtlGetNtGlobalFlags(VOID)
{
    return PromptFlags;
}

VOID RtlRaiseStatus(NTSTATUS Status)
{
    Raised = Status;
    longjmp(Escape, ESCAPE_RAISED);
}

NTSTATUS ZwTerminateProcess(HANDLE Process, NTSTATUS ExitStatus)
{
    HOST_CHECK(Process == ZwCurrentProcess());
    HOST_CHECK(ExitStatus == STATUS_UNSUCCESSFUL);
    ProcessEnds++;
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS ZwTerminateThread(HANDLE Thread, NTSTATUS ExitStatus)
{
    HOST_CHECK(Thread == ZwCurrentThread());
    HOST_CHECK(ExitStatus == STATUS_UNSUCCESSFUL);
    ThreadEnds++;
    return STATUS_UNSUCCESSFUL;
}

static int Fail(const char *Answers, ULONG Flags, char *Message)
{
    int Escaped;

    Script = Answers;
    PromptFlags = Flags;
    Reports = Prompts = Breaks = ContextHints = ProcessEnds = ThreadEnds = NoAnswers = 0;
    PromptBufferSize = 0;
    Raised = 0;
    LastReport[0] = '\0';

    Escaped = setjmp(Escape);
    if (Escaped == 0)
        RtlAssert("Count == 0", "driver.c", 42, Message);

    return Escaped;
}

int main(void)
{
    /* Nobody answers: one report, ignored without breaking, and the caller gets control back */
    HOST_CHECK(Fail("", 0, NULL) == 0);
    HOST_CHECK(Reports == 1);
    HOST_CHECK(Prompts == 1);
    HOST_CHECK(Breaks == 0);
    HOST_CHECK(NoAnswers == 1);
    HOST_CHECK(ContextHints == 0);
    HOST_CHECK(PromptBufferSize == 2);
    HOST_CHECK(strcmp(LastReport, "\n*** Assertion failed: Count == 0\n***   Source File: driver.c, line 42\n\n") == 0);

    HOST_CHECK(Fail("", 0, "Slot in use: ") == 0);
    HOST_CHECK(strcmp(LastReport, "\n*** Assertion failed: Slot in use: Count == 0\n***   Source File: driver.c, line 42\n\n") == 0);

    /* Ignore */
    HOST_CHECK(Fail("i", 0, NULL) == 0);
    HOST_CHECK(Reports == 1);
    HOST_CHECK(Prompts == 1);
    HOST_CHECK(Breaks == 0);

    HOST_CHECK(Fail("I", 0, NULL) == 0);
    HOST_CHECK(Prompts == 1);
    HOST_CHECK(Breaks == 0);

    /* Break once */
    HOST_CHECK(Fail("o", 0, NULL) == 0);
    HOST_CHECK(Reports == 1);
    HOST_CHECK(Prompts == 1);
    HOST_CHECK(Breaks == 1);
    HOST_CHECK(ContextHints == 1);

    /* Break repeatedly asks again after each stop */
    HOST_CHECK(Fail("bBi", 0, NULL) == 0);
    HOST_CHECK(Reports == 3);
    HOST_CHECK(Prompts == 3);
    HOST_CHECK(Breaks == 2);
    HOST_CHECK(ContextHints == 2);

    /* An answer that means nothing asks again */
    HOST_CHECK(Fail("x?i", 0, NULL) == 0);
    HOST_CHECK(Reports == 3);
    HOST_CHECK(Prompts == 3);
    HOST_CHECK(Breaks == 0);

    /* An answer that means nothing, then nobody: ignored without breaking */
    HOST_CHECK(Fail("x", 0, NULL) == 0);
    HOST_CHECK(Prompts == 2);
    HOST_CHECK(Breaks == 0);
    HOST_CHECK(NoAnswers == 1);

    /* Terminations that come back ask again */
    HOST_CHECK(Fail("pi", 0, NULL) == 0);
    HOST_CHECK(ProcessEnds == 1);
    HOST_CHECK(ThreadEnds == 0);
    HOST_CHECK(Prompts == 2);
    HOST_CHECK(Breaks == 0);

    HOST_CHECK(Fail("Ti", 0, NULL) == 0);
    HOST_CHECK(ProcessEnds == 0);
    HOST_CHECK(ThreadEnds == 1);
    HOST_CHECK(Prompts == 2);
    HOST_CHECK(Breaks == 0);

    /* Prompts disabled: reported, raised, never asked */
    HOST_CHECK(Fail("i", FLG_DISABLE_DEBUG_PROMPTS, NULL) == ESCAPE_RAISED);
    HOST_CHECK(Raised == STATUS_ASSERTION_FAILURE);
    HOST_CHECK(Reports == 1);
    HOST_CHECK(Prompts == 0);
    HOST_CHECK(Breaks == 0);

    /* No kernel debugger attached: reported, never prompted, returns without breaking */
    DebuggerEnabled = FALSE;
    HOST_CHECK(Fail("o", 0, NULL) == 0);
    HOST_CHECK(Reports == 1);
    HOST_CHECK(Prompts == 0);
    HOST_CHECK(Breaks == 0);
    DebuggerEnabled = TRUE;

    return HOST_CHECK_DONE();
}
