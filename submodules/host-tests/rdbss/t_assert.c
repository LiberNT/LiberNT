/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed RDBSS assertion is reported once by RTL and does not hold the machine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>
#include <setjmp.h>

static ULONG Reports, Questions;
static PVOID Expression, Source;
static ULONG Line;
static jmp_buf Stuck;

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    Reports++;
    Expression = FailedAssertion;
    Source = FileName;
    Line = LineNumber;
}

ULONG NTAPI DbgPrompt(PCCH Prompt, PCH Response, ULONG Length)
{
    Response[0] = 0;
    if (++Questions == 3)
        longjmp(Stuck, 1);
    return 0;
}

int main(void)
{
    static CHAR Text[] = "Count != 0", File[] = "file.c";

    RxContinueFromAssert = TRUE;
    if (!setjmp(Stuck))
        RxAssert(Text, File, 77, NULL);
    HOST_CHECK_MSG(Questions == 0, "asked %u times, and nobody is there to answer", (unsigned)Questions);
    HOST_CHECK(Reports == 1 && Expression == Text && Source == File && Line == 77);
    if (!setjmp(Stuck))
        RxAssert(Text, NULL, 78, NULL);
    HOST_CHECK(Reports == 2 && Source != NULL && *(PCHAR)Source == 0);
    return HOST_CHECK_DONE();
}
