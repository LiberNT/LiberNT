/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow temporary file-name templates
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void ThreadDigits(char Out[6])
{
    sprintf(Out, "%05lu", (unsigned long)GetCurrentThreadId() % 100000);
}

static void CreateTestFile8(const char *Path)
{
    int Fd = _open(Path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "failed to create collision file %s\n", Path);
    if (Fd >= 0)
        _close(Fd);
}

static void CheckValid8(const char *Name, const char *Pattern, size_t Length, char Letter)
{
    char Buffer[32];
    char Digits[6];
    const char *Result;
    size_t i;

    strcpy(Buffer, Pattern);
    ThreadDigits(Digits);
    InvalidParameters = 0;
    errno = 7;
    Result = _mktemp(Buffer);
    ok(Result == Buffer, "%s result mismatch\n", Name);
    ok(errno == 7, "%s errno %d\n", Name, errno);
    ok(InvalidParameters == 0, "%s handlers %u\n", Name, InvalidParameters);
    ok(strlen(Buffer) == Length, "%s length %u\n", Name, (unsigned)strlen(Buffer));
    ok(strncmp(Buffer, Pattern, Length - 6) == 0, "%s base changed\n", Name);
    ok(Buffer[Length - 6] == Letter, "%s letter %02x\n", Name, (unsigned char)Buffer[Length - 6]);
    for (i = 0; i < 5; i++)
        ok(Buffer[Length - 5 + i] == Digits[i], "%s digit %u %02x expected %02x\n",
           Name, (unsigned)i, (unsigned char)Buffer[Length - 5 + i], (unsigned char)Digits[i]);
    if (Length >= 7 && Pattern[Length - 7] == 'X')
        ok(Buffer[Length - 7] == 'X', "%s extra X changed\n", Name);
}

static void CheckInvalid8(const char *Name, const char *Pattern)
{
    char Buffer[32];
    char Guard[32];
    const char *Result;
    size_t Length = strlen(Pattern);

    memset(Buffer, 0x55, sizeof(Buffer));
    memset(Guard, 0x55, sizeof(Guard));
    strcpy(Buffer, Pattern);
    strcpy(Guard, Pattern);
    InvalidParameters = 0;
    errno = 7;
    Result = _mktemp(Buffer);
    ok(Result == NULL, "%s result %p\n", Name, Result);
    ok(errno == EINVAL, "%s errno %d\n", Name, errno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
    ok(Buffer[0] == 0, "%s first byte %02x\n", Name, (unsigned char)Buffer[0]);
    ok(Buffer[Length + 1] == Guard[Length + 1], "%s guard byte changed\n", Name);
}

static void CheckCollision8(void)
{
    char First[32];
    char Again[32];
    char Collision[32];
    const char *Result;
    size_t LetterIndex;
    int i;

    strcpy(First, "cmXXXXXX");
    errno = 7;
    Result = _mktemp(First);
    ok(Result == First, "collision initial result\n");
    ok(First[2] == 'a', "collision initial letter %02x\n", (unsigned char)First[2]);
    LetterIndex = 2;

    strcpy(Collision, First);
    _unlink(Collision);
    CreateTestFile8(Collision);
    strcpy(Again, "cmXXXXXX");
    errno = 7;
    Result = _mktemp(Again);
    ok(Result == Again, "collision second result\n");
    ok(errno == 7, "collision second errno %d\n", errno);
    ok(Again[LetterIndex] == 'b', "collision second letter %02x\n", (unsigned char)Again[LetterIndex]);
    ok(strcmp(Again + LetterIndex + 1, First + LetterIndex + 1) == 0, "collision digits changed\n");
    _unlink(Collision);

    for (i = 0; i < 26; i++)
    {
        strcpy(Collision, First);
        Collision[LetterIndex] = (char)('a' + i);
        _unlink(Collision);
        CreateTestFile8(Collision);
    }
    strcpy(Again, "cmXXXXXX");
    InvalidParameters = 0;
    errno = 7;
    Result = _mktemp(Again);
    ok(Result == NULL, "collision exhausted result %p\n", Result);
    ok(errno == EEXIST, "collision exhausted errno %d\n", errno);
    ok(InvalidParameters == 0, "collision exhausted handlers %u\n", InvalidParameters);
    ok(Again[0] == 0, "collision exhausted first byte %02x\n", (unsigned char)Again[0]);
    for (i = 0; i < 26; i++)
    {
        strcpy(Collision, First);
        Collision[LetterIndex] = (char)('a' + i);
        _unlink(Collision);
    }
}

START_TEST(tempname_mktemp)
{
    const char *Result;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckValid8("valid", "fnXXXXXX", 8, 'a');
    CheckValid8("sevenx", "qXXXXXXX", 8, 'a');
    CheckValid8("minimum", "XXXXXX", 6, 'a');
    CheckInvalid8("fivex", "fnXXXXX");
    CheckInvalid8("short", "abc");
    CheckInvalid8("empty", "");
    CheckInvalid8("interior", "abXXcdXX");
    CheckInvalid8("trailingz", "abXXXXXZ");

    InvalidParameters = 0;
    errno = 7;
    Result = _mktemp(NULL);
    ok(Result == NULL, "null result %p\n", Result);
    ok(errno == EINVAL, "null errno %d\n", errno);
    ok(InvalidParameters == 1, "null handlers %u\n", InvalidParameters);

    CheckCollision8();
}
