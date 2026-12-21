/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Structured queries that select and suppress events of several channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "eventdoc.h"

#define NDEBUG
#include <libernt/debug.h>

typedef enum _TAG_KIND
{
    TagOpen,
    TagEmpty,
    TagClose
} TAG_KIND;

typedef struct _TAG
{
    TAG_KIND Kind;
    PCWSTR Name;
    ULONG Length;
    PWSTR Path;
} TAG, *PTAG;

typedef struct _RULE_PARSER
{
    PCWSTR Text;
    PCWSTR Path;
    BOOL Tolerate;
    ULONG Group;
    PQUERY_RULE *Tail;
} RULE_PARSER, *PRULE_PARSER;

static BOOL
IsSpace(WCHAR Char)
{
    return Char == L' ' || Char == L'\t' || Char == L'\r' || Char == L'\n';
}

static VOID
SkipSpace(PRULE_PARSER Parser)
{
    while (IsSpace(*Parser->Text))
        Parser->Text++;
}

static BOOL
StartsWith(PCWSTR Text, PCWSTR Prefix)
{
    return wcsncmp(Text, Prefix, wcslen(Prefix)) == 0;
}

static DWORD
SkipMarkup(PRULE_PARSER Parser, PCWSTR End)
{
    PCWSTR Found = wcsstr(Parser->Text, End);

    if (Found == NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    Parser->Text = Found + wcslen(End);
    return ERROR_SUCCESS;
}

static DWORD
SkipMisc(PRULE_PARSER Parser)
{
    DWORD Error;

    for (;;)
    {
        SkipSpace(Parser);
        if (!StartsWith(Parser->Text, L"<!--"))
            return ERROR_SUCCESS;
        Error = SkipMarkup(Parser, L"-->");
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static PWSTR
CopyText(PCWSTR Text, SIZE_T Length)
{
    PWSTR Copy = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));

    if (Copy != NULL)
    {
        CopyMemory(Copy, Text, Length * sizeof(WCHAR));
        Copy[Length] = UNICODE_NULL;
    }
    return Copy;
}

static DWORD
DecodeText(PCWSTR Text, SIZE_T Length, PWSTR *Decoded)
{
    static const struct { PCWSTR Name; WCHAR Char; } Entities[] =
    {
        { L"&amp;", L'&' }, { L"&lt;", L'<' }, { L"&gt;", L'>' }, { L"&quot;", L'"' }, { L"&apos;", L'\'' }
    };
    const PCWSTR End = Text + Length;
    PWSTR Out;
    ULONG i;

    *Decoded = Out = CopyText(Text, Length);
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

    while (Text[Length] != UNICODE_NULL && !IsSpace(Text[Length]) && wcschr(L"=/><\"'&", Text[Length]) == NULL)
        Length++;
    return Length;
}

static BOOL
IsName(PCWSTR Name, ULONG Length, PCWSTR Expected)
{
    return wcslen(Expected) == Length && wcsncmp(Name, Expected, Length) == 0;
}

static DWORD
SetAttribute(PTAG Tag, PCWSTR Name, ULONG NameLength, PCWSTR Value, ULONG ValueLength)
{
    const BOOL Query = IsName(Tag->Name, Tag->Length, L"Query");
    const BOOL Rule = IsName(Tag->Name, Tag->Length, L"Select") || IsName(Tag->Name, Tag->Length, L"Suppress");
    ULONG i;

    if (Query && IsName(Name, NameLength, L"Id"))
    {
        for (i = 0; i < ValueLength; i++)
        {
            if (Value[i] < L'0' || Value[i] > L'9')
                return ERROR_EVT_INVALID_QUERY;
        }
        return ValueLength != 0 ? ERROR_SUCCESS : ERROR_EVT_INVALID_QUERY;
    }
    if ((!Query && !Rule) || !IsName(Name, NameLength, L"Path"))
        return ERROR_EVT_INVALID_QUERY;
    if (Tag->Path != NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    return DecodeText(Value, ValueLength, &Tag->Path);
}

static DWORD
ReadAttributes(PRULE_PARSER Parser, PTAG Tag)
{
    PCWSTR Name, Value, End;
    ULONG Length;
    DWORD Error;

    for (;;)
    {
        SkipSpace(Parser);
        if (*Parser->Text == L'>')
        {
            Parser->Text++;
            return ERROR_SUCCESS;
        }
        if (Tag->Kind != TagClose && StartsWith(Parser->Text, L"/>"))
        {
            Parser->Text += 2;
            Tag->Kind = TagEmpty;
            return ERROR_SUCCESS;
        }
        Name = Parser->Text;
        Length = MeasureName(Name);
        Parser->Text += Length;
        SkipSpace(Parser);
        if (Tag->Kind == TagClose || Length == 0 || *Parser->Text != L'=')
            return ERROR_EVT_MALFORMED_XML_TEXT;
        Parser->Text++;
        SkipSpace(Parser);
        Value = Parser->Text + 1;
        if (*Parser->Text != L'"' && *Parser->Text != L'\'')
            return ERROR_EVT_MALFORMED_XML_TEXT;
        End = wcschr(Value, *Parser->Text);
        if (End == NULL)
            return ERROR_EVT_MALFORMED_XML_TEXT;
        Error = SetAttribute(Tag, Name, Length, Value, End - Value);
        if (Error != ERROR_SUCCESS)
            return Error;
        Parser->Text = End + 1;
    }
}

static VOID
FreeTag(PTAG Tag)
{
    if (Tag->Path != NULL)
        HeapFree(GetProcessHeap(), 0, Tag->Path);
    Tag->Path = NULL;
}

static DWORD
ReadTag(PRULE_PARSER Parser, PTAG Tag)
{
    DWORD Error;

    ZeroMemory(Tag, sizeof(*Tag));
    Error = SkipMisc(Parser);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (*Parser->Text == UNICODE_NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    if (*Parser->Text != L'<' || Parser->Text[1] == L'!' || Parser->Text[1] == L'?')
        return ERROR_EVT_INVALID_QUERY;
    Parser->Text++;
    if (*Parser->Text == L'/')
    {
        Parser->Text++;
        Tag->Kind = TagClose;
    }
    Tag->Name = Parser->Text;
    Tag->Length = MeasureName(Tag->Name);
    if (Tag->Length == 0)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    Parser->Text += Tag->Length;
    Error = ReadAttributes(Parser, Tag);
    if (Error != ERROR_SUCCESS)
        FreeTag(Tag);
    return Error;
}

static DWORD
CheckClose(const TAG *Tag, PCWSTR Name)
{
    ASSERT(Tag->Kind == TagClose);

    return IsName(Tag->Name, Tag->Length, Name) ? ERROR_SUCCESS : ERROR_EVT_MALFORMED_XML_TEXT;
}

static DWORD
AddRule(PRULE_PARSER Parser, PCWSTR Channel, PCWSTR Text, BOOL Suppress)
{
    PQUERY_RULE Rule;
    DWORD Error;

    Rule = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Rule));
    if (Rule == NULL)
        return ERROR_OUTOFMEMORY;
    ASSERT(*Parser->Tail == NULL);
    *Parser->Tail = Rule;
    Parser->Tail = &Rule->Next;
    Rule->Group = Parser->Group;
    Rule->Suppress = Suppress;
    Rule->Channel = CopyText(Channel, wcslen(Channel));
    if (Rule->Channel == NULL)
        return ERROR_OUTOFMEMORY;
    Error = CompileEventFilter(Text, &Rule->Filter);
    if (Error == ERROR_OUTOFMEMORY || !Parser->Tolerate)
        return Error;
    Rule->Status = Error;
    return ERROR_SUCCESS;
}

static DWORD
ReadRule(PRULE_PARSER Parser, const TAG *Query, const TAG *Tag, BOOL Suppress)
{
    PCWSTR Start = Parser->Text, Channel = Tag->Path;
    PWSTR Text;
    DWORD Error;
    TAG Close;

    if (Channel == NULL)
        Channel = Query->Path != NULL ? Query->Path : Parser->Path;
    if (Tag->Kind != TagOpen || Channel == NULL || *Channel == UNICODE_NULL)
        return ERROR_EVT_INVALID_QUERY;
    Parser->Text = wcschr(Start, L'<');
    if (Parser->Text == NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    if (Parser->Text == Start && Start[1] == L'/')
        return ERROR_INVALID_PARAMETER;
    Error = DecodeText(Start, Parser->Text - Start, &Text);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ReadTag(Parser, &Close);
    if (Error == ERROR_SUCCESS)
    {
        Error = Close.Kind == TagClose ? CheckClose(&Close, Suppress ? L"Suppress" : L"Select") : ERROR_EVT_INVALID_QUERY;
        FreeTag(&Close);
    }
    if (Error == ERROR_SUCCESS)
        Error = AddRule(Parser, Channel, Text, Suppress);
    HeapFree(GetProcessHeap(), 0, Text);
    return Error;
}

static DWORD
ReadQuery(PRULE_PARSER Parser, const TAG *Query)
{
    BOOL Suppress, Selected = FALSE, Closed = FALSE;
    DWORD Error;
    TAG Tag;

    if (Query->Kind != TagOpen || !IsName(Query->Name, Query->Length, L"Query"))
        return ERROR_EVT_INVALID_QUERY;
    while (!Closed)
    {
        Error = ReadTag(Parser, &Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        Suppress = IsName(Tag.Name, Tag.Length, L"Suppress");
        if (Tag.Kind == TagClose)
        {
            Closed = TRUE;
            Error = CheckClose(&Tag, L"Query");
        }
        else if (Suppress || IsName(Tag.Name, Tag.Length, L"Select"))
        {
            Error = ReadRule(Parser, Query, &Tag, Suppress);
            Selected = Selected || !Suppress;
        }
        else
            Error = ERROR_EVT_INVALID_QUERY;
        FreeTag(&Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    return Selected ? ERROR_SUCCESS : ERROR_EVT_INVALID_QUERY;
}

static DWORD
ReadQueryList(PRULE_PARSER Parser)
{
    BOOL Closed = FALSE;
    DWORD Error;
    TAG Tag;

    SkipSpace(Parser);
    if (StartsWith(Parser->Text, L"<?xml"))
    {
        Error = SkipMarkup(Parser, L"?>");
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    Error = ReadTag(Parser, &Tag);
    if (Error != ERROR_SUCCESS)
        return Error;
    ASSERT(Tag.Path == NULL);
    if (Tag.Kind != TagOpen || !IsName(Tag.Name, Tag.Length, L"QueryList"))
        return ERROR_EVT_INVALID_QUERY;
    while (!Closed)
    {
        Error = ReadTag(Parser, &Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        Closed = Tag.Kind == TagClose;
        Error = Closed ? CheckClose(&Tag, L"QueryList") : ReadQuery(Parser, &Tag);
        FreeTag(&Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!Closed)
            Parser->Group++;
    }
    Error = SkipMisc(Parser);
    if (Error == ERROR_SUCCESS && *Parser->Text != UNICODE_NULL)
        Error = ERROR_EVT_MALFORMED_XML_TEXT;
    if (Error == ERROR_SUCCESS && Parser->Group == 0)
        Error = ERROR_INVALID_PARAMETER;
    return Error;
}

DWORD
ParseQueryRules(
    _In_opt_ PCWSTR Path,
    _In_opt_ PCWSTR Text,
    _In_ BOOL Tolerate,
    _Outptr_result_maybenull_ PQUERY_RULE *Rules)
{
    RULE_PARSER Parser = { Text != NULL ? Text : L"*", Path, Tolerate, 0, Rules };
    DWORD Error;

    *Rules = NULL;
    SkipSpace(&Parser);
    if (*Parser.Text == L'<')
        Error = ReadQueryList(&Parser);
    else if (Path == NULL || *Path == UNICODE_NULL)
        Error = ERROR_EVT_INVALID_CHANNEL_PATH;
    else
        Error = AddRule(&Parser, Path, Parser.Text, FALSE);
    if (Error != ERROR_SUCCESS)
    {
        FreeQueryRules(*Rules);
        *Rules = NULL;
        return Error;
    }
    ASSERT(*Rules != NULL);
    return ERROR_SUCCESS;
}

static BOOL
MatchRule(const QUERY_RULE *Rule, PCWSTR Channel, const EVENT_DOCUMENT *Document)
{
    return Rule->Filter != NULL && _wcsicmp(Rule->Channel, Channel) == 0 && MatchEventFilter(Rule->Filter, Document);
}

BOOL
MatchQueryRules(
    _In_ const QUERY_RULE *Rules,
    _In_ PCWSTR Channel,
    _In_ const EVENT_DOCUMENT *Document)
{
    const QUERY_RULE *Rule, *Other;

    for (Rule = Rules; Rule != NULL; Rule = Rule->Next)
    {
        if (Rule->Suppress || !MatchRule(Rule, Channel, Document))
            continue;
        for (Other = Rules; Other != NULL; Other = Other->Next)
        {
            if (Other->Suppress && Other->Group == Rule->Group && MatchRule(Other, Channel, Document))
                break;
        }
        if (Other == NULL)
            return TRUE;
    }
    return FALSE;
}

VOID
FreeQueryRules(
    _In_opt_ PQUERY_RULE Rules)
{
    PQUERY_RULE Next;

    for (; Rules != NULL; Rules = Next)
    {
        Next = Rules->Next;
        FreeEventFilter(Rules->Filter);
        if (Rules->Channel != NULL)
            HeapFree(GetProcessHeap(), 0, Rules->Channel);
        HeapFree(GetProcessHeap(), 0, Rules);
    }
}
