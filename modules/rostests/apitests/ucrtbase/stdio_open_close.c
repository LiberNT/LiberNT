/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio file opening, sharing, encoding modes, and closing
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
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

#define CHECK_PTR(label, expression, expected, error_value, dos_error, handler_count) \
    do \
    { \
        void *CheckedPointer; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        CheckedPointer = (void *)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedPointer == (void *)(expected), \
           "%s returned %p, expected %p\n", \
           label, CheckedPointer, (void *)(expected)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, CheckedDosErrno, (int)(dos_error)); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

static void CheckSuccessState(const char *Label, int ExpectedErrno,
                              int ExpectedDosErrno, unsigned ExpectedHandlerCalls)
{
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == (unsigned long)ExpectedDosErrno,
       "%s doserrno is %lu, expected %d\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(HandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, HandlerCalls, ExpectedHandlerCalls);
}

static FILE *OpenNarrowChecked(const char *Label, const char *Name, const char *Mode,
                               int ExpectedErrno, int ExpectedDosErrno)
{
    FILE *Stream;

    ResetState();
    Stream = fopen(Name, Mode);
    ok(Stream != NULL, "%s returned null\n", Label);
    CheckSuccessState(Label, ExpectedErrno, ExpectedDosErrno, 0);
    return Stream;
}

