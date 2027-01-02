/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests how a text search treats characters without weight, combining marks and null characters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>

enum CHARACTER_KIND { Normal, Weightless, Mark };

static const DWORD Modes[] = { FIND_FROMSTART, FIND_FROMEND, FIND_STARTSWITH, FIND_ENDSWITH };
static BYTE Kinds[0x10000];

static BYTE GetKind(WCHAR Character, DWORD Flags)
{
    BYTE Key[64];

    if (!Character)
        return Normal;
    if (CompareStringEx(LOCALE_NAME_INVARIANT, Flags, &Character, 1, L"", 0, NULL, NULL, 0) == CSTR_EQUAL)
        return Weightless;
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_SORTKEY | Flags, &Character, 1, (PWSTR)Key, sizeof(Key), NULL, NULL, 0) > 1 &&
        Key[0] == 1 && Key[1] != 1 && Key[2] == 1 && (Character < 0xFB50 || Character > 0xFDFF))
    {
        return Mark;
    }
    return Normal;
}

/* The expected position and length: the match starts at a character with weight, takes as many characters without weight
   behind it as the value ends with, and no mark follows it */
static int Expect(int Mode, const WCHAR *Text, int TextLength, const WCHAR *Value, int ValueLength, int *Length)
{
    int Trailing = 0, Start, Position, Index, Left, Rest;
    BOOL Backwards = Modes[Mode] == FIND_FROMEND || Modes[Mode] == FIND_ENDSWITH;

    *Length = 0;
    while (Trailing < ValueLength && Kinds[Value[ValueLength - Trailing - 1]] == Weightless)
        Trailing++;
    if (Trailing == ValueLength)
        return Backwards ? TextLength : 0;

    for (Start = Backwards ? TextLength - 1 : 0; Start >= 0 && Start < TextLength; Start += Backwards ? -1 : 1)
    {
        if (Kinds[Text[Start]] == Weightless)
            continue;
        Position = Start;
        for (Index = 0; Index < ValueLength; Index++)
        {
            if (Kinds[Value[Index]] == Weightless)
                continue;
            while (Position < TextLength && Kinds[Text[Position]] == Weightless)
                Position++;
            if (Position == TextLength || Text[Position] != Value[Index])
                break;
            Position++;
        }
        for (Left = Trailing; Left && Position < TextLength && Kinds[Text[Position]] == Weightless; Left--)
            Position++;
        for (Rest = Position; Rest < TextLength && Kinds[Text[Rest]] == Weightless; Rest++)
            ;
        if (Index == ValueLength && (Position == TextLength || Kinds[Text[Position]] != Mark) &&
            (Modes[Mode] != FIND_ENDSWITH || Rest == TextLength))
        {
            *Length = Position - Start;
            return Start;
        }
        if (Modes[Mode] == FIND_STARTSWITH)
            break;
    }
    return -1;
}

static int Make(int Number, const WCHAR *Set, WCHAR *Text)
{
    int Length = 0;

    while (Number)
    {
        Number--;
        Text[Length++] = Set[Number & 3];
        Number >>= 2;
    }
    return Length;
}

static int CheckSearch(DWORD Flags, int Mode, const WCHAR *Text, int TextLength, const WCHAR *Value, int ValueLength)
{
    int Position, Length = 0, Expected, ExpectedLength;

    Expected = Expect(Mode, Text, TextLength, Value, ValueLength, &ExpectedLength);
    Position = FindNLSStringEx(LOCALE_NAME_INVARIANT, Modes[Mode] | Flags, Text, TextLength, Value, ValueLength, &Length, NULL, NULL, 0);
    return Position != Expected || (Position >= 0 && Length != ExpectedLength);
}

static void Test_AllCharacters(void)
{
    static const int TextLengths[] = { 1, 2, 2, 3 };
    UINT Character, Row, Block;

    for (Block = 0; Block < 0x100; Block++)
    {
        int Wrong = 0;
        UINT First = 0;

        for (Character = Block * 0x100; Character < (Block + 1) * 0x100; Character++)
        {
            WCHAR Texts[4][3] = { { Character }, { 'a', Character }, { Character, 'a' }, { 'a', Character, 'a' } };

            /* A letter that is equal to two letters, and two marks that a letter hides in the sort key */
            if (!Character || Character == 0xA733 || Character == 0x1DCA || Character == 0x1DFF)
                continue;
            for (Row = 0; Row < 64; Row++)
            {
                const WCHAR *Value = (Row & 3) == 3 ? L"a" : Texts[Row & 3];

                if (CheckSearch(0, Row >> 4, Texts[(Row >> 2) & 3], TextLengths[(Row >> 2) & 3], Value, (Row & 3) == 3 ? 1 : TextLengths[Row & 3]))
                {
                    if (!Wrong++)
                        First = Character;
                }
            }
        }
        ok(Wrong == 0, "%d wrong results for U+%02X00 to U+%02XFF, the first with U+%04X\n", Wrong, Block, Block, First);
    }
}

