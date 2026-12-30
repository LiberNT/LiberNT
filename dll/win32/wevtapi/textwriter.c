/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build the text of an XML document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "textwriter.h"

#define NDEBUG
#include <libernt/debug.h>

#define FIRST_TEXT_LENGTH   1024
#define MAX_TEXT_LENGTH     0x1000000

VOID
AppendCharacters(
    _Inout_ PTEXT_WRITER Writer,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    SIZE_T Capacity = Writer->Capacity;
    PWSTR New;

    if (Writer->Error != ERROR_SUCCESS)
        return;
    if (Length >= MAX_TEXT_LENGTH || Writer->Length + Length >= MAX_TEXT_LENGTH)
    {
        Writer->Error = ERROR_ARITHMETIC_OVERFLOW;
        return;
    }
    while (Writer->Length + Length + 1 > Capacity)
        Capacity = Capacity != 0 ? Capacity * 2 : FIRST_TEXT_LENGTH;
    if (Capacity != Writer->Capacity)
    {
        New = HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(WCHAR));
        if (New == NULL)
        {
            Writer->Error = ERROR_OUTOFMEMORY;
            return;
        }
        if (Writer->Text != NULL)
        {
            CopyMemory(New, Writer->Text, Writer->Length * sizeof(WCHAR));
            HeapFree(GetProcessHeap(), 0, Writer->Text);
        }
        Writer->Text = New;
        Writer->Capacity = Capacity;
    }
    CopyMemory(Writer->Text + Writer->Length, Text, Length * sizeof(WCHAR));
    Writer->Length += Length;
    Writer->Text[Writer->Length] = UNICODE_NULL;
    ASSERT(Writer->Length < Writer->Capacity);
}

VOID
AppendText(
    _Inout_ PTEXT_WRITER Writer,
    _In_ PCWSTR Text)
{
    AppendCharacters(Writer, Text, wcslen(Text));
}

VOID
AppendEscaped(
    _Inout_ PTEXT_WRITER Writer,
    _In_ PCWSTR Text,
    _In_ BOOL Attribute)
{
    PCWSTR Start = Text, Escape;

    for (; ; Text++)
    {
        if (*Text == L'&')
            Escape = L"&amp;";
        else if (*Text == L'<')
            Escape = L"&lt;";
        else if (*Text == L'>')
            Escape = L"&gt;";
        else if (*Text == L'\'' && Attribute)
            Escape = L"&apos;";
        else if (*Text != UNICODE_NULL && *Text < L' ' && *Text != L'\t' && *Text != L'\r' && *Text != L'\n')
            Escape = L"_";
        else if (*Text == UNICODE_NULL)
            Escape = NULL;
        else
            continue;
        AppendCharacters(Writer, Start, Text - Start);
        if (Escape == NULL)
            return;
        AppendText(Writer, Escape);
        Start = Text + 1;
    }
}
