/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test multibyte string searching
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>

typedef struct
{
    int Haystack;
    unsigned int Char;
    int FirstOffset;
    int FirstError;
    int LastOffset;
    int LastError;
} CHR_ROW;

typedef struct
{
    int Haystack;
    int Set;
    int PbrkOffset;
    int PbrkError;
    unsigned int Cspn;
    int CspnError;
} SPAN_ROW;

typedef struct
{
    int Haystack;
    int Needle;
    int Offset;
    int Error;
} STR_ROW;

static const unsigned char Ascii[] = "abcabc";
static const unsigned char Mixed[] = "\x82\xa0" "A" "\x82\xa0" "B";
static const unsigned char LeadAThenA[] = "\x82" "A" "a";
static const unsigned char Dangling[] = "A" "\x82";
static const unsigned char Empty[] = "";
static const unsigned char Pair[] = "\x82\xa0";
static const unsigned char PairB[] = "\x82\xa0" "B";
static const unsigned char LeadOnly[] = "\x82";
static const unsigned char TrailOnly[] = "\xa0";
static const unsigned char AscB[] = "b";
static const unsigned char AscBA[] = "ba";
static const unsigned char NeedleBC[] = "bc";
static const unsigned char NeedleZ[] = "z";
static const unsigned char NeedleTooLong[] = "abcabcx";

static const unsigned char *const Haystacks[] = { Ascii, Mixed, LeadAThenA, Dangling, Empty };
static const unsigned char *const Sets[] = { AscB, AscBA, Pair, PairB, LeadOnly, TrailOnly, Empty };
static const unsigned char *const Needles[] = { NeedleBC, NeedleZ, NeedleTooLong, Pair, PairB, LeadOnly, TrailOnly, Empty };

static const CHR_ROW CCharRows[] =
{
    { 0, 0x61, 0, 7, 3, 7 },
    { 0, 0x41, -1, 7, -1, 7 },
    { 0, 0x42, -1, 7, -1, 7 },
    { 0, 0x7a, -1, 7, -1, 7 },
    { 0, 0x82, -1, 7, -1, 7 },
    { 0, 0xa0, -1, 7, -1, 7 },
    { 0, 0x82a0, -1, 7, -1, 7 },
    { 0, 0x0, 6, 7, 6, 7 },
    { 1, 0x61, -1, 7, -1, 7 },
    { 1, 0x41, 2, 7, 2, 7 },
    { 1, 0x42, 5, 7, 5, 7 },
    { 1, 0x7a, -1, 7, -1, 7 },
    { 1, 0x82, 0, 7, 3, 7 },
    { 1, 0xa0, 1, 7, 4, 7 },
    { 1, 0x82a0, 1, 7, 4, 7 },
    { 1, 0x0, 6, 7, 6, 7 },
    { 2, 0x61, 2, 7, 2, 7 },
    { 2, 0x41, 1, 7, 1, 7 },
    { 2, 0x42, -1, 7, -1, 7 },
    { 2, 0x7a, -1, 7, -1, 7 },
    { 2, 0x82, 0, 7, 0, 7 },
    { 2, 0xa0, -1, 7, -1, 7 },
    { 2, 0x82a0, -1, 7, -1, 7 },
    { 2, 0x0, 3, 7, 3, 7 },
    { 3, 0x61, -1, 7, -1, 7 },
    { 3, 0x41, 0, 7, 0, 7 },
    { 3, 0x42, -1, 7, -1, 7 },
    { 3, 0x7a, -1, 7, -1, 7 },
    { 3, 0x82, 1, 7, 1, 7 },
    { 3, 0xa0, -1, 7, -1, 7 },
    { 3, 0x82a0, -1, 7, -1, 7 },
    { 3, 0x0, 2, 7, 2, 7 },
    { 4, 0x61, -1, 7, -1, 7 },
    { 4, 0x41, -1, 7, -1, 7 },
    { 4, 0x42, -1, 7, -1, 7 },
    { 4, 0x7a, -1, 7, -1, 7 },
    { 4, 0x82, -1, 7, -1, 7 },
    { 4, 0xa0, -1, 7, -1, 7 },
    { 4, 0x82a0, -1, 7, -1, 7 },
    { 4, 0x0, 0, 7, 0, 7 },
};