static void Test_Combinations(void)
{
    static const struct { WCHAR Set[4]; DWORD Flags; } Tests[] =
    {
        { { 'a', 0x00AD, 0x0301, '0' }, 0 },
        { { 'a', 0x00AD, 0x0301, '0' }, NORM_IGNORECASE },
        { { 'a', 0x00AD, 0x0301, '0' }, NORM_IGNORENONSPACE },
        { { 'a', '-', 0x0301, '+' }, NORM_IGNORESYMBOLS },
        { { 'c', 's', 'z', 0x030C }, 0 },
        { { 'a', 0xD83D, 0xDE00, 0x0301 }, 0 },
        { { 'a', 0, 'b', 0x0301 }, 0 },
        { { 0x30AB, 0x304B, 0x200D, 'a' }, 0 },
    };
    UINT Test, Text, Value, Mode, Index;

    for (Test = 0; Test < _countof(Tests); Test++)
    {
        for (Index = 0; Index < 4; Index++)
            Kinds[Tests[Test].Set[Index]] = GetKind(Tests[Test].Set[Index], Tests[Test].Flags);
        for (Text = 1; Text < 341; Text++)
        {
            WCHAR TextBuffer[8], ValueBuffer[8], First[8] = { 0 };
            int TextLength = Make(Text, Tests[Test].Set, TextBuffer), ValueLength, Wrong = 0;

            for (Value = 1; Value < 85; Value++)
            {
                ValueLength = Make(Value, Tests[Test].Set, ValueBuffer);
                for (Mode = 0; Mode < _countof(Modes); Mode++)
                {
                    if (CheckSearch(Tests[Test].Flags, Mode, TextBuffer, TextLength, ValueBuffer, ValueLength) && !Wrong++)
                        memcpy(First, ValueBuffer, ValueLength * sizeof(WCHAR));
                }
            }
            ok(Wrong == 0, "Set %u: %d wrong results in the text %u (%04X %04X %04X %04X), the first for %04X %04X %04X\n", Test, Wrong, Text,
               TextBuffer[0], TextLength > 1 ? TextBuffer[1] : 0, TextLength > 2 ? TextBuffer[2] : 0, TextLength > 3 ? TextBuffer[3] : 0,
               First[0], First[1], First[2]);
        }
    }
}

static void Test_Flags(void)
{
    static const DWORD Allowed = NORM_IGNORECASE | NORM_IGNORENONSPACE | NORM_IGNORESYMBOLS | LINGUISTIC_IGNORECASE |
                                 LINGUISTIC_IGNOREDIACRITIC | NORM_IGNOREKANATYPE | NORM_IGNOREWIDTH | NORM_LINGUISTIC_CASING;
    static const int Positions[] = { 1, 3, -1, -1 };
    UINT Bit, Mode, Other;

    /* The first call loads the sorting tables, which changes the last error */
    FindNLSStringEx(LOCALE_NAME_INVARIANT, 0, L"a", 1, L"a", 1, NULL, NULL, NULL, 0);

    for (Bit = 0; Bit < 32; Bit++)
    {
        for (Mode = 0; Mode < 5; Mode++)
        {
            DWORD ModeFlag = Mode < 4 ? Modes[Mode] : 0, Flags = ModeFlag | (1u << Bit), Error;
            BOOL OneMode = TRUE;
            int Position, Expected = Mode < 4 ? Positions[Mode] : 1;

            for (Other = 0; Other < 4; Other++)
            {
                if ((1u << Bit) != Modes[Other])
                    continue;
                if (Mode == 4)
                    Expected = Positions[Other];
                else if (Mode != Other)
                    OneMode = FALSE;
            }
            if (!OneMode || ((1u << Bit) & ~(Allowed | FIND_FROMSTART | FIND_FROMEND | FIND_STARTSWITH | FIND_ENDSWITH)))
                Expected = -2;

            SetLastError(1234);
            Position = FindNLSStringEx(LOCALE_NAME_INVARIANT, Flags, L"xaxax", 5, L"a", 1, NULL, NULL, NULL, 0);
            Error = GetLastError();
            ok(Position == max(Expected, -1), "Flags 0x%lx: position %d, expected %d\n", Flags, Position, max(Expected, -1));
            ok(Error == (Expected == -2 ? ERROR_INVALID_FLAGS : Expected == -1 ? ERROR_SUCCESS : 1234), "Flags 0x%lx: error %lu\n", Flags, Error);
        }
    }
}

static void Test_Empty(void)
{
    static const struct { const WCHAR *Text; const WCHAR *Value; int Positions[4]; } Tests[] =
    {
        { L"", L"a", { -1, -1, -1, -1 } },
        { L"ab", L"", { 0, 2, 0, 2 } },
        { L"", L"", { 0, 0, 0, 0 } },
        { L"", L"\x00AD", { 0, 0, 0, 0 } },
    };
    UINT Test, Mode;

    for (Test = 0; Test < _countof(Tests); Test++)
    {
        for (Mode = 0; Mode < _countof(Modes); Mode++)
        {
            int Expected = Tests[Test].Positions[Mode], Position, Length = -7;
            DWORD Error;

            SetLastError(1234);
            Position = FindNLSStringEx(LOCALE_NAME_INVARIANT, Modes[Mode], Tests[Test].Text, lstrlenW(Tests[Test].Text),
                                       Tests[Test].Value, lstrlenW(Tests[Test].Value), &Length, NULL, NULL, 0);
            Error = GetLastError();
            ok(Position == Expected, "Test %u, mode %u: position %d, expected %d\n", Test, Mode, Position, Expected);
            ok(Length == (Expected < 0 ? -7 : 0), "Test %u, mode %u: length %d\n", Test, Mode, Length);
            ok(Error == (Expected < 0 ? ERROR_SUCCESS : 1234), "Test %u, mode %u: error %lu\n", Test, Mode, Error);
        }
    }
}

START_TEST(FindNLSStringEx)
{
    UINT Character;

    Test_Flags();
    Test_Empty();

    for (Character = 0; Character < 0x10000; Character++)
        Kinds[Character] = GetKind(Character, 0);
    Test_AllCharacters();
    Test_Combinations();
}
