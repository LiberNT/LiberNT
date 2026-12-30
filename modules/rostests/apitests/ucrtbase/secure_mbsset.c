/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure multibyte string replacement validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <mbctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef errno_t (__cdecl *SetFn)(unsigned char *, size_t, unsigned int);
typedef errno_t (__cdecl *NSetFn)(unsigned char *, size_t, unsigned int, size_t);

static SetFn p_mbsset_s;
static NSetFn p_mbsnset_s, p_mbsnbset_s;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void RunCase(const char *Name, int Which, int NullDest,
                  const unsigned char *Initial, size_t InitialSize,
                  size_t Size, unsigned Value, size_t Count, int Terminate,
                  errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                  const char *ExpectedHex)
{
    unsigned char Buffer[12];
    errno_t Result;
    int i;

    memset(Buffer, 0x55, sizeof(Buffer));
    memcpy(Buffer, Initial, InitialSize);
    if (!Terminate)
        Buffer[InitialSize - 1] = 'x';
    InvalidParameters = 0;
    errno = 7;
    if (Which == 0)
        Result = p_mbsset_s(NullDest ? NULL : Buffer, Size, Value);
    else if (Which == 1)
        Result = p_mbsnset_s(NullDest ? NULL : Buffer, Size, Value, Count);
    else
        Result = p_mbsnbset_s(NullDest ? NULL : Buffer, Size, Value, Count);
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Name, errno, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    for (i = 0; i < 12; ++i)
    {
        unsigned Expected = (unsigned)strtoul((char[3]){ExpectedHex[i * 2], ExpectedHex[i * 2 + 1], 0}, NULL, 16);
        if (Buffer[i] != Expected)
        {
            ok(0, "%s produced unexpected buffer bytes\n", Name);
            return;
        }
    }
    ok(1, "%s produced the expected buffer bytes\n", Name);
}

START_TEST(secure_mbsset)
{
    static const unsigned char Abc[] = {'a','b','c',0};
    static const unsigned char Abcd[] = {'a','b','c','d',0};
    static const unsigned char Empty[] = {0};

    p_mbsset_s = (SetFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_mbsset_s");
    p_mbsnset_s = (NSetFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_mbsnset_s");
    p_mbsnbset_s = (NSetFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_mbsnbset_s");
    ok(p_mbsset_s != NULL, "_mbsset_s export is missing\n");
    ok(p_mbsnset_s != NULL, "_mbsnset_s export is missing\n");
    ok(p_mbsnbset_s != NULL, "_mbsnbset_s export is missing\n");
    if (!p_mbsset_s || !p_mbsnset_s || !p_mbsnbset_s)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    RunCase("setbasic", 0, 0, Abc, sizeof(Abc), 6, 'z', 0, 1, 0, 7, 0, "7a7a7a005555555555555555");
    RunCase("sethigh", 0, 0, Abc, sizeof(Abc), 5, 0x80, 0, 1, 0, 7, 0, "808080005555555555555555");
    RunCase("setnoterm", 0, 0, Abc, sizeof(Abc), 3, 'z', 0, 0, EINVAL, EINVAL, 1, "007a63785555555555555555");
    RunCase("setnull", 0, 1, Abc, sizeof(Abc), 4, 'z', 0, 1, EINVAL, EINVAL, 1, "616263005555555555555555");
    RunCase("setsize0", 0, 0, Abc, sizeof(Abc), 0, 'z', 0, 1, EINVAL, EINVAL, 1, "616263005555555555555555");
    RunCase("setempty", 0, 0, Empty, sizeof(Empty), 4, 'z', 0, 1, 0, 7, 0, "005555555555555555555555");
    RunCase("setzero", 0, 0, Abc, sizeof(Abc), 6, 0, 0, 1, 0, 7, 0, "000000005555555555555555");
    RunCase("nsetbasic", 1, 0, Abcd, sizeof(Abcd), 7, 'z', 2, 1, 0, 7, 0, "7a7a63640055555555555555");
    RunCase("nsetzero", 1, 0, Abcd, sizeof(Abcd), 7, 'z', 0, 1, 0, 7, 0, "616263640055555555555555");
    RunCase("nbsetbasic", 2, 0, Abcd, sizeof(Abcd), 7, 'z', 2, 1, 0, 7, 0, "7a7a63640055555555555555");
    RunCase("nbsetzero", 2, 0, Abcd, sizeof(Abcd), 7, 'z', 0, 1, 0, 7, 0, "616263640055555555555555");

    ok(_setmbcp(932) == 0, "could not select CP932\n");
    RunCase("setdb", 0, 0, Abcd, sizeof(Abcd), 8, 0x8341, 0, 1, 0, 7, 0, "834183410055555555555555");
    RunCase("setdbtight", 0, 0, Abcd, sizeof(Abcd), 4, 0x8341, 0, 1, EINVAL, EINVAL, 1, "004183640055555555555555");
    RunCase("setleadbyte", 0, 0, Abcd, sizeof(Abcd), 8, 0x83, 0, 1, EILSEQ, EILSEQ, 0, "006263640055555555555555");
    RunCase("setnotrail", 0, 0, Abcd, sizeof(Abcd), 8, 0x8300, 0, 1, EILSEQ, EILSEQ, 0, "006263640055555555555555");
    RunCase("nsetdb1", 1, 0, Abcd, sizeof(Abcd), 8, 0x8341, 1, 1, 0, 7, 0, "834163640055555555555555");
    RunCase("nsetdb2", 1, 0, Abcd, sizeof(Abcd), 8, 0x8341, 2, 1, 0, 7, 0, "834183410055555555555555");
    RunCase("nbsetdb3", 2, 0, Abcd, sizeof(Abcd), 8, 0x8341, 3, 1, EILSEQ, EILSEQ, 0, "834163640055555555555555");
    RunCase("nbsetdb4", 2, 0, Abcd, sizeof(Abcd), 8, 0x8341, 4, 1, 0, 7, 0, "834183410055555555555555");
}
