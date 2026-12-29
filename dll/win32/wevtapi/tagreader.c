/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the tags of a small XML document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "tagreader.h"

#define NDEBUG
#include <libernt/debug.h>

BOOL
IsTagSpace(
    _In_ WCHAR Char)
{
    return Char == L' ' || Char == L'\t' || Char == L'\r' || Char == L'\n';
}

static VOID
SkipSpace(PTAG_READER Reader)
{
    while (IsTagSpace(*Reader->Text))
        Reader->Text++;
}

static BOOL
StartsWith(PCWSTR Text, PCWSTR Prefix)
{
    return wcsncmp(Text, Prefix, wcslen(Prefix)) == 0;
}

static DWORD
SkipMarkup(PTAG_READER Reader, PCWSTR End)
{
    PCWSTR Found = wcsstr(Reader->Text, End);

    if (Found == NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    Reader->Text = Found + wcslen(End);
    return ERROR_SUCCESS;
}

static DWORD
SkipMisc(PTAG_READER Reader)
{
    DWORD Error;

    for (;;)
    {
        SkipSpace(Reader);
        if (!StartsWith(Reader->Text, L"<!--"))
            return ERROR_SUCCESS;
        Error = SkipMarkup(Reader, L"-->");
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

PWSTR
CopyTagText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    PWSTR Copy = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));

    if (Copy != NULL)
    {
        CopyMemory(Copy, Text, Length * sizeof(WCHAR));
        Copy[Length] = UNICODE_NULL;
    }
    return Copy;
}

DWORD
DecodeTagText(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _Outptr_ PWSTR *Decoded)
{
    static const struct { PCWSTR Name; WCHAR Char; } Entities[] =
    {
        { L"&amp;", L'&' }, { L"&lt;", L'<' }, { L"&gt;", L'>' }, { L"&quot;", L'"' }, { L"&apos;", L'\'' }
    };
    const PCWSTR End = Text + Length;
    PWSTR Out;
    ULONG i;

    *Decoded = Out = CopyTagText(Text, Length);
    if (Out == NULL)
        return ERROR_OUTOFMEMORY;
    while (Text < End)
    {
        if (*Text != L'&')
        {
            *Out++ = *Text++;
            continue;
        }
        for (i = 0; i < ARRAYSIZE(Entities) && !StartsWith(Text, Entities[i].Name); i++)
            ;
        if (i == ARRAYSIZE(Entities))
        {
            HeapFree(GetProcessHeap(), 0, *Decoded);
            *Decoded = NULL;
            return Text[1] == L'#' ? ERROR_EVT_INVALID_QUERY : ERROR_EVT_MALFORMED_XML_TEXT;
        }
        *Out++ = Entities[i].Char;
        Text += wcslen(Entities[i].Name);
    }
    ASSERT(Text == End);
    *Out = UNICODE_NULL;
    return ERROR_SUCCESS;
}

static ULONG
MeasureName(PCWSTR Text)
{
    ULONG Length = 0;

    while (Text[Length] != UNICODE_NULL && !IsTagSpace(Text[Length]) && wcschr(L"=/><\"'&", Text[Length]) == NULL)
        Length++;
    return Length;
}

BOOL
IsTagName(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length,
    _In_ PCWSTR Expected)
{
    return wcslen(Expected) == Length && wcsncmp(Name, Expected, Length) == 0;
}

static DWORD
ReadAttributes(PTAG_READER Reader, PTAG Tag, PVOID Context)
{
    PCWSTR Name, Value, End;
    ULONG Length;
    DWORD Error;

    for (;;)
    {
        SkipSpace(Reader);
        if (*Reader->Text == L'>')
        {
            Reader->Text++;
            return ERROR_SUCCESS;
        }
        if (Tag->Kind != TagClose && StartsWith(Reader->Text, L"/>"))
        {
            Reader->Text += 2;
            Tag->Kind = TagEmpty;
            return ERROR_SUCCESS;
        }
        Name = Reader->Text;
        Length = MeasureName(Name);
        Reader->Text += Length;
        SkipSpace(Reader);
        if (Tag->Kind == TagClose || Length == 0 || *Reader->Text != L'=')
            return ERROR_EVT_MALFORMED_XML_TEXT;
        Reader->Text++;
        SkipSpace(Reader);
        Value = Reader->Text + 1;
        if (*Reader->Text != L'"' && *Reader->Text != L'\'')
            return ERROR_EVT_MALFORMED_XML_TEXT;
        End = wcschr(Value, *Reader->Text);
        if (End == NULL)
            return ERROR_EVT_MALFORMED_XML_TEXT;
        Error = Reader->SetAttribute(Tag, Context, Name, Length, Value, End - Value);
        if (Error != ERROR_SUCCESS)
            return Error;
        Reader->Text = End + 1;
    }
}

DWORD
ReadTag(
    _Inout_ PTAG_READER Reader,
    _Out_ PTAG Tag,
    _Inout_opt_ PVOID Context)
{
    DWORD Error;

    ZeroMemory(Tag, sizeof(*Tag));
    Error = SkipMisc(Reader);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (*Reader->Text == UNICODE_NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    if (*Reader->Text != L'<' || Reader->Text[1] == L'!' || Reader->Text[1] == L'?')
        return Reader->Unexpected;
    Reader->Text++;
    if (*Reader->Text == L'/')
    {
        Reader->Text++;
        Tag->Kind = TagClose;
    }
    Tag->Name = Reader->Text;
    Tag->Length = MeasureName(Tag->Name);
    if (Tag->Length == 0)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    Reader->Text += Tag->Length;
    return ReadAttributes(Reader, Tag, Context);
}

DWORD
ReadFirstTag(
    _Inout_ PTAG_READER Reader,
    _Out_ PTAG Tag,
    _Inout_opt_ PVOID Context)
{
    DWORD Error;

    SkipSpace(Reader);
    if (StartsWith(Reader->Text, L"<?xml"))
    {
        Error = SkipMarkup(Reader, L"?>");
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    return ReadTag(Reader, Tag, Context);
}

DWORD
CheckCloseTag(
    _In_ const TAG *Tag,
    _In_ PCWSTR Name)
{
    ASSERT(Tag->Kind == TagClose);

    return IsTagName(Tag->Name, Tag->Length, Name) ? ERROR_SUCCESS : ERROR_EVT_MALFORMED_XML_TEXT;
}

DWORD
CheckLastTag(
    _Inout_ PTAG_READER Reader)
{
    const DWORD Error = SkipMisc(Reader);

    if (Error != ERROR_SUCCESS)
        return Error;
    return *Reader->Text == UNICODE_NULL ? ERROR_SUCCESS : ERROR_EVT_MALFORMED_XML_TEXT;
}