static const CHR_ROW MbcpCharRows[] =
{
    { 0, 0x61, 0, 7, 3, 7 },
    { 0, 0x41, -1, 7, -1, 7 },
    { 0, 0x42, -1, 7, -1, 7 },
    { 0, 0x7a, -1, 7, -1, 7 },
    { 0, 0x82, -1, 7, -1, 7 },
    { 0, 0xa0, -1, 7, -1, 7 },
    { 0, 0x82a0, -1, 7, -1, 7 },
    { 0, 0x0, 6, 7, 6, 7 },
    { 1, 0x61, -1, 7, -1, 7 },
    { 1, 0x41, 2, 7, 2, 7 },
    { 1, 0x42, 5, 7, 5, 7 },
    { 1, 0x7a, -1, 7, -1, 7 },
    { 1, 0x82, -1, 7, -1, 7 },
    { 1, 0xa0, -1, 7, -1, 7 },
    { 1, 0x82a0, 0, 7, 3, 7 },
    { 1, 0x0, 6, 7, 6, 7 },
    { 2, 0x61, 2, 7, 2, 7 },
    { 2, 0x41, -1, 7, -1, 7 },
    { 2, 0x42, -1, 7, -1, 7 },
    { 2, 0x7a, -1, 7, -1, 7 },
    { 2, 0x82, -1, 7, -1, 7 },
    { 2, 0xa0, -1, 7, -1, 7 },
    { 2, 0x82a0, -1, 7, -1, 7 },
    { 2, 0x0, 3, 7, 3, 7 },
    { 3, 0x61, -1, 7, 2, 7 },
    { 3, 0x41, 0, 7, 0, 7 },
    { 3, 0x42, -1, 7, 2, 7 },
    { 3, 0x7a, -1, 7, 2, 7 },
    { 3, 0x82, -1, 7, 2, 7 },
    { 3, 0xa0, -1, 7, 2, 7 },
    { 3, 0x82a0, -1, 7, 2, 7 },
    { 3, 0x0, -1, 7, 2, 7 },
    { 4, 0x61, -1, 7, -1, 7 },
    { 4, 0x41, -1, 7, -1, 7 },
    { 4, 0x42, -1, 7, -1, 7 },
    { 4, 0x7a, -1, 7, -1, 7 },
    { 4, 0x82, -1, 7, -1, 7 },
    { 4, 0xa0, -1, 7, -1, 7 },
    { 4, 0x82a0, -1, 7, -1, 7 },
    { 4, 0x0, 0, 7, 0, 7 },
};

static const SPAN_ROW CSpanRows[] =
{
    { 0, 0, 1, 7, 1, 7 },
    { 0, 1, 0, 7, 0, 7 },
    { 0, 2, -1, 7, 6, 7 },
    { 0, 3, -1, 7, 6, 7 },
    { 0, 4, -1, 7, 6, 7 },
    { 0, 5, -1, 7, 6, 7 },
    { 0, 6, -1, 7, 6, 7 },
    { 1, 0, -1, 7, 6, 7 },
    { 1, 1, -1, 7, 6, 7 },
    { 1, 2, 0, 7, 0, 7 },
    { 1, 3, 0, 7, 0, 7 },
    { 1, 4, 0, 7, 0, 7 },
    { 1, 5, 1, 7, 1, 7 },
    { 1, 6, -1, 7, 6, 7 },
    { 2, 0, -1, 7, 3, 7 },
    { 2, 1, 2, 7, 2, 7 },
    { 2, 2, 0, 7, 0, 7 },
    { 2, 3, 0, 7, 0, 7 },
    { 2, 4, 0, 7, 0, 7 },
    { 2, 5, -1, 7, 3, 7 },
    { 2, 6, -1, 7, 3, 7 },
    { 3, 0, -1, 7, 2, 7 },
    { 3, 1, -1, 7, 2, 7 },
    { 3, 2, 1, 7, 1, 7 },
    { 3, 3, 1, 7, 1, 7 },
    { 3, 4, 1, 7, 1, 7 },
    { 3, 5, -1, 7, 2, 7 },
    { 3, 6, -1, 7, 2, 7 },
    { 4, 0, -1, 7, 0, 7 },
    { 4, 1, -1, 7, 0, 7 },
    { 4, 2, -1, 7, 0, 7 },
    { 4, 3, -1, 7, 0, 7 },
    { 4, 4, -1, 7, 0, 7 },
    { 4, 5, -1, 7, 0, 7 },
    { 4, 6, -1, 7, 0, 7 },
};

