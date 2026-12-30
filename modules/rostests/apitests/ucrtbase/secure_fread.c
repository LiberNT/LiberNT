/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test secure binary stream input validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef size_t (__cdecl *ReadFn)(void *, size_t, size_t, size_t, FILE *);

static unsigned InvalidParameters;
static ReadFn CurrentRead;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void MakeInput(void)
{
    FILE *File = fopen("secure-fread-input.bin", "wb");
    unsigned char Data[64];
    size_t Written = 0;
    int i;

    ok(File != NULL, "input file creation failed\n");
    if (File == NULL)
        return;
    for (i = 0; i < 64; ++i)
        Data[i] = (unsigned char)(i + 1);
    Written = fwrite(Data, 1, sizeof(Data), File);
    ok(Written == sizeof(Data), "input file wrote %lu bytes\n", (unsigned long)Written);
    fclose(File);
}

static int OutputOk(const unsigned char *Buffer, size_t ZeroCount,
                    unsigned int CopyStart, size_t CopyCount)
{
    int i;

    for (i = 0; i < 16; ++i)
    {
        unsigned char Expected = 0x55;

        if ((size_t)i < ZeroCount)
            Expected = 0;
        else if ((size_t)i < CopyCount)
            Expected = (unsigned char)(CopyStart + i);
        if (Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static void CheckRead(const char *Label, size_t BufferSize, size_t ElementSize,
                      size_t ElementCount, int NullBuffer, int NullStream,
                      int Prime, int Unbuffered, size_t ExpectedResult,
                      int ExpectedError, unsigned ExpectedHandlers,
                      long ExpectedPosition, int ExpectedEof, int ExpectedStreamError,
                      size_t ZeroCount, unsigned int CopyStart, size_t CopyCount,
                      int CheckStream)
{
    unsigned char Buffer[96];
    FILE *File;
    size_t Result;
    long Position;
    int Error, Eof, StreamError;

    memset(Buffer, 0x55, sizeof(Buffer));
    File = fopen("secure-fread-input.bin", "rb");
    ok(File != NULL, "%s input open failed\n", Label);
    if (File == NULL)
        return;
    if (Unbuffered)
        setbuf(File, NULL);
    if (Prime)
        fgetc(File);
    InvalidParameters = 0;
    errno = 7;
    Result = CurrentRead(NullBuffer ? NULL : Buffer, BufferSize, ElementSize,
                         ElementCount, NullStream ? NULL : File);
    Error = errno;
    Position = NullStream ? -9 : ftell(File);
    Eof = NullStream ? -9 : feof(File);
    StreamError = NullStream ? -9 : ferror(File);
    ok(Result == ExpectedResult, "%s result %lu\n", Label, (unsigned long)Result);
    ok(Error == ExpectedError, "%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "%s invalid handlers %u\n", Label, InvalidParameters);
    if (CheckStream)
    {
        ok(Position == ExpectedPosition, "%s position %ld\n", Label, Position);
        ok(Eof == ExpectedEof, "%s eof %d\n", Label, Eof);
        ok(StreamError == ExpectedStreamError, "%s stream error %d\n", Label, StreamError);
    }
    ok(OutputOk(Buffer, ZeroCount, CopyStart, CopyCount),
       "%s output mismatch\n", Label);
    fclose(File);
}

static void CheckSequence(void)
{
    unsigned char Buffer[96];
    FILE *File = fopen("secure-fread-input.bin", "rb");
    size_t Result;
    int Error;

    ok(File != NULL, "sequence input open failed\n");
    if (File == NULL)
        return;
    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = 7;
    Result = CurrentRead(Buffer, 60, 4, 15, File);
    Error = errno;
    ok(Result == 15, "seq-first result %lu\n", (unsigned long)Result);
    ok(Error == 7, "seq-first errno %d\n", Error);
    ok(InvalidParameters == 0, "seq-first invalid handlers %u\n", InvalidParameters);
    ok(ftell(File) == 60, "seq-first position %ld\n", ftell(File));
    ok(feof(File) == 0, "seq-first eof %d\n", feof(File));
    ok(ferror(File) == 0, "seq-first stream error %d\n", ferror(File));
    ok(OutputOk(Buffer, 0, 1, 60), "seq-first output mismatch\n");

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = 7;
    Result = CurrentRead(Buffer, 4, 4, 1, File);
    Error = errno;
    ok(Result == 1, "seq-exact result %lu\n", (unsigned long)Result);
    ok(Error == 7, "seq-exact errno %d\n", Error);
    ok(InvalidParameters == 0, "seq-exact invalid handlers %u\n", InvalidParameters);
    ok(ftell(File) == 64, "seq-exact position %ld\n", ftell(File));
    ok(feof(File) == 0, "seq-exact eof %d\n", feof(File));
    ok(ferror(File) == 0, "seq-exact stream error %d\n", ferror(File));
    ok(OutputOk(Buffer, 0, 61, 4), "seq-exact output mismatch\n");
    fclose(File);
}

static void CheckPartialElement(void)
{
    unsigned char Buffer[96];
    FILE *File = fopen("secure-fread-input.bin", "rb");
    size_t Result;
    int Error;

    ok(File != NULL, "partial input open failed\n");
    if (File == NULL)
        return;
    memset(Buffer, 0x55, sizeof(Buffer));
    fseek(File, 60, SEEK_SET);
    InvalidParameters = 0;
    errno = 7;
    Result = CurrentRead(Buffer, 8, 8, 1, File);
    Error = errno;
    ok(Result == 0, "partelem result %lu\n", (unsigned long)Result);
    ok(Error == 7, "partelem errno %d\n", Error);
    ok(InvalidParameters == 0, "partelem invalid handlers %u\n", InvalidParameters);
    ok(ftell(File) == 64, "partelem position %ld\n", ftell(File));
    ok(feof(File) == 1, "partelem eof %d\n", feof(File));
    ok(ferror(File) == 0, "partelem stream error %d\n", ferror(File));
    ok(OutputOk(Buffer, 0, 61, 4), "partelem output mismatch\n");
    fclose(File);
}

static void RunSecureFreadMatrix(ReadFn Read)
{
    _invalid_parameter_handler Previous;

    CurrentRead = Read;
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    MakeInput();
    CheckRead("zero-size-null", 0, 0, 1, 1, 1, 0, 0,
              0, 7, 0, 0, 0, 0, 0, 0, 0, 0);
    CheckRead("zero-count-null", 0, 1, 0, 1, 1, 0, 0,
              0, 7, 0, 0, 0, 0, 0, 0, 0, 0);
    CheckRead("nullbuf", 8, 1, 1, 1, 0, 0, 0,
              0, EINVAL, 1, 0, 0, 0, 0, 0, 0, 1);
    CheckRead("nullstream", 8, 1, 1, 0, 1, 0, 0,
              0, EINVAL, 1, 0, 0, 0, 8, 0, 0, 0);
    CheckRead("exact1", 4, 1, 4, 0, 0, 0, 0,
              4, 7, 0, 4, 0, 0, 0, 1, 4, 1);
    CheckRead("exact4", 12, 4, 3, 0, 0, 0, 0,
              3, 7, 0, 12, 0, 0, 0, 1, 12, 1);
    CheckRead("shortbuf", 9, 4, 3, 0, 0, 0, 0,
              0, ERANGE, 1, 1, 0, 0, 9, 0, 0, 1);
    CheckRead("zerobuf", 0, 1, 1, 0, 0, 0, 0,
              0, ERANGE, 1, 1, 0, 0, 0, 0, 0, 1);
    CheckRead("eof", 80, 1, 80, 0, 0, 0, 0,
              64, 7, 0, 64, 1, 0, 0, 1, 64, 1);
    CheckRead("primed", 4, 1, 4, 0, 0, 1, 0,
              4, 7, 0, 5, 0, 0, 0, 2, 4, 1);
    CheckRead("unbuffered", 4, 1, 4, 0, 0, 0, 1,
              4, 7, 0, 4, 0, 0, 0, 1, 4, 1);
    CheckRead("shortbuf-unbuf", 9, 4, 3, 0, 0, 0, 1,
              0, ERANGE, 1, 0, 0, 0, 9, 0, 0, 1);
    CheckRead("shortbuf-primed", 9, 4, 3, 0, 0, 1, 0,
              0, ERANGE, 1, 1, 0, 0, 9, 0, 0, 1);
    CheckRead("eof-unbuf", 80, 1, 80, 0, 0, 0, 1,
              64, 7, 0, 64, 1, 0, 0, 1, 64, 1);
    CheckRead("overflow", 8, 4, ((size_t)-1 / 4) + 1, 0, 0, 0, 0,
              0, EINVAL, 1, 0, 0, 0, 8, 0, 0, 1);
    CheckSequence();
    CheckPartialElement();
    _set_thread_local_invalid_parameter_handler(Previous);
}

START_TEST(secure_fread)
{
    RunSecureFreadMatrix(fread_s);
}

START_TEST(secure_fread_nolock)
{
    RunSecureFreadMatrix(_fread_nolock_s);
}
