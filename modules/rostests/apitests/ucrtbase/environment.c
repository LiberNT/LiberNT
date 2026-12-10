/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for plain environment variable access and duplication
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "envdir_testlib.h"

static void CheckPutA(const char *Label, const char *Option, int ExpectedResult,
                      int ExpectedErrno, unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _putenv(Option);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, 7, ExpectedHandlerCalls);
}

static void CheckPutW(const char *Label, const wchar_t *Option, int ExpectedResult,
                      int ExpectedErrno, unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _wputenv(Option);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, 7, ExpectedHandlerCalls);
}

static void CheckGetA(const char *Label, const char *Name, const char *Expected,
                      int ExpectedErrno, unsigned ExpectedHandlerCalls)
{
    char *Value;
    ResetEnvDirState();
    Value = getenv(Name);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno=%lu expected=7\n", Label, (unsigned long)_doserrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
    if (!Expected)
        ok(Value == NULL, "%s value=%s expected null\n", Label, Value ? Value : "<null>");
    else
        ok(Value && !strcmp(Value, Expected), "%s value=%s expected=%s\n",
           Label, Value ? Value : "<null>", Expected);
}

static void CheckGetW(const char *Label, const wchar_t *Name, const wchar_t *Expected,
                      int ExpectedErrno, unsigned ExpectedHandlerCalls)
{
    wchar_t *Value;
    ResetEnvDirState();
    Value = _wgetenv(Name);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno=%lu expected=7\n", Label, (unsigned long)_doserrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
    if (!Expected)
        ok(Value == NULL, "%s value is not null\n", Label);
    else
        ok(Value && !wcscmp(Value, Expected), "%s wide value differs\n", Label);
}