static const SPAN_ROW MbcpSpanRows[] =
{
    { 0, 0, 1, 7, 1, 7 },
    { 0, 1, 0, 7, 0, 7 },
    { 0, 2, -1, 7, 6, 7 },
    { 0, 3, -1, 7, 6, 7 },
    { 0, 4, 0, 7, 0, 7 },
    { 0, 5, -1, 7, 6, 7 },
    { 0, 6, -1, 7, 6, 7 },
    { 1, 0, -1, 7, 6, 7 },
    { 1, 1, -1, 7, 6, 7 },
    { 1, 2, 0, 7, 0, 7 },
    { 1, 3, 0, 7, 0, 7 },
    { 1, 4, 0, 7, 0, 7 },
    { 1, 5, -1, 7, 6, 7 },
    { 1, 6, -1, 7, 6, 7 },
    { 2, 0, -1, 7, 3, 7 },
    { 2, 1, 2, 7, 2, 7 },
    { 2, 2, -1, 7, 3, 7 },
    { 2, 3, -1, 7, 3, 7 },
    { 2, 4, 0, 7, 0, 7 },
    { 2, 5, -1, 7, 3, 7 },
    { 2, 6, -1, 7, 3, 7 },
    { 3, 0, -1, 7, 2, 7 },
    { 3, 1, -1, 7, 2, 7 },
    { 3, 2, -1, 7, 2, 7 },
    { 3, 3, -1, 7, 2, 7 },
    { 3, 4, 0, 7, 0, 7 },
    { 3, 5, -1, 7, 2, 7 },
    { 3, 6, -1, 7, 2, 7 },
    { 4, 0, -1, 7, 0, 7 },
    { 4, 1, -1, 7, 0, 7 },
    { 4, 2, -1, 7, 0, 7 },
    { 4, 3, -1, 7, 0, 7 },
    { 4, 4, -1, 7, 0, 7 },
    { 4, 5, -1, 7, 0, 7 },
    { 4, 6, -1, 7, 0, 7 },
};

static const STR_ROW CStrRows[] =
{
    { 0, 0, 1, 7 },
    { 0, 1, -1, 7 },
    { 0, 2, -1, 7 },
    { 0, 3, -1, 7 },
    { 0, 4, -1, 7 },
    { 0, 5, -1, 7 },
    { 0, 6, -1, 7 },
    { 0, 7, 0, 7 },
    { 1, 0, -1, 7 },
    { 1, 1, -1, 7 },
    { 1, 2, -1, 7 },
    { 1, 3, 0, 7 },
    { 1, 4, 3, 7 },
    { 1, 5, 0, 7 },
    { 1, 6, 1, 7 },
    { 1, 7, 0, 7 },
    { 2, 0, -1, 7 },
    { 2, 1, -1, 7 },
    { 2, 2, -1, 7 },
    { 2, 3, -1, 7 },
    { 2, 4, -1, 7 },
    { 2, 5, 0, 7 },
    { 2, 6, -1, 7 },
    { 2, 7, 0, 7 },
    { 3, 0, -1, 7 },
    { 3, 1, -1, 7 },
    { 3, 2, -1, 7 },
    { 3, 3, -1, 7 },
    { 3, 4, -1, 7 },
    { 3, 5, 1, 7 },
    { 3, 6, -1, 7 },
    { 3, 7, 0, 7 },
    { 4, 0, -1, 7 },
    { 4, 1, -1, 7 },
    { 4, 2, -1, 7 },
    { 4, 3, -1, 7 },
    { 4, 4, -1, 7 },
    { 4, 5, -1, 7 },
    { 4, 6, -1, 7 },
    { 4, 7, 0, 7 },
};

static const STR_ROW MbcpStrRows[] =
{
    { 0, 0, 1, 7 },
    { 0, 1, -1, 7 },
    { 0, 2, -1, 7 },
    { 0, 3, -1, 7 },
    { 0, 4, -1, 7 },
    { 0, 5, -1, 7 },
    { 0, 6, -1, 7 },
    { 0, 7, 0, 7 },
    { 1, 0, -1, 7 },
    { 1, 1, -1, 7 },
    { 1, 2, -1, 7 },
    { 1, 3, 0, 7 },
    { 1, 4, 3, 7 },
    { 1, 5, 0, 7 },
    { 1, 6, -1, 7 },
    { 1, 7, 0, 7 },
    { 2, 0, -1, 7 },
    { 2, 1, -1, 7 },
    { 2, 2, -1, 7 },
    { 2, 3, -1, 7 },
    { 2, 4, -1, 7 },
    { 2, 5, 0, 7 },
    { 2, 6, -1, 7 },
    { 2, 7, 0, 7 },
    { 3, 0, -1, 7 },
    { 3, 1, -1, 7 },
    { 3, 2, -1, 7 },
    { 3, 3, -1, 7 },
    { 3, 4, -1, 7 },
    { 3, 5, 1, 7 },
    { 3, 6, -1, 7 },
    { 3, 7, 0, 7 },
    { 4, 0, -1, 7 },
    { 4, 1, -1, 7 },
    { 4, 2, -1, 7 },
    { 4, 3, -1, 7 },
    { 4, 4, -1, 7 },
    { 4, 5, -1, 7 },
    { 4, 6, -1, 7 },
    { 4, 7, 0, 7 },
};