static FILE *FsOpenChecked(const char *Label, const char *Name, const char *Mode, int ShareMode)
{
    FILE *Stream;

    ResetState();
    Stream = _fsopen(Name, Mode, ShareMode);
    ok(Stream != NULL, "%s returned null\n", Label);
    CheckSuccessState(Label, 7, 7, 0);
    return Stream;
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

static void SeedFile(const char *Name, const char *Text)
{
    FILE *Stream = fopen(Name, "wb");

    ok(Stream != NULL, "failed to seed %s\n", Name);
    if (!Stream)
        return;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
}

static void RemoveTestFiles(void)
{
    _unlink("stdio-open-a.tmp");
    _unlink("stdio-open-b.tmp");
}

static void TestOpenValidation(void)
{
    static const char *const ValidModes[] =
    {
        "r", " r", "rb", "r b", "r+b",
        "w, ccs = UTF-8", "w,ccs=utf-8", "w,ccs=UTF-16LE",
        "w,ccs=UNICODE", "wx", "wbx+", "rNNN"
    };
    static const char *const InvalidModes[] =
    {
        "", "z", "r++", "rbb", "rbt", "rcc", "rnn", "rcn",
        "rss", "rrr", "rSR", "rtt", "rdd", "rx", "r,", "r,ccs",
        "r,ccs=", "r,CCS=UTF-8", "r,ccs=UTF8", "r,ccs=UTF-8x",
        "rTT", "rDD"
    };
    size_t Index;
    FILE *Stream;
    char Label[96];

    CHECK_PTR("fopen rejects a null name", fopen(NULL, "r"), NULL, EINVAL, 7, 1);
    CHECK_PTR("fopen rejects a null mode", fopen("stdio-open-a.tmp", NULL), NULL, EINVAL, 7, 1);
    CHECK_PTR("fopen rejects an empty name", fopen("", "r"), NULL, EINVAL, 7, 0);
    CHECK_PTR("fopen rejects an empty mode", fopen("stdio-open-a.tmp", ""), NULL, EINVAL, 7, 1);
    CHECK_PTR("fopen reports a missing input file",
              fopen("no-such-directory\\missing.tmp", "r"), NULL, ENOENT, 3, 0);

    for (Index = 0; Index < sizeof(ValidModes) / sizeof(ValidModes[0]); ++Index)
    {
        sprintf(Label, "fopen accepts mode %.40s", ValidModes[Index]);
        if (strchr(ValidModes[Index], 'w'))
            _unlink("stdio-open-a.tmp");
        else
            SeedFile("stdio-open-a.tmp", "abc");
        Stream = OpenNarrowChecked(Label, "stdio-open-a.tmp", ValidModes[Index], 7, 7);
        if (Stream)
            fclose(Stream);
        _unlink("stdio-open-a.tmp");
    }

    for (Index = 0; Index < sizeof(InvalidModes) / sizeof(InvalidModes[0]); ++Index)
    {
        sprintf(Label, "fopen rejects mode %.40s", InvalidModes[Index]);
        SeedFile("stdio-open-a.tmp", "abc");
        CHECK_PTR(Label, fopen("stdio-open-a.tmp", InvalidModes[Index]), NULL, EINVAL, 7, 1);
        _unlink("stdio-open-a.tmp");
    }

    SeedFile("stdio-open-a.tmp", "abc");
    CHECK_PTR("exclusive create rejects an existing file",
              fopen("stdio-open-a.tmp", "wxx"), NULL, EEXIST, 80, 0);
    _unlink("stdio-open-a.tmp");
}

static void TestOpenModes(void)
{
    static const unsigned char XBytes[] = { 'x' };
    static const unsigned char NBytes[] = { 'n' };
    static const unsigned char ZbcBytes[] = { 'z', 'b', 'c' };
    static const unsigned char QBytes[] = { 'q' };
    static const unsigned char AbcBytes[] = { 'a', 'b', 'c' };
    FILE *Stream;

    RemoveTestFiles();
    Stream = OpenNarrowChecked("fopen write creates a file", "stdio-open-a.tmp", "w", 7, 7);
    if (Stream)
    {
        CHECK_LL("write to a new file", fputc('x', Stream), 'x', 7, 7, 0);
        CHECK_LL("close a new file", fclose(Stream), 0, 7, 7, 0);
        CheckFileBytes("new file bytes", "stdio-open-a.tmp", XBytes, sizeof(XBytes));
    }

    SeedFile("stdio-open-a.tmp", "old");
    Stream = OpenNarrowChecked("fopen write truncates a file", "stdio-open-a.tmp", "w", 7, 7);
    if (Stream)
    {
        fputc('n', Stream);
        fclose(Stream);
        CheckFileBytes("truncated file bytes", "stdio-open-a.tmp", NBytes, sizeof(NBytes));
    }

    SeedFile("stdio-open-a.tmp", "abc");
    Stream = OpenNarrowChecked("fopen read-update opens a file", "stdio-open-a.tmp", "r+", 7, 7);
    if (Stream)
    {
        fputc('z', Stream);
        fclose(Stream);
        CheckFileBytes("read-update bytes", "stdio-open-a.tmp", ZbcBytes, sizeof(ZbcBytes));
    }

    SeedFile("stdio-open-a.tmp", "abc");
    Stream = OpenNarrowChecked("fopen write-update truncates a file", "stdio-open-a.tmp", "w+", 22, 131);
    if (Stream)
    {
        fputc('q', Stream);
        fflush(Stream);
        rewind(Stream);
        CHECK_LL("read after write-update reposition", fgetc(Stream), 'q', 7, 7, 0);
        fclose(Stream);
        CheckFileBytes("write-update bytes", "stdio-open-a.tmp", QBytes, sizeof(QBytes));
    }

    SeedFile("stdio-open-a.tmp", "ab");
    Stream = OpenNarrowChecked("fopen append opens a file", "stdio-open-a.tmp", "a", 7, 7);
    if (Stream)
    {
        fseek(Stream, 0, SEEK_SET);
        fputc('c', Stream);
        fclose(Stream);
        CheckFileBytes("append bytes", "stdio-open-a.tmp", AbcBytes, sizeof(AbcBytes));
    }

    SeedFile("stdio-open-a.tmp", "ab");
    Stream = OpenNarrowChecked("fopen append-update opens a file", "stdio-open-a.tmp", "a+", 7, 7);
    if (Stream)
    {
        CHECK_LL("append-update initially reads the first byte", fgetc(Stream), 'a', 7, 7, 0);
        fseek(Stream, 0, SEEK_SET);
        fputc('c', Stream);
        fclose(Stream);
        CheckFileBytes("append-update bytes", "stdio-open-a.tmp", AbcBytes, sizeof(AbcBytes));
    }
    RemoveTestFiles();
}

static void TestEncodedFiles(void)
{
    static const unsigned char Utf8BomOnly[] = { 0xef, 0xbb, 0xbf };
    static const unsigned char Utf16BomOnly[] = { 0xff, 0xfe };
    static const unsigned char NarrowBinary[] = { 'A' };
    static const unsigned char Utf8Wide[] = { 0xef, 0xbb, 0xbf, 'B' };
    static const unsigned char Utf16Wide[] = { 0xff, 0xfe, 'B', 0x00 };
    static const unsigned char BinaryWide[] = { 'B', 0x00 };
    static const struct
    {
        const char *Mode;
        const unsigned char *NarrowBytes;
        size_t NarrowLength;
        const unsigned char *WideBytes;
        size_t WideLength;
        int NarrowResult;
        int NarrowErrno;
        unsigned NarrowHandlerCalls;
    } Cases[] =
    {
        { "w,ccs=UTF-8", Utf8BomOnly, sizeof(Utf8BomOnly), Utf8Wide, sizeof(Utf8Wide), EOF, EINVAL, 1 },
        { "w,ccs=UTF-16LE", Utf16BomOnly, sizeof(Utf16BomOnly), Utf16Wide, sizeof(Utf16Wide), EOF, EINVAL, 1 },
        { "w,ccs=UNICODE", Utf16BomOnly, sizeof(Utf16BomOnly), Utf16Wide, sizeof(Utf16Wide), EOF, EINVAL, 1 },
        { "wt,ccs=UTF-8", Utf8BomOnly, sizeof(Utf8BomOnly), Utf8Wide, sizeof(Utf8Wide), EOF, EINVAL, 1 },
        { "wb,ccs=UTF-8", NarrowBinary, sizeof(NarrowBinary), BinaryWide, sizeof(BinaryWide), 'A', 7, 0 },
    };
    size_t Index;
    FILE *Stream;
    char Label[96];

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
    {
        _unlink("stdio-open-a.tmp");
        sprintf(Label, "encoded narrow open %u", (unsigned)Index);
        Stream = OpenNarrowChecked(Label, "stdio-open-a.tmp", Cases[Index].Mode, 7, 7);
        if (Stream)
        {
            sprintf(Label, "encoded narrow write %u", (unsigned)Index);
            CHECK_LL(Label, fputc('A', Stream), Cases[Index].NarrowResult,
                     Cases[Index].NarrowErrno, 7, Cases[Index].NarrowHandlerCalls);
            fclose(Stream);
            sprintf(Label, "encoded narrow bytes %u", (unsigned)Index);
            CheckFileBytes(Label, "stdio-open-a.tmp", Cases[Index].NarrowBytes,
                           Cases[Index].NarrowLength);
        }

        _unlink("stdio-open-a.tmp");
        sprintf(Label, "encoded wide open %u", (unsigned)Index);
        Stream = OpenNarrowChecked(Label, "stdio-open-a.tmp", Cases[Index].Mode, 7, 7);
        if (Stream)
        {
            sprintf(Label, "encoded wide write %u", (unsigned)Index);
            CHECK_LL(Label, fputwc(L'B', Stream), 'B', 7, 7, 0);
            fclose(Stream);
            sprintf(Label, "encoded wide bytes %u", (unsigned)Index);
            CheckFileBytes(Label, "stdio-open-a.tmp", Cases[Index].WideBytes,
                           Cases[Index].WideLength);
        }
    }
    RemoveTestFiles();
}

static void TestSharing(void)
{
    FILE *Shared;
    FILE *Second;

    SeedFile("stdio-open-a.tmp", "abc");
    Shared = FsOpenChecked("_fsopen deny-write opens", "stdio-open-a.tmp", "r", _SH_DENYWR);
    if (Shared)
    {
        ResetState();
        Second = fopen("stdio-open-a.tmp", "r");
        ok(Second != NULL, "deny-write still permits a read open\n");
        CheckSuccessState("deny-write read open", 7, 7, 0);
        if (Second)
            fclose(Second);
        CHECK_PTR("deny-write rejects a write open", fopen("stdio-open-a.tmp", "w"),
                  NULL, EACCES, 32, 0);
        fclose(Shared);
    }

    Shared = FsOpenChecked("_fsopen deny-read opens", "stdio-open-a.tmp", "r", _SH_DENYRD);
    if (Shared)
    {
        CHECK_PTR("deny-read rejects a read open", fopen("stdio-open-a.tmp", "r"),
                  NULL, EACCES, 32, 0);
        fclose(Shared);
    }

    Shared = FsOpenChecked("_fsopen deny-none opens", "stdio-open-a.tmp", "r", _SH_DENYNO);
    if (Shared)
    {
        ResetState();
        Second = fopen("stdio-open-a.tmp", "w");
        ok(Second != NULL, "deny-none permits a write open\n");
        CheckSuccessState("deny-none write open", 7, 7, 0);
        if (Second)
            fclose(Second);
        fclose(Shared);
    }

    ResetState();
    Shared = _wfsopen(L"stdio-open-a.tmp", L"r", _SH_DENYRW);
    ok(Shared != NULL, "_wfsopen deny-read-write returned null\n");
    CheckSuccessState("_wfsopen deny-read-write open", 7, 7, 0);
    if (Shared)
    {
        CHECK_PTR("deny-read-write rejects a read open", fopen("stdio-open-a.tmp", "r"),
                  NULL, EACCES, 32, 0);
        fclose(Shared);
    }
    RemoveTestFiles();
}

static void TestClose(void)
{
    static const unsigned char WBytes[] = { 'w' };
    static const unsigned char CloseABytes[] = { 'x' };
    static const unsigned char CloseBBytes[] = { 'y' };
    FILE *First;
    FILE *Second;
    FILE *Stream;

    RemoveTestFiles();
    CHECK_LL("fclose rejects a null stream", fclose(NULL), EOF, EINVAL, 7, 1);

    ResetState();
    Stream = _wfopen(L"stdio-open-b.tmp", L"w");
    ok(Stream != NULL, "_wfopen returned null\n");
    CheckSuccessState("_wfopen open", 7, 7, 0);
    if (Stream)
    {
        fputc('w', Stream);
        CHECK_LL("fclose closes a wide-opened stream", fclose(Stream), 0, 7, 7, 0);
        CheckFileBytes("wide-opened file bytes", "stdio-open-b.tmp", WBytes, sizeof(WBytes));
    }

    First = fopen("stdio-open-a.tmp", "w");
    Second = fopen("stdio-open-b.tmp", "w");
    ok(First != NULL && Second != NULL, "failed to open the closeall streams\n");
    if (First)
        fputc('x', First);
    if (Second)
        fputc('y', Second);
    CHECK_LL("_fcloseall closes two streams", _fcloseall(), 2, 7, 7, 0);
    CheckFileBytes("first closeall bytes", "stdio-open-a.tmp", CloseABytes, sizeof(CloseABytes));
    CheckFileBytes("second closeall bytes", "stdio-open-b.tmp", CloseBBytes, sizeof(CloseBBytes));
    RemoveTestFiles();
}

START_TEST(stdio_open_close)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestOpenValidation();
    TestOpenModes();
    TestEncodedFiles();
    TestSharing();
    TestClose();
    _set_invalid_parameter_handler(OldHandler);
}
