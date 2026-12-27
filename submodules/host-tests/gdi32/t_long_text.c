/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The work and the memory to split a text grow no faster than the text, and missing memory does no harm
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <usp10.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>

#ifdef __clang__
#define NOT_COUNTED __attribute__((no_sanitize("coverage")))
#else
#define NOT_COUNTED __attribute__((no_sanitize_coverage))
#endif

#define LENGTH 1000
#define DOUBLED 2

static unsigned long long Steps, Bytes;
static int Requests, Refused = -1;

/* The compiler calls this in every branch of the code under test */
NOT_COUNTED void __sanitizer_cov_trace_pc(void)
{
    Steps++;
}

void *TestMalloc(size_t Size) { Bytes += Size; return Requests++ == Refused ? NULL : __builtin_malloc(Size); }
void *TestCalloc(size_t Count, size_t Size) { Bytes += Count * Size; return Requests++ == Refused ? NULL : __builtin_calloc(Count, Size); }
void *TestRealloc(void *Block, size_t Size) { Bytes += Size; return Requests++ == Refused ? NULL : __builtin_realloc(Block, Size); }

BOOL WINAPI
GetStringTypeW(DWORD Kind, LPCWCH Text, int Length, LPWORD Type)
{
    HOST_CHECK(Length == 1);
    if (Kind == CT_CTYPE2)
        *Type = *Text >= '0' && *Text <= '9' ? C2_EUROPENUMBER : C2_NOTAPPLICABLE;
    else if (*Text >= '0' && *Text <= '9')
        *Type = C1_DEFINED | C1_DIGIT;
    else if (*Text < ' ')
        *Type = C1_DEFINED | C1_CNTRL;
    else if (*Text == ',')
        *Type = C1_DEFINED | C1_PUNCT;
    else
        *Type = C1_DEFINED;
    return TRUE;
}

static const WCHAR Digits[] = { '1', '2', ' ', 0 };
static const WCHAR Currency[] = { '$', 0 };
static const WCHAR DigitCurrency[] = { '1', '$', 0 };
static const WCHAR DigitLine[] = { '1', '\n', 0 };
static const WCHAR DigitAccent[] = { '1', 0x301, 0 };
static const WCHAR Embedding[] = { 0x202A, 0x202C, ' ', '1', 0 };
static const WCHAR Mixed[] = { 'a', ' ', 0x5D0, ' ', 0 };
static const WCHAR Isolates[] = { 0x2067, 'a', 0x2069, '1', 0 };
static const WCHAR Spaces[] = { ' ', 0 };
static const WCHAR Joiners[] = { 0x200B, 0 };
static const WCHAR JoinerSpaces[] = { 0x200D, ' ', 0 };
static const WCHAR Words[] = { 'a', 'b', ' ', '1', ',', ' ', 0 };

static const struct { const char *Name; const WCHAR *Unit; } Texts[] =
{
    { "digits", Digits }, { "currency", Currency }, { "digit and currency", DigitCurrency },
    { "digit and line end", DigitLine }, { "digit and accent", DigitAccent }, { "embedding", Embedding },
    { "two directions", Mixed }, { "isolates", Isolates }, { "spaces", Spaces }, { "joiners", Joiners },
    { "joiners and spaces", JoinerSpaces }, { "words", Words },
};

static int
Split(const WCHAR *Unit, int Length, int Level, unsigned long long *StepsUsed, unsigned long long *BytesUsed)
{
    static WCHAR Text[LENGTH << DOUBLED];
    static SCRIPT_ITEM Items[(LENGTH << DOUBLED) + 2];
    SCRIPT_CONTROL Control;
    SCRIPT_STATE State;
    int Count = 0, Size = 0, i;

    while (Unit[Size])
        Size++;
    for (i = 0; i < Length; i++)
        Text[i] = Unit[i % Size];
    memset(&Control, 0, sizeof(Control));
    memset(&State, 0, sizeof(State));
    State.uBidiLevel = Level;
    Steps = Bytes = 0;
    HOST_CHECK(ScriptItemize(Text, Length, Length + 2, &Control, &State, Items, &Count) == S_OK);
    *StepsUsed = Steps;
    *BytesUsed = Bytes;
    HOST_CHECK(Items[Count].iCharPos == Length);
    return Count;
}

static void
SplitWithoutMemory(void)
{
    static const WCHAR Text[] = { 0x5D0, ' ', '1', 'a', 0x2067, 'b', 0x2069, 'c' };
    SCRIPT_ITEM Items[ARRAYSIZE(Text) + 2];
    SCRIPT_CONTROL Control;
    SCRIPT_STATE State;
    HRESULT Result;
    int Count, Number;

    memset(&Control, 0, sizeof(Control));
    memset(&State, 0, sizeof(State));
    for (Number = 0; ; Number++)
    {
        Count = 0;
        Requests = 0;
        Refused = Number;
        Result = ScriptItemize(Text, ARRAYSIZE(Text), ARRAYSIZE(Text) + 1, &Control, &State, Items, &Count);
        Refused = -1;
        HOST_CHECK_MSG(Result == S_OK || Result == E_OUTOFMEMORY, "request %d refused: 0x%x", Number, (unsigned)Result);
        if (Result == S_OK)
            HOST_CHECK_MSG(Items[Count].iCharPos == ARRAYSIZE(Text), "request %d refused: the items end at %d", Number, Items[Count].iCharPos);
        if (Requests <= Number)
            break;
    }
    HOST_CHECK(Number > 3);
}

int
main(void)
{
    unsigned long long StepsUsed[DOUBLED + 1], BytesUsed[DOUBLED + 1];
    int Level, i, n;

    for (i = 0; i < (int)(sizeof(Texts) / sizeof(Texts[0])); i++)
    {
        for (Level = 0; Level < 2; Level++)
        {
            for (n = 0; n <= DOUBLED; n++)
                Split(Texts[i].Unit, LENGTH << n, Level, &StepsUsed[n], &BytesUsed[n]);
            HOST_CHECK(StepsUsed[0] > LENGTH);
            for (n = 1; n <= DOUBLED; n++)
            {
                HOST_CHECK_MSG(StepsUsed[n] * 10 <= StepsUsed[n - 1] * 22, "%s, level %d, %d characters: %llu steps, %llu for half of them",
                               Texts[i].Name, Level, LENGTH << n, StepsUsed[n], StepsUsed[n - 1]);
                HOST_CHECK_MSG(BytesUsed[n] * 10 <= BytesUsed[n - 1] * 22, "%s, level %d, %d characters: %llu bytes, %llu for half of them",
                               Texts[i].Name, Level, LENGTH << n, BytesUsed[n], BytesUsed[n - 1]);
            }
        }
    }
    SplitWithoutMemory();
    return HOST_CHECK_DONE();
}
