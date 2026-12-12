/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio flushing and buffering control
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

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

#define CHECK_LL(label, expression, result, error_value, handler_count) \
    do \
    { \
        long long Result; \
        int ResultErrno; \
        unsigned long ResultDosErrno; \
        unsigned ResultHandlerCalls; \
        ResetState(); \
        Result = (long long)(expression); \
        ResultErrno = errno; \
        ResultDosErrno = (unsigned long)_doserrno; \
        ResultHandlerCalls = HandlerCalls; \
        ok(Result == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, Result, (long long)(result)); \
        ok(ResultErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, ResultErrno, (error_value)); \
        ok(ResultDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, ResultDosErrno); \
        ok(ResultHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, ResultHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

static long long FileLength(const char *Name)
{
    HANDLE File;
    DWORD Length;

    File = CreateFileA(Name, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return -1;
    Length = GetFileSize(File, NULL);
    CloseHandle(File);
    return Length;
}

static void CheckFileLength(const char *Label,
                            const char *Name,
                            long long Expected)
{
    long long Actual = FileLength(Name);

    ok(Actual == Expected, "%s length is %lld, expected %lld\n",
       Label, Actual, Expected);
}

static void CheckBuffer(const char *Label,
                        const unsigned char *Actual,
                        const unsigned char *Expected,
                        size_t Length)
{
    ok(memcmp(Actual, Expected, Length) == 0,
       "%s bytes differ\n", Label);
}

static void CheckFileBytes(const char *Label,
                           const char *Name,
                           const unsigned char *Expected,
                           size_t ExpectedLength)
{
    unsigned char Actual[32];
    HANDLE File;
    DWORD Length = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Name, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened\n", Label);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    ok(ReadFile(File, Actual, sizeof(Actual), &Length, NULL) != FALSE,
       "%s could not be read\n", Label);
    CloseHandle(File);
    ok(Length == (DWORD)ExpectedLength, "%s is %lu bytes, expected %u\n",
       Label, (unsigned long)Length, (unsigned)ExpectedLength);
    CheckBuffer(Label, Actual, Expected, ExpectedLength);
}

static void TestFlush(void)
{
    FILE *Stream;

    Stream = fopen("stdio-flush.tmp", "wb");
    ok(Stream != NULL, "failed to create the flush stream\n");
    if (!Stream)
        return;

    CHECK_LL("write one buffered byte", fputc('x', Stream), 'x', 7, 0);
    CheckFileLength("buffered byte before fflush", "stdio-flush.tmp", 0);
    CHECK_LL("fflush writes the buffered byte", fflush(Stream), 0, 7, 0);
    CheckFileLength("buffered byte after fflush", "stdio-flush.tmp", 1);
    ok(fclose(Stream) == 0, "failed to close the flush stream\n");

    Stream = fopen("stdio-flush.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only flush stream\n");
    if (Stream)
    {
        CHECK_LL("fflush on a read-only stream succeeds", fflush(Stream), 0, 7, 0);
        fclose(Stream);
    }

    CHECK_LL("fflush null flushes output streams", fflush(NULL), 0, 7, 0);
    CHECK_LL("_flushall returns the open stream count", _flushall(), 3, 7, 0);
    _unlink("stdio-flush.tmp");
}

static void TestInvalidSetvbuf(void)
{
    FILE *Stream;

    Stream = fopen("stdio-invalid-buffer.tmp", "wb");
    ok(Stream != NULL, "failed to create the invalid-buffer stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf rejects an invalid type", setvbuf(Stream, NULL, 999, 8),
             -1, EINVAL, 1);
    CHECK_LL("setvbuf rejects a one-byte buffer", setvbuf(Stream, NULL, _IOFBF, 1),
             -1, EINVAL, 1);
    CHECK_LL("setvbuf rejects an oversized buffer",
             setvbuf(Stream, NULL, _IOFBF, (size_t)INT_MAX + 1),
             -1, EINVAL, 1);
    fclose(Stream);

    CHECK_LL("setvbuf rejects a null stream", setvbuf(NULL, NULL, _IONBF, 0),
             -1, EINVAL, 1);
    _unlink("stdio-invalid-buffer.tmp");
}

static void TestNoBuffering(void)
{
    FILE *Stream;

    Stream = fopen("stdio-nobuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the unbuffered stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf enables no buffering", setvbuf(Stream, NULL, _IONBF, 0), 0, 7, 0);
    CHECK_LL("write one unbuffered byte", fputc('a', Stream), 'a', 7, 0);
    CheckFileLength("unbuffered byte", "stdio-nobuf.tmp", 1);
    fclose(Stream);
    _unlink("stdio-nobuf.tmp");

    Stream = fopen("stdio-setbuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the setbuf stream\n");
    if (!Stream)
        return;

    setbuf(Stream, NULL);
    CHECK_LL("write one setbuf-unbuffered byte", fputc('s', Stream), 's', 7, 0);
    CheckFileLength("setbuf unbuffered byte", "stdio-setbuf.tmp", 1);
    fclose(Stream);
    _unlink("stdio-setbuf.tmp");
}

static void TestUserBuffering(void)
{
    static const unsigned char InitialBuffer[4] = { 0x7a, 0x7a, 0x7a, 0x7a };
    static const unsigned char BufferedThree[4] = { 'a', 'b', 'c', 0x7a };
    static const unsigned char WrappedBuffer[4] = { 'e', 0x7a, 0x7a, 0x7a };
    static const unsigned char WrappedFile[5] = { 'a', 'b', 'c', 'd', 'e' };
    unsigned char UserBuffer[16];
    FILE *Stream;

    memset(UserBuffer, 0x7a, sizeof(UserBuffer));
    Stream = fopen("stdio-userbuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the user-buffer stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf accepts a four-byte user buffer",
             setvbuf(Stream, (char *)UserBuffer, _IOFBF, 4), 0, 7, 0);
    CheckBuffer("user buffer initially unchanged", UserBuffer, InitialBuffer,
                sizeof(InitialBuffer));
    CHECK_LL("write three bytes to the user buffer", fputs("abc", Stream), 0, 7, 0);
    CheckFileLength("user-buffered bytes before fflush", "stdio-userbuf.tmp", 0);
    CheckBuffer("user buffer after three writes", UserBuffer, BufferedThree,
                sizeof(BufferedThree));
    CHECK_LL("fflush writes the user buffer", fflush(Stream), 0, 7, 0);
    CheckFileLength("user-buffered bytes after fflush", "stdio-userbuf.tmp", 3);
    CheckBuffer("user buffer remains after fflush", UserBuffer, BufferedThree,
                sizeof(BufferedThree));
    fclose(Stream);
    _unlink("stdio-userbuf.tmp");

    memset(UserBuffer, 0x7a, sizeof(UserBuffer));
    Stream = fopen("stdio-oddbuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the odd-size user-buffer stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf rounds an odd size down",
             setvbuf(Stream, (char *)UserBuffer, _IOFBF, 5), 0, 7, 0);
    CHECK_LL("write five bytes through a four-byte buffer", fputs("abcde", Stream), 0, 7, 0);
    CheckFileLength("filled user buffer before close", "stdio-oddbuf.tmp", 4);
    CheckBuffer("wrapped user buffer", UserBuffer, WrappedBuffer, sizeof(WrappedBuffer));
    fclose(Stream);
    CheckFileLength("odd-size user buffer after close", "stdio-oddbuf.tmp", 5);
    CheckFileBytes("odd-size user buffer contents", "stdio-oddbuf.tmp",
                   WrappedFile, sizeof(WrappedFile));
    _unlink("stdio-oddbuf.tmp");
}

static void TestCrtAndLineBuffering(void)
{
    FILE *Stream;

    Stream = fopen("stdio-linebuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the line-buffer stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf accepts line buffering", setvbuf(Stream, NULL, _IOLBF, 8), 0, 7, 0);
    CHECK_LL("write a newline to a line buffer", fputs("a\n", Stream), 0, 7, 0);
    CheckFileLength("line buffering does not flush newline", "stdio-linebuf.tmp", 0);
    CHECK_LL("fflush writes the line buffer", fflush(Stream), 0, 7, 0);
    CheckFileLength("line buffer after fflush", "stdio-linebuf.tmp", 2);
    fclose(Stream);
    _unlink("stdio-linebuf.tmp");

    Stream = fopen("stdio-crtbuf.tmp", "wb");
    ok(Stream != NULL, "failed to create the CRT-buffer stream\n");
    if (!Stream)
        return;

    CHECK_LL("setvbuf accepts a CRT buffer", setvbuf(Stream, NULL, _IOFBF, 4), 0, 7, 0);
    CHECK_LL("write one byte to the CRT buffer", fputc('q', Stream), 'q', 7, 0);
    CheckFileLength("CRT buffer before setvbuf", "stdio-crtbuf.tmp", 0);
    CHECK_LL("setvbuf flushes pending output", setvbuf(Stream, NULL, _IONBF, 0), 0, 7, 0);
    CheckFileLength("CRT buffer after setvbuf", "stdio-crtbuf.tmp", 1);
    fclose(Stream);
    _unlink("stdio-crtbuf.tmp");
}

START_TEST(stdio_buffering)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestFlush();
    TestInvalidSetvbuf();
    TestNoBuffering();
    TestUserBuffering();
    TestCrtAndLineBuffering();
    _set_invalid_parameter_handler(OldHandler);
}
