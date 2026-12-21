/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Structured queries that select and suppress events of several channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "eventdoc.h"
#include "tagreader.h"

#define NDEBUG
#include <libernt/debug.h>

#define FILE_PREFIX        L"file://"
#define FILE_PREFIX_LENGTH (ARRAYSIZE(FILE_PREFIX) - 1)

typedef struct _RULE_TAG
{
    TAG Tag;
    PWSTR Path;
} RULE_TAG, *PRULE_TAG;

typedef struct _RULE_PARSER
{
    TAG_READER Reader;
    PCWSTR Path;
    BOOL File;
    BOOL Tolerate;
    ULONG Group;
    PQUERY_RULE *Tail;
} RULE_PARSER, *PRULE_PARSER;

static DWORD
SetRuleAttribute(
    _In_ const TAG *Tag,
    _Inout_opt_ PVOID Context,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ ULONG NameLength,
    _In_reads_(ValueLength) PCWSTR Value,
    _In_ ULONG ValueLength)
{
    const BOOL Query = IsTagName(Tag->Name, Tag->Length, L"Query");
    const BOOL Rule = IsTagName(Tag->Name, Tag->Length, L"Select") || IsTagName(Tag->Name, Tag->Length, L"Suppress");
    PRULE_TAG RuleTag = Context;
    ULONG i;

    ASSERT(RuleTag != NULL);

    if (Query && IsTagName(Name, NameLength, L"Id"))
    {
        for (i = 0; i < ValueLength; i++)
        {
            if (Value[i] < L'0' || Value[i] > L'9')
                return ERROR_EVT_INVALID_QUERY;
        }
        return ValueLength != 0 ? ERROR_SUCCESS : ERROR_EVT_INVALID_QUERY;
    }
    if ((!Query && !Rule) || !IsTagName(Name, NameLength, L"Path"))
        return ERROR_EVT_INVALID_QUERY;
    if (RuleTag->Path != NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    return DecodeTagText(Value, ValueLength, &RuleTag->Path);
}

static VOID
FreeRuleTag(PRULE_TAG Tag)
{
    if (Tag->Path != NULL)
        HeapFree(GetProcessHeap(), 0, Tag->Path);
    Tag->Path = NULL;
}

static DWORD
ReadRuleTag(PRULE_PARSER Parser, PRULE_TAG Tag)
{
    DWORD Error;

    Tag->Path = NULL;
    Error = ReadTag(&Parser->Reader, &Tag->Tag, Tag);
    if (Error != ERROR_SUCCESS)
        FreeRuleTag(Tag);
    return Error;
}

static DWORD
AddRule(PRULE_PARSER Parser, PCWSTR Channel, PCWSTR Text, BOOL Suppress)
{
    const BOOL Marked = Channel != Parser->Path && _wcsnicmp(Channel, FILE_PREFIX, FILE_PREFIX_LENGTH) == 0;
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
    Rule->File = Marked || (Parser->File && Channel == Parser->Path);
    Rule->PathOffset = Marked ? FILE_PREFIX_LENGTH : 0;
    Rule->Channel = CopyTagText(Channel, wcslen(Channel));
    if (Rule->Channel == NULL)
        return ERROR_OUTOFMEMORY;
    Error = CompileEventFilter(Text, &Rule->Filter);
    if (Error == ERROR_OUTOFMEMORY || !Parser->Tolerate)
        return Error;
    Rule->Status = Error;
    return ERROR_SUCCESS;
}

static DWORD
ReadRule(PRULE_PARSER Parser, const RULE_TAG *Query, const RULE_TAG *Tag, BOOL Suppress)
{
    PCWSTR Start = Parser->Reader.Text, Channel = Tag->Path;
    PWSTR Text;
    DWORD Error;
    RULE_TAG Close;

    if (Channel == NULL)
        Channel = Query->Path != NULL ? Query->Path : Parser->Path;
    if (Tag->Tag.Kind != TagOpen || Channel == NULL || *Channel == UNICODE_NULL)
        return ERROR_EVT_INVALID_QUERY;
    Parser->Reader.Text = wcschr(Start, L'<');
    if (Parser->Reader.Text == NULL)
        return ERROR_EVT_MALFORMED_XML_TEXT;
    if (Parser->Reader.Text == Start && Start[1] == L'/')
        return ERROR_INVALID_PARAMETER;
    Error = DecodeTagText(Start, Parser->Reader.Text - Start, &Text);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ReadRuleTag(Parser, &Close);
    if (Error == ERROR_SUCCESS)
    {
        if (Close.Tag.Kind == TagClose)
            Error = CheckCloseTag(&Close.Tag, Suppress ? L"Suppress" : L"Select");
        else
            Error = ERROR_EVT_INVALID_QUERY;
        FreeRuleTag(&Close);
    }
    if (Error == ERROR_SUCCESS)
        Error = AddRule(Parser, Channel, Text, Suppress);
    HeapFree(GetProcessHeap(), 0, Text);
    return Error;
}

static DWORD
ReadQuery(PRULE_PARSER Parser, const RULE_TAG *Query)
{
    BOOL Suppress, Selected = FALSE, Closed = FALSE;
    DWORD Error;
    RULE_TAG Tag;

    if (Query->Tag.Kind != TagOpen || !IsTagName(Query->Tag.Name, Query->Tag.Length, L"Query"))
        return ERROR_EVT_INVALID_QUERY;
    while (!Closed)
    {
        Error = ReadRuleTag(Parser, &Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        Suppress = IsTagName(Tag.Tag.Name, Tag.Tag.Length, L"Suppress");
        if (Tag.Tag.Kind == TagClose)
        {
            Closed = TRUE;
            Error = CheckCloseTag(&Tag.Tag, L"Query");
        }
        else if (Suppress || IsTagName(Tag.Tag.Name, Tag.Tag.Length, L"Select"))
        {
            Error = ReadRule(Parser, Query, &Tag, Suppress);
            Selected = Selected || !Suppress;
        }
        else
            Error = ERROR_EVT_INVALID_QUERY;
        FreeRuleTag(&Tag);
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
    RULE_TAG Tag;

    Tag.Path = NULL;
    Error = ReadFirstTag(&Parser->Reader, &Tag.Tag, &Tag);
    FreeRuleTag(&Tag);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Tag.Tag.Kind != TagOpen || !IsTagName(Tag.Tag.Name, Tag.Tag.Length, L"QueryList"))
        return ERROR_EVT_INVALID_QUERY;
    while (!Closed)
    {
        Error = ReadRuleTag(Parser, &Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        Closed = Tag.Tag.Kind == TagClose;
        Error = Closed ? CheckCloseTag(&Tag.Tag, L"QueryList") : ReadQuery(Parser, &Tag);
        FreeRuleTag(&Tag);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!Closed)
            Parser->Group++;
    }
    Error = CheckLastTag(&Parser->Reader);
    if (Error == ERROR_SUCCESS && Parser->Group == 0)
        Error = ERROR_INVALID_PARAMETER;
    return Error;
}

DWORD
ParseQueryRules(
    _In_opt_ PCWSTR Path,
    _In_opt_ PCWSTR Text,
    _In_ BOOL File,
    _In_ BOOL Tolerate,
    _Outptr_result_maybenull_ PQUERY_RULE *Rules)
{
    RULE_PARSER Parser = { { Text != NULL ? Text : L"*", ERROR_EVT_INVALID_QUERY, SetRuleAttribute }, Path, File, Tolerate, 0,
                           Rules };
    DWORD Error;

    *Rules = NULL;
    while (IsTagSpace(*Parser.Reader.Text))
        Parser.Reader.Text++;
    if (*Parser.Reader.Text == L'<')
        Error = ReadQueryList(&Parser);
    else if (File && Path != NULL && *Path == UNICODE_NULL)
        Error = ERROR_INVALID_PARAMETER;
    else if (Path == NULL || *Path == UNICODE_NULL)
        Error = ERROR_EVT_INVALID_CHANNEL_PATH;
    else
        Error = AddRule(&Parser, Path, Parser.Reader.Text, FALSE);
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