static void CheckDupA(const char *Label, const char *Name, int ExpectedResult,
                      int ExpectedErrno, unsigned ExpectedHandlerCalls,
                      int ExpectValue, size_t ExpectedCount, const char *Expected)
{
    char *Value = (char *)0x1234;
    size_t Count = 77;
    errno_t Result;

    ResetEnvDirState();
    Result = _dupenv_s(&Value, &Count, Name);
    ok(Result == ExpectedResult, "%s result=%d expected=%d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno=%lu expected=7\n", Label, (unsigned long)_doserrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
    ok((Value != NULL) == ExpectValue, "%s allocated=%d expected=%d\n", Label, Value != NULL, ExpectValue);
    ok(Count == ExpectedCount, "%s count=%u expected=%u\n", Label, (unsigned)Count, (unsigned)ExpectedCount);
    if (Expected)
        ok(Value && !strcmp(Value, Expected), "%s value differs\n", Label);
    else
        ok(Value == NULL, "%s value is not null\n", Label);
    free(Value);
}

static void CheckDupW(const char *Label, const wchar_t *Name, int ExpectedResult,
                      size_t ExpectedCount, const wchar_t *Expected)
{
    wchar_t *Value = (wchar_t *)0x1234;
    size_t Count = 77;
    errno_t Result;

    ResetEnvDirState();
    Result = _wdupenv_s(&Value, &Count, Name);
    ok(Result == ExpectedResult, "%s result=%d expected=%d\n", Label, Result, ExpectedResult);
    ok(errno == 7, "%s errno=%d expected=7\n", Label, errno);
    ok((unsigned long)_doserrno == 7, "%s doserrno=%lu expected=7\n", Label, (unsigned long)_doserrno);
    ok(EnvDirHandlerCalls == 0, "%s handler=%u expected=0\n", Label, EnvDirHandlerCalls);
    ok(Count == ExpectedCount, "%s count=%u expected=%u\n", Label, (unsigned)Count, (unsigned)ExpectedCount);
    if (Expected)
        ok(Value && !wcscmp(Value, Expected), "%s wide value differs\n", Label);
    else
        ok(Value == NULL, "%s value is not null\n", Label);
    free(Value);
}

START_TEST(environment)
{
    _invalid_parameter_handler OldHandler;
    char HiddenName[] = "=C:";
    char InitialCwd[MAX_PATH];
    char *Value;
    size_t Count;
    errno_t Result;

    OldHandler = _set_invalid_parameter_handler(EnvDirInvalidHandler);

    CheckPutA("puta-null", NULL, -1, EINVAL, 1);
    CheckPutA("puta-empty", "", -1, EINVAL, 0);
    CheckPutA("puta-noname", "=value", -1, EINVAL, 0);
    CheckPutA("puta-noequals", "UCRTENVNOEQUALS", -1, EINVAL, 0);

    CheckPutA("puta-set1", "UCRTENVX=one", 0, 7, 0);
    CheckGetA("geta-exact", "UCRTENVX", "one", 7, 0);
    CheckGetA("geta-lower", "ucrtenvx", "one", 7, 0);
    CheckGetA("geta-missing", "UCRTENVMISSING", NULL, 7, 0);
    CheckGetA("geta-empty", "", NULL, 7, 0);
    CheckGetA("geta-null", NULL, NULL, EINVAL, 1);
    CheckGetW("getw-cross", L"UCRTENVX", L"one", 7, 0);
    CheckGetW("getw-crosslower", L"ucrtenvx", L"one", 7, 0);

    CheckPutA("puta-replacecase", "ucrtenvx=two", 0, 7, 0);
    CheckGetA("geta-afterreplace", "UCRTENVX", "two", 7, 0);
    CheckGetW("getw-afterreplace", L"UCRTENVX", L"two", 7, 0);

    CheckPutW("putw-set", L"UCRTENVW=wide", 0, 7, 0);
    CheckGetA("geta-crosswide", "UCRTENVW", "wide", 7, 0);
    CheckGetW("getw-exactwide", L"UCRTENVW", L"wide", 7, 0);

    CheckPutA("puta-equals", "UCRTENVZ=a=b=c", 0, 7, 0);
    CheckGetA("geta-equals", "UCRTENVZ", "a=b=c", 7, 0);

    CheckPutA("puta-delete", "UCRTENVX=", 0, 7, 0);
    CheckGetA("geta-deleted", "UCRTENVX", NULL, 7, 0);
    CheckGetW("getw-deleted", L"UCRTENVX", NULL, 7, 0);

    CheckPutW("putw-delete", L"UCRTENVW=", 0, 7, 0);
    CheckGetA("geta-wdeleted", "UCRTENVW", NULL, 7, 0);
    CheckGetW("getw-wdeleted", L"UCRTENVW", NULL, 7, 0);

    Value = (char *)0x1234;
    Count = 77;
    ResetEnvDirState();
    Result = _dupenv_s(NULL, &Count, "UCRTENVZ");
    ok(Result == EINVAL, "dupa-nullout result=%d expected=%d\n", Result, EINVAL);
    ok(errno == EINVAL, "dupa-nullout errno=%d expected=%d\n", errno, EINVAL);
    ok(EnvDirHandlerCalls == 1, "dupa-nullout handler=%u expected=1\n", EnvDirHandlerCalls);
    ok(Count == 77, "dupa-nullout count=%u expected=77\n", (unsigned)Count);

    Value = NULL;
    ResetEnvDirState();
    Result = _dupenv_s(&Value, NULL, "UCRTENVZ");
    ok(Result == 0, "dupa-nullcount result=%d expected=0\n", Result);
    ok(errno == 7, "dupa-nullcount errno=%d expected=7\n", errno);
    ok(Value && !strcmp(Value, "a=b=c"), "dupa-nullcount value differs\n");
    free(Value);

    CheckDupA("dupa-nullname", NULL, EINVAL, EINVAL, 1, FALSE, 0, NULL);
    CheckDupA("dupa-missing", "UCRTENVMISSING", 0, 7, 0, FALSE, 0, NULL);
    CheckDupA("dupa-value", "UCRTENVZ", 0, 7, 0, TRUE, 6, "a=b=c");
    CheckDupA("dupa-lower", "ucrtenvz", 0, 7, 0, TRUE, 6, "a=b=c");
    CheckDupW("dupw-cross", L"UCRTENVZ", 0, 6, L"a=b=c");
    CheckDupW("dupw-missing", L"UCRTENVMISSING", 0, 0, NULL);

    if (_getcwd(InitialCwd, ARRAYSIZE(InitialCwd)) && InitialCwd[0])
        HiddenName[1] = InitialCwd[0];
    CheckGetA("geta-hidden", HiddenName, NULL, 7, 0);

    _set_invalid_parameter_handler(OldHandler);
}
