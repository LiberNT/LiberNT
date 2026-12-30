/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio file reopening, descriptor adoption, and temporary files
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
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
        ok(ResultDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, ResultDosErrno, (int)(dos_error)); \
        ok(ResultHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, ResultHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

#define CHECK_PTR(label, expression, expected, error_value, dos_error, handler_count) \
    do \
    { \
        void *Result; \
        int ResultErrno; \
        unsigned long ResultDosErrno; \
        unsigned ResultHandlerCalls; \
        ResetState(); \
        Result = (void *)(expression); \
        ResultErrno = errno; \
        ResultDosErrno = (unsigned long)_doserrno; \
        ResultHandlerCalls = HandlerCalls; \
        ok(Result == (void *)(expected), \
           "%s returned %p, expected %p\n", \
           label, Result, (void *)(expected)); \
        ok(ResultErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, ResultErrno, (error_value)); \
        ok(ResultDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, ResultDosErrno, (int)(dos_error)); \
        ok(ResultHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, ResultHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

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

static void CheckTmpNameShape(const char *Label, const char *Name, char ExpectedPrefix)
{
    const char *Base1 = strrchr(Name, '\\');
    const char *Base2 = strrchr(Name, '/');
    const char *Base;
    const unsigned char *p;
    int HasDot = 0;
    int AlphaNumeric = 1;

    if (Base1)
        Base = Base1 + 1;
    else if (Base2)
        Base = Base2 + 1;
    else
        Base = Name;
    ok(strlen(Name) > 5 && strlen(Name) < L_tmpnam,
       "%s length %u is outside the temporary-name bounds\n",
       Label, (unsigned)strlen(Name));
    ok(Base[0] == ExpectedPrefix, "%s prefix is %c, expected %c\n",
       Label, Base[0], ExpectedPrefix);
    for (p = (const unsigned char *)Base; *p; ++p)
    {
        if (*p == '.')
            HasDot = 1;
        else if (!isalnum(*p))
            AlphaNumeric = 0;
    }
    ok(HasDot, "%s has no unique-name dot\n", Label);
    ok(AlphaNumeric, "%s contains a nonalphanumeric file character\n", Label);
}

static void TestFreopen(void)
{
    static const unsigned char ABytes[] = { 'a' };
    static const unsigned char BBytes[] = { 'b' };
    static const unsigned char WBytes[] = { 'w' };
    FILE *Stream;
    FILE *Reopened;

    Stream = fopen("stdio-reopen-a.tmp", "wb");
    ok(Stream != NULL, "failed to create the first reopen stream\n");
    if (!Stream)
        return;

    CHECK_LL("write before freopen", fputc('a', Stream), 'a', 7, 7, 0);
    ResetState();
    Reopened = freopen("stdio-reopen-b.tmp", "wb", Stream);
    ok(Reopened == Stream, "freopen returned %p, expected the same stream %p\n",
       Reopened, Stream);
    ok(errno == 7, "freopen success errno is %d, expected 7\n", errno);
    ok((unsigned long)_doserrno == 7, "freopen success doserrno is %lu, expected 7\n",
       (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "freopen success invoked the handler %u times\n", HandlerCalls);
    if (Reopened)
    {
        CHECK_LL("write after freopen", fputc('b', Reopened), 'b', 7, 7, 0);
        ok(fclose(Reopened) == 0, "failed to close the reopened stream\n");
    }
    CheckFileBytes("first reopened file", "stdio-reopen-a.tmp", ABytes, sizeof(ABytes));
    CheckFileBytes("second reopened file", "stdio-reopen-b.tmp", BBytes, sizeof(BBytes));

    Stream = fopen("stdio-reopen-a.tmp", "wb");
    ok(Stream != NULL, "failed to create the invalid reopen stream\n");
    if (Stream)
    {
        CHECK_PTR("freopen rejects a null name", freopen(NULL, "r", Stream),
                  NULL, EBADF, 7, 0);
        CHECK_PTR("freopen rejects an empty name", freopen("", "r", Stream),
                  NULL, EINVAL, 7, 0);
        CHECK_PTR("freopen rejects a null mode", freopen("stdio-reopen-a.tmp", NULL, Stream),
                  NULL, EINVAL, 7, 1);
        CHECK_PTR("freopen rejects an invalid mode", freopen("stdio-reopen-a.tmp", "bad", Stream),
                  NULL, EINVAL, 7, 1);
        fclose(Stream);
    }
    CHECK_PTR("freopen rejects a null stream", freopen("stdio-reopen-a.tmp", "r", NULL),
              NULL, EINVAL, 7, 1);

    Stream = fopen("stdio-reopen-a.tmp", "wb");
    ok(Stream != NULL, "failed to create the missing-file reopen stream\n");
    if (Stream)
    {
        CHECK_PTR("freopen reports a missing input file",
                  freopen("no-such-directory\\missing.tmp", "r", Stream),
                  NULL, ENOENT, 3, 0);
    }

    Stream = fopen("stdio-wreopen-a.tmp", "wb");
    ok(Stream != NULL, "failed to create the wide reopen seed\n");
    if (Stream)
    {
        fclose(Stream);
        Stream = fopen("stdio-wreopen-a.tmp", "rb");
        ok(Stream != NULL, "failed to open the wide reopen stream\n");
    }
    if (Stream)
    {
        ResetState();
        Reopened = _wfreopen(L"stdio-wreopen-b.tmp", L"wb", Stream);
        ok(Reopened == Stream, "_wfreopen returned %p, expected the same stream %p\n",
           Reopened, Stream);
        ok(errno == 7, "_wfreopen success errno is %d, expected 7\n", errno);
        ok((unsigned long)_doserrno == 7, "_wfreopen success doserrno is %lu, expected 7\n",
           (unsigned long)_doserrno);
        ok(HandlerCalls == 0, "_wfreopen success invoked the handler %u times\n", HandlerCalls);
        if (Reopened)
        {
            CHECK_LL("write after _wfreopen", fputc('w', Reopened), 'w', 7, 7, 0);
            fclose(Reopened);
        }
        CheckFileBytes("wide reopened file", "stdio-wreopen-b.tmp", WBytes, sizeof(WBytes));
    }

    _unlink("stdio-reopen-a.tmp");
    _unlink("stdio-reopen-b.tmp");
    _unlink("stdio-wreopen-a.tmp");
    _unlink("stdio-wreopen-b.tmp");
}

static void TestFdopen(void)
{
    static const unsigned char FdBytes[] = { 'd' };
    FILE *Stream;
    int Fd;

    _unlink("stdio-fdopen.tmp");
    Fd = _open("stdio-fdopen.tmp", _O_RDWR | _O_CREAT | _O_TRUNC,
               _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "failed to create the fdopen descriptor\n");
    if (Fd >= 0)
    {
        ResetState();
        Stream = _fdopen(Fd, "r+");
        ok(Stream != NULL, "_fdopen adoption returned null\n");
        ok(errno == 7, "_fdopen success errno is %d, expected 7\n", errno);
        ok((unsigned long)_doserrno == 7, "_fdopen success doserrno is %lu, expected 7\n",
           (unsigned long)_doserrno);
        ok(HandlerCalls == 0, "_fdopen success invoked the handler %u times\n", HandlerCalls);
        if (Stream)
        {
            ok(_fileno(Stream) == Fd, "_fileno is %d, expected descriptor %d\n",
               _fileno(Stream), Fd);
            CHECK_LL("write through an adopted descriptor", fputc('d', Stream), 'd', 7, 7, 0);
            CHECK_LL("flush an adopted descriptor", fflush(Stream), 0, 7, 7, 0);
            CheckFileBytes("adopted descriptor bytes", "stdio-fdopen.tmp",
                           FdBytes, sizeof(FdBytes));
            fclose(Stream);
            CHECK_LL("closing a stdio stream closes its descriptor", _close(Fd),
                     -1, EBADF, 0, 1);
        }
        else
        {
            _close(Fd);
        }
    }

    Fd = _open("stdio-fdopen.tmp", _O_RDWR);
    ok(Fd >= 0, "failed to reopen the invalid-mode descriptor\n");
    if (Fd >= 0)
    {
        CHECK_PTR("_fdopen rejects a null mode", _fdopen(Fd, NULL), NULL, EINVAL, 7, 1);
        CHECK_PTR("_fdopen rejects an invalid mode", _fdopen(Fd, "bad"), NULL, EINVAL, 7, 1);
        _close(Fd);
    }
    CHECK_PTR("_fdopen rejects a negative descriptor", _fdopen(-1, "r"),
              NULL, EBADF, 7, 1);
    CHECK_PTR("_fdopen rejects a large descriptor", _fdopen(9999, "r"),
              NULL, EBADF, 7, 1);

    Fd = _open("stdio-fdopen.tmp", _O_RDWR);
    ok(Fd >= 0, "failed to reopen the wide descriptor\n");
    if (Fd >= 0)
    {
        ResetState();
        Stream = _wfdopen(Fd, L"r+");
        ok(Stream != NULL, "_wfdopen adoption returned null\n");
        ok(errno == 7, "_wfdopen success errno is %d, expected 7\n", errno);
        ok((unsigned long)_doserrno == 7, "_wfdopen success doserrno is %lu, expected 7\n",
           (unsigned long)_doserrno);
        ok(HandlerCalls == 0, "_wfdopen success invoked the handler %u times\n", HandlerCalls);
        if (Stream)
            fclose(Stream);
        else
            _close(Fd);
    }

    _unlink("stdio-fdopen.tmp");
}

static void TestTemporaryFiles(void)
{
    char Custom[L_tmpnam];
    char *Name;
    FILE *Stream;

    ResetState();
    Stream = tmpfile();
    ok(Stream != NULL, "tmpfile returned null\n");
    ok(errno == 7, "tmpfile success errno is %d, expected 7\n", errno);
    ok((unsigned long)_doserrno == 7, "tmpfile success doserrno is %lu, expected 7\n",
       (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "tmpfile success invoked the handler %u times\n", HandlerCalls);
    if (Stream)
    {
        CHECK_LL("write to a temporary file", fputc('z', Stream), 'z', 7, 7, 0);
        ok(fflush(Stream) == 0, "failed to flush the temporary file\n");
        rewind(Stream);
        CHECK_LL("read back a temporary-file byte", fgetc(Stream), 'z', 7, 7, 0);
        CHECK_LL("_rmtmp closes one temporary stream", _rmtmp(), 1, 7, 7, 0);
    }

    Stream = tmpfile();
    ok(Stream != NULL, "second tmpfile returned null\n");
    if (Stream)
        fclose(Stream);
    CHECK_LL("_rmtmp ignores already-closed streams", _rmtmp(), 0, 7, 7, 0);

    ResetState();
    Name = tmpnam(NULL);
    ok(Name != NULL, "tmpnam null returned null\n");
    ok(errno == 7, "tmpnam null errno is %d, expected 7\n", errno);
    ok((unsigned long)_doserrno == 2, "tmpnam null doserrno is %lu, expected 2\n",
       (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "tmpnam null invoked the handler %u times\n", HandlerCalls);
    if (Name)
        CheckTmpNameShape("tmpnam static name", Name, 's');

    memset(Custom, '?', sizeof(Custom));
    ResetState();
    Name = tmpnam(Custom);
    ok(Name == Custom, "tmpnam custom returned %p, expected %p\n", Name, Custom);
    ok(errno == 7, "tmpnam custom errno is %d, expected 7\n", errno);
    ok((unsigned long)_doserrno == 2, "tmpnam custom doserrno is %lu, expected 2\n",
       (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "tmpnam custom invoked the handler %u times\n", HandlerCalls);
    if (Name)
        CheckTmpNameShape("tmpnam custom name", Name, 's');
}

START_TEST(stdio_file_reopen)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestFreopen();
    TestFdopen();
    TestTemporaryFiles();
    _set_invalid_parameter_handler(OldHandler);
}
