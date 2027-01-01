/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The placeholders of a registered command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

CStringW ExpandVariables(PCWSTR Text)
{
    CStringW Expanded;
    DWORD Size, Length;

    for (Size = ExpandEnvironmentStringsW(Text, NULL, 0); Size; Size = Length)
    {
        Length = ExpandEnvironmentStringsW(Text, Expanded.GetBuffer(Size), Size);
        Expanded.ReleaseBufferSetLength(Length && Length <= Size ? Length - 1 : 0);
        if (Length <= Size)
            return Length ? Expanded : CStringW(Text);
    }
    return Text;
}

/* Takes a parameter off the text. Blanks end it, but not between quotes, and two quotes stand for one */
static PCWSTR TakeParameter(PCWSTR Text, CStringW &Parameter)
{
    BOOL Quoted;
    UINT Quotes;
    INT Closed = 0;

    Parameter.Empty();
    while (*Text == L' ')
        Text++;
    Quoted = *Text == L'"';
    Text += Quoted;
    while (*Text && (Quoted || *Text != L' '))
    {
        if (*Text != L'"')
        {
            Parameter += *Text++;
            continue;
        }
        for (Quotes = 0; *Text == L'"'; Quotes++)
            Text++;
        for (UINT i = 0; i < Quotes / 2; i++)
            Parameter += L'"';
        if (Quotes % 2)
            return Text;
        Closed = Parameter.GetLength();
    }
    /* What comes after the last quote is lost when the first one is never closed */
    if (Quoted)
        Parameter = Parameter.Left(Closed);
    return Text;
}

/* The parameter with that number, or everything from there on. The first one has the number 2 */
static CStringW GetParameter(PCWSTR Parameters, UINT Number, BOOL Rest)
{
    CStringW Parameter;

    for (; Number > 2; Number--)
        Parameters = TakeParameter(Parameters, Parameter);
    if (Rest)
        return Parameters;
    TakeParameter(Parameters, Parameter);
    return Parameter;
}

/* The program reads the list out of memory that it can open by handle and process */
static CStringW ShareItems(COMMAND_VALUES &Values)
{
    CComHeapPtr<ITEMIDLIST> Own;
    PCIDLIST_ABSOLUTE Items = Values.Items;
    CStringW Text;

    if (!Items)
    {
        Own.Attach(ILCreateFromPathW(Values.File));
        Items = Own;
    }
    if (Items && !Values.SharedItems)
        Values.SharedItems = SHAllocShared(Items, ILGetSize(Items), GetCurrentProcessId());
    Text.Format(L":%d:%u", HandleToLong(Values.SharedItems), Values.SharedItems ? GetCurrentProcessId() : 0);
    return Text;
}

CStringW ExpandCommand(PCWSTR Template, COMMAND_VALUES &Values)
{
    CStringW Command, Number;

    while (*Template)
    {
        if (*Template != L'%')
        {
            Command += *Template++;
            continue;
        }
        Template++;
        switch (*Template)
        {
            case UNICODE_NULL:
                return Command;
            case L'*':
                Command += Values.Parameters;
                break;
            case L'~':
                if (Template[1] < L'2' || Template[1] > L'9')
                {
                    Command += L"%~";
                    break;
                }
                Template++;
                Command += GetParameter(Values.Parameters, *Template - L'0', TRUE);
                break;
            case L'0': case L'1': case L'D': case L'd': case L'L': case L'l': case L'V': case L'v':
                Command += Values.File;
                break;
            case L'2': case L'3': case L'4': case L'5': case L'6': case L'7': case L'8': case L'9':
                Command += GetParameter(Values.Parameters, *Template - L'0', FALSE);
                break;
            case L'W': case L'w':
                Command += Values.Directory;
                break;
            case L'I': case L'i':
                Command += ShareItems(Values);
                break;
            case L'S': case L's':
                Number.Format(L"%d", Values.Show);
                Command += Number;
                break;
            case L'H': case L'h':
                Number.Format(L"%u", Values.Hotkey);
                Command += Number;
                break;
            case L'U': case L'u':
                break;
            default:
                Command += *Template;
                break;
        }
        Template++;
    }
    return Command;
}
