/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio EOF and error state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression,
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
    ++HandlerCalls;
}

static void ResetState(void)
{
    errno = 7;
    _doserrno = 7;
    HandlerCalls = 0;
}

#define CHECK_LL(label, expression, result, error_value, dos_error, handler_count) \
    do \
    { \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, CheckedDosErrno, (int)(dos_error)); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

#define CHECK_VOID(label, expression, error_value, dos_error, handler_count) \
    do \
    { \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        expression; \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, CheckedDosErrno, (int)(dos_error)); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

static void SeedFile(const char *Name, const char *Text)
{
    FILE *Stream = fopen(Name, "wb");

    ok(Stream != NULL, "failed to seed %s\n", Name);
    if (!Stream)
        return;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
}

static void TestNullStreams(void)
{
    CHECK_LL("feof rejects a null stream", feof(NULL), 0, EINVAL, 7, 1);
    CHECK_LL("ferror rejects a null stream", ferror(NULL), 0, EINVAL, 7, 1);
    CHECK_VOID("clearerr rejects a null stream", clearerr(NULL), EINVAL, 7, 1);
    CHECK_LL("clearerr_s rejects a null stream", clearerr_s(NULL), EINVAL, EINVAL, 7, 1);
}

static void TestEofState(void)
{
    FILE *Stream;

    _unlink("stdio-state-a.tmp");
    SeedFile("stdio-state-a.tmp", "ab");
    Stream = fopen("stdio-state-a.tmp", "rb");
    ok(Stream != NULL, "failed to open the EOF test stream\n");
    if (!Stream)
        return;

    CHECK_LL("initial feof is clear", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("initial ferror is clear", ferror(Stream), 0, 7, 7, 0);
    ok(fgetc(Stream) == 'a', "failed to read the first EOF-test byte\n");
    ok(fgetc(Stream) == 'b', "failed to read the second EOF-test byte\n");
    CHECK_LL("reading at EOF returns EOF", fgetc(Stream), EOF, 7, 7, 0);
    CHECK_LL("EOF sets feof", feof(Stream), 1, 7, 7, 0);
    CHECK_LL("EOF does not set ferror", ferror(Stream), 0, 7, 7, 0);

    CHECK_VOID("clearerr clears EOF", clearerr(Stream), 7, 7, 0);
    CHECK_LL("clearerr clears the feof result", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("clearerr preserves the clear ferror result", ferror(Stream), 0, 7, 7, 0);
    CHECK_LL("EOF can be observed again", fgetc(Stream), EOF, 7, 7, 0);
    CHECK_LL("EOF is set again", feof(Stream), 1, 7, 7, 0);

    CHECK_LL("write to a read-only stream fails", fputc('x', Stream), EOF, EBADF, 7, 0);
    CHECK_LL("write failure sets ferror", ferror(Stream), 1, 7, 7, 0);
    CHECK_LL("write failure preserves feof", feof(Stream), 1, 7, 7, 0);
    CHECK_VOID("clearerr clears EOF and write error", clearerr(Stream), 7, 7, 0);
    CHECK_LL("clearerr clears the write ferror result", ferror(Stream), 0, 7, 7, 0);
    CHECK_LL("clearerr clears the EOF result after write error", feof(Stream), 0, 7, 7, 0);

    CHECK_LL("write error can be observed again", fputc('x', Stream), EOF, EBADF, 7, 0);
    CHECK_LL("write error is set again", ferror(Stream), 1, 7, 7, 0);
    CHECK_LL("clearerr_s succeeds", clearerr_s(Stream), 0, 7, 7, 0);
    CHECK_LL("clearerr_s clears ferror", ferror(Stream), 0, 7, 7, 0);
    fclose(Stream);
    _unlink("stdio-state-a.tmp");
}

static void TestWriteOnlyReadError(void)
{
    FILE *Stream;

    _unlink("stdio-state-a.tmp");
    Stream = fopen("stdio-state-a.tmp", "wb");
    ok(Stream != NULL, "failed to open the write-only test stream\n");
    if (!Stream)
        return;

    CHECK_LL("read from a write-only stream fails", fgetc(Stream), EOF, 7, 7, 0);
    CHECK_LL("read failure sets ferror", ferror(Stream), 1, 7, 7, 0);
    CHECK_LL("read failure does not set feof", feof(Stream), 0, 7, 7, 0);
    CHECK_VOID("clearerr clears the read error", clearerr(Stream), 7, 7, 0);
    CHECK_LL("read error is clear after clearerr", ferror(Stream), 0, 7, 7, 0);
    fclose(Stream);
    _unlink("stdio-state-a.tmp");
}

START_TEST(stdio_stream_state)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestNullStreams();
    TestEofState();
    TestWriteOnlyReadError();
    _set_invalid_parameter_handler(OldHandler);
}
