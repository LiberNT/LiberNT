/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared locale state helpers for legacy multibyte string tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_MBSTRING_LEGACY_TESTLIB_H
#define UCRTBASE_MBSTRING_LEGACY_TESTLIB_H

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void __cdecl IgnoreMbstringInvalidParameter(const wchar_t *Expression,
                                                   const wchar_t *Function,
                                                   const wchar_t *File,
                                                   unsigned int Line,
                                                   uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
}

typedef struct
{
    char *CTypeLocale;
    char *CollateLocale;
    int Mbcp;
    int LowerC4;
    _invalid_parameter_handler OldHandler;
    int HandlerInstalled;
} MBSTRING_LEGACY_STATE;

static char *CopyMbstringLocaleSetting(int Category, const char *Name)
{
    const char *Value = setlocale(Category, NULL);
    char *Copy;

    ok(Value != NULL, "%s incoming locale query failed\n", Name);
    if (!Value)
        return NULL;
    Copy = malloc(strlen(Value) + 1);
    ok(Copy != NULL, "%s incoming locale allocation failed\n", Name);
    if (Copy)
        strcpy(Copy, Value);
    return Copy;
}

static int EnterMbstringLegacyState(MBSTRING_LEGACY_STATE *State,
                                    _invalid_parameter_handler Handler,
                                    const char *Name)
{
    const char *SetResult;
    int MbcpResult;

    memset(State, 0, sizeof(*State));
    State->Mbcp = _getmbcp();
    State->LowerC4 = _mbctolower(0xc4);
    State->CTypeLocale = CopyMbstringLocaleSetting(LC_CTYPE, Name);
    State->CollateLocale = CopyMbstringLocaleSetting(LC_COLLATE, Name);
    if (!State->CTypeLocale || !State->CollateLocale)
        return 0;

    SetResult = setlocale(LC_CTYPE, "C");
    ok(SetResult != NULL, "%s C ctype setup failed\n", Name);
    if (!SetResult)
        return 0;
    SetResult = setlocale(LC_COLLATE, "C");
    ok(SetResult != NULL, "%s C collation setup failed\n", Name);
    if (!SetResult)
        return 0;

    MbcpResult = _setmbcp(_MB_CP_SBCS);
    ok(MbcpResult == 0 && _getmbcp() == 0,
       "%s single-byte code page setup failed: %d/%d\n", Name, MbcpResult, _getmbcp());
    if (MbcpResult != 0 || _getmbcp() != 0)
        return 0;

    State->OldHandler = _set_thread_local_invalid_parameter_handler(Handler ? Handler : IgnoreMbstringInvalidParameter);
    State->HandlerInstalled = 1;
    return 1;
}

static void LeaveMbstringLegacyState(MBSTRING_LEGACY_STATE *State, const char *Name)
{
    const char *CTypeResult = NULL;
    const char *CollateResult = NULL;
    int MbcpResult = -1;
    int CurrentMbcp = -1;

    if (State->HandlerInstalled)
        _set_thread_local_invalid_parameter_handler(State->OldHandler);
    if (State->CTypeLocale)
        CTypeResult = setlocale(LC_CTYPE, State->CTypeLocale);
    if (State->CollateLocale)
        CollateResult = setlocale(LC_COLLATE, State->CollateLocale);
    MbcpResult = _setmbcp(State->Mbcp == 0 ? _MB_CP_ANSI : State->Mbcp);
    CurrentMbcp = _getmbcp();

    ok(CTypeResult != NULL, "%s ctype locale restore failed\n", Name);
    ok(CollateResult != NULL, "%s collation locale restore failed\n", Name);
    ok(MbcpResult == 0 && CurrentMbcp == State->Mbcp,
       "%s code page restore failed: %d/%d expected %d\n",
       Name, MbcpResult, CurrentMbcp, State->Mbcp);
    ok(_mbctolower(0xc4) == State->LowerC4,
       "%s single-byte mapping changed from 0x%x to 0x%x\n",
       Name, State->LowerC4, _mbctolower(0xc4));

    free(State->CTypeLocale);
    free(State->CollateLocale);
    memset(State, 0, sizeof(*State));
}

static void RunMbstringLegacyIsolated(const char *TestName, const char *ChildName)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH + 64];
    intptr_t Result;
    DWORD Length;
    int IncomingMbcp;
    int IncomingLowerC4;
    int IncomingLower8E;

    Length = GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    ok(Length != 0 && Length < ARRAY_SIZE(ExePath),
       "%s executable path query failed\n", TestName);
    if (!Length || Length >= ARRAY_SIZE(ExePath))
        return;
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" %s", ExePath, ChildName);
    IncomingMbcp = _getmbcp();
    IncomingLowerC4 = _mbctolower(0xc4);
    IncomingLower8E = _mbctolower(0x8e);
    if (!SetEnvironmentVariableA("UCRTBASE_MBSTRING_LEGACY_ISOLATED", "1"))
    {
        ok(0, "%s isolation environment setup failed\n", TestName);
        return;
    }
    Result = _spawnl(_P_WAIT, ExePath, CommandLine, NULL);
    SetEnvironmentVariableA("UCRTBASE_MBSTRING_LEGACY_ISOLATED", NULL);
    ok(Result != -1, "%s isolated child spawn failed with errno %d\n", TestName, errno);
    if (Result != -1)
        ok_int((int)Result, 0);
    ok(_getmbcp() == IncomingMbcp,
       "%s parent code page changed from %d to %d\n", TestName, IncomingMbcp, _getmbcp());
    ok(_mbctolower(0xc4) == IncomingLowerC4,
       "%s parent c4 mapping changed from 0x%x to 0x%x\n", TestName, IncomingLowerC4, _mbctolower(0xc4));
    ok(_mbctolower(0x8e) == IncomingLower8E,
       "%s parent 8e mapping changed from 0x%x to 0x%x\n", TestName, IncomingLower8E, _mbctolower(0x8e));
}

static inline void CheckMbstringPointer(const char *Label,
                                 const unsigned char *Base,
                                 const unsigned char *Result,
                                 int ExpectedOffset)
{
    int Match;

    if (ExpectedOffset < 0)
        Match = Result == NULL;
    else
        Match = Result == Base + ExpectedOffset;
    ok(Match, "%s returned %p, expected offset %d\n",
       Label, (const void *)Result, ExpectedOffset);
}

#endif
