/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify exception search and termination order across RPC-style scopes
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "precomp.h"
#include <pseh/pseh2.h>

static volatile ULONG Sequence;

static LONG
RecordFilter(PEXCEPTION_POINTERS Info, LONG Action, ULONG Step)
{
    ok_hex(Info->ExceptionRecord->ExceptionCode, RPC_S_SERVER_UNAVAILABLE);
    Sequence = Sequence * 10 + Step;
    return Action;
}

static DECLSPEC_NOINLINE VOID
RaiseInFinallyScope(VOID)
{
    _SEH2_TRY
    {
        _SEH2_TRY
        {
            RaiseException(RPC_S_SERVER_UNAVAILABLE, 0, 0, NULL);
            ok(0, "Exception escaped the search pass\n");
        }
        _SEH2_EXCEPT(RecordFilter(_SEH2_GetExceptionInformation(), EXCEPTION_CONTINUE_SEARCH, 1))
        {
            ok(0, "Search filter entered its handler\n");
        }
        _SEH2_END;
    }
    _SEH2_FINALLY
    {
        ok(_SEH2_AbnormalTermination(), "Expected unwind\n");
        Sequence = Sequence * 10 + 3;
    }
    _SEH2_END;
}

START_TEST(RaiseException)
{
    Sequence = 0;
    _SEH2_TRY
    {
        RaiseInFinallyScope();
    }
    _SEH2_EXCEPT(RecordFilter(_SEH2_GetExceptionInformation(), EXCEPTION_EXECUTE_HANDLER, 2))
    {
        ok_hex(_SEH2_GetExceptionCode(), RPC_S_SERVER_UNAVAILABLE);
        Sequence = Sequence * 10 + 4;
    }
    _SEH2_END;
    ok_int(Sequence, 1234);

    _SEH2_TRY
    {
        _SEH2_LEAVE;
        ok(0, "Leave fell through\n");
    }
    _SEH2_FINALLY
    {
        ok(!_SEH2_AbnormalTermination(), "Normal leave reported unwind\n");
        Sequence++;
    }
    _SEH2_END;
    ok_int(Sequence, 1235);

    Sequence = 0;
    _SEH2_TRY
    {
        RaiseException(RPC_S_SERVER_UNAVAILABLE, 0, 0, NULL);
        Sequence = Sequence * 10 + 2;
    }
    _SEH2_EXCEPT(RecordFilter(_SEH2_GetExceptionInformation(), EXCEPTION_CONTINUE_EXECUTION, 1))
    {
        ok(0, "Continuation entered its handler\n");
    }
    _SEH2_END;
    ok_int(Sequence, 12);
}