static int OffsetOf(const unsigned char *Base, const unsigned char *Result)
{
    return Result ? (int)(Result - Base) : -1;
}

static void RunCharRows(const char *State, const CHR_ROW *Rows, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const unsigned char *First;
        const unsigned char *Last;
        int FirstError;
        int LastError;

        errno = 7;
        First = _mbschr(Haystacks[Rows[Index].Haystack], Rows[Index].Char);
        FirstError = errno;
        errno = 7;
        Last = _mbsrchr(Haystacks[Rows[Index].Haystack], Rows[Index].Char);
        LastError = errno;
        ok(OffsetOf(Haystacks[Rows[Index].Haystack], First) == Rows[Index].FirstOffset && FirstError == Rows[Index].FirstError,
           "%s first row %Iu: expected %d/%d, got %d/%d\n",
           State, Index, Rows[Index].FirstOffset, Rows[Index].FirstError,
           OffsetOf(Haystacks[Rows[Index].Haystack], First), FirstError);
        ok(OffsetOf(Haystacks[Rows[Index].Haystack], Last) == Rows[Index].LastOffset && LastError == Rows[Index].LastError,
           "%s last row %Iu: expected %d/%d, got %d/%d\n",
           State, Index, Rows[Index].LastOffset, Rows[Index].LastError,
           OffsetOf(Haystacks[Rows[Index].Haystack], Last), LastError);
    }
}

static void RunSpanRows(const char *State, const SPAN_ROW *Rows, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const unsigned char *Pbrk;
        size_t Cspn;
        int PbrkError;
        int CspnError;

        errno = 7;
        Pbrk = _mbspbrk(Haystacks[Rows[Index].Haystack], Sets[Rows[Index].Set]);
        PbrkError = errno;
        errno = 7;
        Cspn = _mbscspn(Haystacks[Rows[Index].Haystack], Sets[Rows[Index].Set]);
        CspnError = errno;
        ok(OffsetOf(Haystacks[Rows[Index].Haystack], Pbrk) == Rows[Index].PbrkOffset && PbrkError == Rows[Index].PbrkError,
           "%s pbrk row %Iu: expected %d/%d, got %d/%d\n",
           State, Index, Rows[Index].PbrkOffset, Rows[Index].PbrkError,
           OffsetOf(Haystacks[Rows[Index].Haystack], Pbrk), PbrkError);
        ok(Cspn == (size_t)Rows[Index].Cspn && CspnError == Rows[Index].CspnError,
           "%s cspn row %Iu: expected %u/%d, got %u/%d\n",
           State, Index, Rows[Index].Cspn, Rows[Index].CspnError,
           (unsigned)Cspn, CspnError);
    }
}

static void RunStrRows(const char *State, const STR_ROW *Rows, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const unsigned char *Result;
        int Error;

        errno = 7;
        Result = _mbsstr(Haystacks[Rows[Index].Haystack], Needles[Rows[Index].Needle]);
        Error = errno;
        ok(OffsetOf(Haystacks[Rows[Index].Haystack], Result) == Rows[Index].Offset && Error == Rows[Index].Error,
           "%s row %Iu: expected %d/%d, got %d/%d\n",
           State, Index, Rows[Index].Offset, Rows[Index].Error,
           OffsetOf(Haystacks[Rows[Index].Haystack], Result), Error);
    }
}

static void RunState(const char *State,
                     const CHR_ROW *CharRows, size_t CharCount,
                     const SPAN_ROW *SpanRows, size_t SpanCount,
                     const STR_ROW *StrRows, size_t StrCount)
{
    RunCharRows(State, CharRows, CharCount);
    RunSpanRows(State, SpanRows, SpanCount);
    RunStrRows(State, StrRows, StrCount);
}

START_TEST(mbstring_search)
{
    int Before;
    int SetResult;
    int After;

    setlocale(LC_CTYPE, "C");
    Before = _getmbcp();
    ok(Before == 0, "Expected initial MBCP 0, got %d\n", Before);
    RunState("C", CCharRows, ARRAYSIZE(CCharRows), CSpanRows, ARRAYSIZE(CSpanRows), CStrRows, ARRAYSIZE(CStrRows));

    SetResult = _setmbcp(932);
    After = _getmbcp();
    ok(SetResult == 0 && After == 932,
       "Expected set/current MBCP 0/932, got %d/%d\n", SetResult, After);
    RunState("mbcp932", MbcpCharRows, ARRAYSIZE(MbcpCharRows), MbcpSpanRows, ARRAYSIZE(MbcpSpanRows), MbcpStrRows, ARRAYSIZE(MbcpStrRows));

    _setmbcp(Before);
}
