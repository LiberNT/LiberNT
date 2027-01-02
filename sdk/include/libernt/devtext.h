/*
 * PROJECT:     LiberNT Plug and Play
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted device message references and string insertions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _LNT_DEVICE_TEXT
{
    PCWSTR File, Token, Fallback, Arguments;
    ULONG FileLength, TokenLength, Length, ArgumentLength;
} LNT_DEVICE_TEXT;

static inline ULONG
LntTextBytes(SIZE_T Characters, ULONG Limit)
{
    if (Characters >= Limit / sizeof(WCHAR))
        return 0;
    return (ULONG)((Characters + 1) * sizeof(WCHAR));
}

static inline ULONG
LntTextNumber(PCWSTR Text, ULONG Count, ULONG *Number)
{
    ULONG Index, Value = 0;

    for (Index = 0; Index < Count && Text[Index] >= L'0' && Text[Index] <= L'9'; ++Index)
    {
        ULONG Digit = Text[Index] - L'0';

        if (Value > ((ULONG)-1 - Digit) / 10)
            return 0;
        Value = 10 * Value + Digit;
    }
    *Number = Value;
    return Index;
}

static inline BOOLEAN
LntParseText(PCWSTR Text, ULONG Count, LNT_DEVICE_TEXT *Ref)
{
    ULONG Index, Comma = 0;

    memset(Ref, 0, sizeof(*Ref));
    if (!Count || Text[0] != L'@')
        return FALSE;
    for (Index = 1; Index < Count && Text[Index] != L';'; ++Index)
        if (!Comma && Text[Index] == L',')
            Comma = Index;

    if (Index < Count)
    {
        Ref->Fallback = Text + Index + 1;
        Ref->Length = Count - Index - 1;
        if (Ref->Length >= 3 && Text[Count - 1] == L')')
        {
            ULONG Start;

            for (Start = Index + 1; Start < Count - 2; ++Start)
            {
                if (Text[Start] == L';' && Text[Start + 1] == L'(')
                {
                    Ref->Length = Start - Index - 1;
                    Ref->Arguments = Text + Start + 2;
                    Ref->ArgumentLength = Count - Start - 3;
                    break;
                }
            }
        }
    }
    if (!Comma || Index - Comma < 3)
        return FALSE;
    Ref->File = Text + 1;
    Ref->FileLength = Comma - 1;
    Ref->Token = Text + Comma + 1;
    Ref->TokenLength = Index - Comma - 1;
    return Ref->Token[0] == L'#' || Ref->Token[0] == L'-' ||
           (Ref->Token[0] == L'%' && Text[Index - 1] == L'%');
}

static inline ULONG
LntFormatText(const LNT_DEVICE_TEXT *Ref, BOOLEAN User, PWSTR Buffer, ULONG Capacity)
{
    static const WCHAR Missing[] = L"(null)";
    ULONG Starts[99], Lengths[99], Arguments = 0, Index, Start = 0, Used = 0;
    ULONG Limit = (Buffer ? Capacity : (ULONG)-1) / sizeof(WCHAR);
    PCWSTR Text = Ref->Fallback;

    if (!Limit || !Text)
        return 0;
    if (Ref->ArgumentLength)
    {
        for (Index = 0; Arguments < 99; ++Index)
        {
            if (Index != Ref->ArgumentLength && Ref->Arguments[Index] != L',')
                continue;
            if (User && Index == Start)
                break;
            Starts[Arguments] = Start;
            Lengths[Arguments++] = Index - Start;
            if (Index == Ref->ArgumentLength)
                break;
            Start = Index + 1;
        }
    }
    for (Index = 0; Index < Ref->Length; ++Index)
    {
        PCWSTR Part = Text + Index;
        ULONG Length = 1;

        if (Arguments && *Part == L'%' && Index + 1 < Ref->Length)
        {
            WCHAR Code = Text[++Index];

            if (Code == L'0')
                break;
            if (Code >= L'1' && Code <= L'9')
            {
                ULONG Number = Code - L'0';

                if (Index + 1 < Ref->Length && Text[Index + 1] >= L'0' && Text[Index + 1] <= L'9')
                    Number = Number * 10 + Text[++Index] - L'0';
                if (Ref->Length - Index > 3 && Text[Index + 1] == L'!' && Text[Index + 2] == L's' && Text[Index + 3] == L'!')
                    Index += 3;
                if (Number <= Arguments)
                {
                    Part = Ref->Arguments + Starts[Number - 1];
                    Length = Lengths[Number - 1];
                }
                else
                {
                    Part = Missing;
                    Length = sizeof(Missing) / sizeof(WCHAR) - 1;
                }
            }
            else
                Part = Text + Index;
        }
        if (Length >= Limit - Used)
            return 0;
        if (Buffer)
            memcpy(Buffer + Used, Part, Length * sizeof(WCHAR));
        Used += Length;
    }
    if (Buffer)
        Buffer[Used] = 0;
    return (Used + 1) * sizeof(WCHAR);
}
