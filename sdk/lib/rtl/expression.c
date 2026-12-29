/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Match counted file names against NT wildcard expressions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* DOS wildcards from the WDK file system interface. */
#define DOS_STAR L'<'
#define DOS_QM   L'>'
#define DOS_DOT  L'"'

static BOOLEAN
RtlpNullableToken(WCHAR Token)
{
    return Token == L'*' || Token == DOS_STAR || Token == DOS_QM || Token == DOS_DOT;
}

BOOLEAN
NTAPI
RtlIsNameInExpression(
    _In_ PUNICODE_STRING Expression,
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN IgnoreCase,
    _In_opt_ PWCH UpcaseTable)
{
    const WCHAR *Pattern = Expression->Buffer;
    ULONG Length = Expression->Length / sizeof(WCHAR);
    ULONG Units = Name->Length / sizeof(WCHAR);
    ULONG LastDot = Units, Suffix = Length, Count = 1;
    USHORT Local[2][64], *Storage = NULL;
    PUSHORT Current = Local[0], Next = Local[1], Swap;
    ULONG Index, State;
    BOOLEAN Matched;

    C_ASSERT(MAXUSHORT / sizeof(WCHAR) + 1 <= MAXUSHORT);
    if (!Length || !Units)
        return Length == Units;

    /* Only these trailing tokens can be skipped once the name runs out. */
    while (Suffix && RtlpNullableToken(Pattern[Suffix - 1]))
        --Suffix;

    for (Index = Units; Index; --Index)
    {
        if (Name->Buffer[Index - 1] == L'.')
        {
            LastDot = Index - 1;
            break;
        }
    }

    /* Each list holds the sorted set of pattern positions still possible
     * at one boundary in the name. A position can occur at most once. */
    if (Length >= ARRAYSIZE(Local[0]))
    {
        Storage = RtlpAllocateMemory(2 * sizeof(USHORT) * (Length + 1), TAG_USTR);
        if (!Storage)
            return FALSE;
        Current = Storage;
        Next = Storage + Length + 1;
    }

    Current[0] = 0;
    for (Index = 0; Index < Units && Count; ++Index)
    {
        ULONG Covered = 0, Used = 0;
        WCHAR Unit = Name->Buffer[Index];

        /* The caller supplies the expression in upper case. */
        if (IgnoreCase)
            Unit = UpcaseTable ? UpcaseTable[Unit] : RtlUpcaseUnicodeChar(Unit);

        for (State = 0; State < Count; ++State)
        {
            ULONG Position = Current[State];

            ASSERT(Position <= Length);
            if (Position < Covered)
                continue;

            while (Position < Length)
            {
                WCHAR Token = Pattern[Position];
                ULONG Target = Position + 1;
                BOOLEAN Skip = FALSE, Consume = TRUE;

                Covered = Position + 1;
                switch (Token)
                {
                    case L'*':
                    case DOS_STAR:
                        /* A DOS star can eat the final period only on exit. */
                        if (Token == L'*' || Index != LastDot)
                            Target = Position;
                        Skip = TRUE;
                        break;

                    case DOS_QM:
                        if (Unit == L'.')
                        {
                            Skip = TRUE;
                            Consume = Index + 1 == Units;
                        }
                        break;

                    case DOS_DOT:
                        Consume = Unit == L'.';
                        break;

                    default:
                        Consume = Token == L'?' || Token == Unit;
                        break;
                }

                if (Consume && (!Used || Next[Used - 1] != Target))
                {
                    ASSERT(Used <= Length);
                    ASSERT(!Used || Next[Used - 1] < Target);
                    Next[Used++] = (USHORT)Target;
                }
                if (!Skip)
                    break;
                ++Position;
            }
        }

        Swap = Current;
        Current = Next;
        Next = Swap;
        Count = Used;
    }

    Matched = Count && Current[Count - 1] >= Suffix;
    if (Storage)
        RtlpFreeMemory(Storage, TAG_USTR);
    return Matched;
}
