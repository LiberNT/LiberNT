/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure multibyte tokenization validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <mbctype.h>
#include <string.h>

typedef unsigned char *(__cdecl *MBSTOK)(unsigned char *, const unsigned char *, unsigned char **);

static MBSTOK p_mbstok_s;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int BufferMatches(const unsigned char *Buffer, const char *ExpectedHex, size_t Count)
{
    for (size_t i = 0; i < Count; ++i)
    {
        unsigned Expected = (HexValue(ExpectedHex[i * 2]) << 4) |
                            HexValue(ExpectedHex[i * 2 + 1]);
        if (Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static void RunCase(const char *Name, const unsigned char *Text, size_t TextSize,
                    const unsigned char *Control, int NullString, int NullControl,
                    int NullContext, int TerminatorIndex, int SeedIndex,
                    int ExpectedResult, int ExpectedContext,
                    int ExpectedError, unsigned ExpectedHandlers,
                    const char *ExpectedHex)
{
    unsigned char Buffer[12];
    unsigned char *Context = NULL;
    unsigned char *Result;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    memcpy(Buffer, Text, TextSize);
    if (TerminatorIndex >= 0)
        Buffer[TerminatorIndex] = 0;
    if (SeedIndex >= 0)
        Context = Buffer + SeedIndex;

    InvalidParameters = 0;
    errno = 7;
    Result = p_mbstok_s(NullString ? NULL : Buffer,
                        NullControl ? NULL : Control,
                        NullContext ? NULL : &Context);
    Error = errno;

    if (ExpectedResult >= 0)
        ok(Result == Buffer + ExpectedResult, "%s returned the wrong token\n", Name);
    else
        ok(Result == NULL, "%s did not return NULL\n", Name);
    if (ExpectedContext >= 0)
        ok(Context == Buffer + ExpectedContext, "%s left the wrong context\n", Name);
    else
        ok(Context == NULL, "%s did not leave a NULL context\n", Name);
    ok(Error == ExpectedError, "%s left errno %d\n", Name, Error);
    ok(InvalidParameters == ExpectedHandlers, "%s invoked the handler %u times\n", Name, ExpectedHandlers);
    ok(BufferMatches(Buffer, ExpectedHex, sizeof(Buffer)), "%s produced unexpected buffer bytes\n", Name);
}

START_TEST(secure_mbstok)
{
    static const unsigned char Basic[] = {';',';','a','b',',','c','d',';',0};
    static const unsigned char Seeded[] = {'a','b',',','c','d',0};
    static const unsigned char Empty[] = {0};
    static const unsigned char AllDelim[] = {';',';',0};
    static const unsigned char Ab[] = {'a','b',0};
    static const unsigned char TrailA[] = {'x',0x83,0x41,'A','z',0};
    static const unsigned char DoubleDelimText[] = {'x',0x83,0x41,'z',0};
    static const unsigned char DoubleDelim[] = {0x83,0x41,0};
    static const unsigned char LeadEnd[] = {'x',0x83,0};
    static const unsigned char LoneLeadDelim[] = {0x83,0};

    p_mbstok_s = (MBSTOK)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "_mbstok_s");
    ok(p_mbstok_s != NULL, "_mbstok_s export is missing\n");
    if (!p_mbstok_s)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    RunCase("basic", Basic, sizeof(Basic), (const unsigned char *)";,", 0, 0, 0, -1, -1,
            2, 5, 7, 0, "3b3b61620063643b00555555");
    RunCase("seeded", Seeded, sizeof(Seeded), (const unsigned char *)",", 1, 0, 0, 2, 3,
            3, 5, 7, 0, "616200636400555555555555");
    RunCase("empty", Empty, sizeof(Empty), (const unsigned char *)",", 0, 0, 0, -1, -1,
            -1, 0, 7, 0, "005555555555555555555555");
    RunCase("alldelim", AllDelim, sizeof(AllDelim), (const unsigned char *)";", 0, 0, 0, -1, -1,
            -1, 2, 7, 0, "3b3b00555555555555555555");
    RunCase("emptyctl", Ab, sizeof(Ab), (const unsigned char *)"", 0, 0, 0, -1, -1,
            0, 2, 7, 0, "616200555555555555555555");
    RunCase("nullctx", Ab, sizeof(Ab), (const unsigned char *)",", 0, 0, 1, -1, -1,
            -1, -1, EINVAL, 1, "616200555555555555555555");
    RunCase("nullctl", Ab, sizeof(Ab), NULL, 0, 1, 0, -1, -1,
            -1, -1, EINVAL, 1, "616200555555555555555555");
    RunCase("nullstart", Ab, sizeof(Ab), (const unsigned char *)",", 1, 0, 0, -1, -1,
            -1, -1, EINVAL, 1, "616200555555555555555555");

    ok(_setmbcp(932) == 0, "could not select CP932\n");
    RunCase("traila", TrailA, sizeof(TrailA), (const unsigned char *)"A", 0, 0, 0, -1, -1,
            0, 4, 7, 0, "788341007a00555555555555");
    RunCase("dbdelim", DoubleDelimText, sizeof(DoubleDelimText), DoubleDelim, 0, 0, 0, -1, -1,
            0, 3, 7, 0, "7800007a0055555555555555");
    RunCase("leadend", LeadEnd, sizeof(LeadEnd), (const unsigned char *)",", 0, 0, 0, -1, -1,
            0, 1, 7, 0, "780000555555555555555555");
    RunCase("loneleadctl", Ab, sizeof(Ab), LoneLeadDelim, 0, 0, 0, -1, -1,
            0, 2, EILSEQ, 0, "616200555555555555555555");
}
