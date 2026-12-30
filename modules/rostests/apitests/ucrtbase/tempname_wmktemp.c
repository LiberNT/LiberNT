/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide temporary file-name templates
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <wchar.h>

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

static void CreateTestFileW(const wchar_t *Path)
{
    int Fd = _wopen(Path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Fd >= 0, "failed to create wide collision file\n");
    if (Fd >= 0)
        _close(Fd);
}

static void CheckValidW(const char *Name, const wchar_t *Pattern, size_t Length, wchar_t Letter)
{
    wchar_t Buffer[32];
    char Digits[6];
    const wchar_t *Result;
    size_t i;

    wcscpy(Buffer, Pattern);
    ThreadDigits(Digits);
    InvalidParameters = 0;
    errno = 7;
    Result = _wmktemp(Buffer);
    ok(Result == Buffer, "%s result mismatch\n", Name);
    ok(errno == 7, "%s errno %d\n", Name, errno);
    ok(InvalidParameters == 0, "%s handlers %u\n", Name, InvalidParameters);
    ok(wcslen(Buffer) == Length, "%s length %u\n", Name, (unsigned)wcslen(Buffer));
    ok(wcsncmp(Buffer, Pattern, Length - 6) == 0, "%s base changed\n", Name);
    ok(Buffer[Length - 6] == Letter, "%s letter %04x\n", Name, (unsigned)Buffer[Length - 6]);
    for (i = 0; i < 5; i++)
        ok(Buffer[Length - 5 + i] == (wchar_t)Digits[i], "%s digit %u %04x expected %02x\n",
           Name, (unsigned)i, (unsigned)Buffer[Length - 5 + i], (unsigned char)Digits[i]);
    if (Length >= 7 && Pattern[Length - 7] == L'X')
        ok(Buffer[Length - 7] == L'X', "%s extra X changed\n", Name);
}

static void CheckInvalidW(const char *Name, const wchar_t *Pattern)
{
    wchar_t Buffer[32];
    const wchar_t *Result;
    size_t Length;
    size_t i;

    for (i = 0; i < 32; i++) Buffer[i] = 0x5555;
    Length = wcslen(Pattern);
    wcscpy(Buffer, Pattern);
    InvalidParameters = 0;
    errno = 7;
    Result = _wmktemp(Buffer);
    ok(Result == NULL, "%s result %p\n", Name, Result);
    ok(errno == EINVAL, "%s errno %d\n", Name, errno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
    ok(Buffer[0] == 0, "%s first character %04x\n", Name, (unsigned)Buffer[0]);
    ok(Buffer[Length + 1] == 0x5555, "%s guard character changed\n", Name);
}

static void CheckCollisionW(void)
{
    wchar_t First[32];
    wchar_t Again[32];
    wchar_t Collision[32];
    const wchar_t *Result;
    size_t LetterIndex;
    int i;

    wcscpy(First, L"cmXXXXXX");
    errno = 7;
    Result = _wmktemp(First);
    ok(Result == First, "wide collision initial result\n");
    ok(First[2] == L'a', "wide collision initial letter %04x\n", (unsigned)First[2]);
    LetterIndex = 2;

    wcscpy(Collision, First);
    _wunlink(Collision);
    CreateTestFileW(Collision);
    wcscpy(Again, L"cmXXXXXX");
    errno = 7;
    Result = _wmktemp(Again);
    ok(Result == Again, "wide collision second result\n");
    ok(errno == 7, "wide collision second errno %d\n", errno);
    ok(Again[LetterIndex] == L'b', "wide collision second letter %04x\n", (unsigned)Again[LetterIndex]);
    ok(wcscmp(Again + LetterIndex + 1, First + LetterIndex + 1) == 0, "wide collision digits changed\n");
    _wunlink(Collision);

    for (i = 0; i < 26; i++)
    {
        wcscpy(Collision, First);
        Collision[LetterIndex] = (wchar_t)(L'a' + i);
        _wunlink(Collision);
        CreateTestFileW(Collision);
    }
    wcscpy(Again, L"cmXXXXXX");
    InvalidParameters = 0;
    errno = 7;
    Result = _wmktemp(Again);
    ok(Result == NULL, "wide collision exhausted result %p\n", Result);
    ok(errno == EEXIST, "wide collision exhausted errno %d\n", errno);
    ok(InvalidParameters == 0, "wide collision exhausted handlers %u\n", InvalidParameters);
    ok(Again[0] == 0, "wide collision exhausted first character %04x\n", (unsigned)Again[0]);
    for (i = 0; i < 26; i++)
    {
        wcscpy(Collision, First);
        Collision[LetterIndex] = (wchar_t)(L'a' + i);
        _wunlink(Collision);
    }
}

START_TEST(tempname_wmktemp)
{
    const wchar_t *Result;

    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckValidW("valid", L"fnXXXXXX", 8, L'a');
    CheckValidW("sevenx", L"qXXXXXXX", 8, L'a');
    CheckValidW("minimum", L"XXXXXX", 6, L'a');
    CheckInvalidW("fivex", L"fnXXXXX");
    CheckInvalidW("short", L"abc");
    CheckInvalidW("empty", L"");
    CheckInvalidW("interior", L"abXXcdXX");
    CheckInvalidW("trailingz", L"abXXXXXZ");

    InvalidParameters = 0;
    errno = 7;
    Result = _wmktemp(NULL);
    ok(Result == NULL, "wide null result %p\n", Result);
    ok(errno == EINVAL, "wide null errno %d\n", errno);
    ok(InvalidParameters == 1, "wide null handlers %u\n", InvalidParameters);

    CheckCollisionW();
}
