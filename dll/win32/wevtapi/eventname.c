/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display names of the level, task, opcode and keywords of an event
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "wevtapi_private.h"
#include <winmeta.h>

#define NDEBUG
#include <libernt/debug.h>

#define EVENT_NAME_NO_TASK       0x100
#define EVENT_NAME_OPCODE_INFO   0x101
#define EVENT_NAME_CLASSIC       0x102
#define EVENT_NAME_AUDIT_SUCCESS 0x103
#define EVENT_NAME_AUDIT_FAILURE 0x104

static DWORD
LoadName(DWORD Id, LANGID Language, PWSTR *Text)
{
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS,
                        GetModuleHandleW(L"wevtapi.dll"), Id, Language, (PWSTR)Text, 0, NULL))
    {
        *Text = NULL;
        return ERROR_EVT_MESSAGE_NOT_FOUND;
    }
    return ERROR_SUCCESS;
}

static ULONG
TrimName(PWSTR Text)
{
    ULONG Length = wcslen(Text);

    while (Length != 0 && (Text[Length - 1] == L'\r' || Text[Length - 1] == L'\n'))
        Length--;
    Text[Length] = UNICODE_NULL;
    return Length;
}

static DWORD
GetLevelName(const EVENTLOGRECORD *Record, LANGID Language, PWSTR *Text)
{
    if (Record->EventType == EVENTLOG_ERROR_TYPE)
        return LoadName(WINEVENT_LEVEL_ERROR, Language, Text);
    if (Record->EventType == EVENTLOG_WARNING_TYPE)
        return LoadName(WINEVENT_LEVEL_WARNING, Language, Text);
    return LoadName(WINEVENT_LEVEL_INFO, Language, Text);
}

static DWORD
GetKeywordNames(const EVENTLOGRECORD *Record, LANGID Language, PWSTR *Text, PULONG Length)
{
    ULONG AuditLength = 0, ClassicLength;
    PWSTR Audit = NULL, Classic = NULL;
    DWORD Error = ERROR_SUCCESS;

    if (Record->EventType == EVENTLOG_AUDIT_SUCCESS)
        Error = LoadName(EVENT_NAME_AUDIT_SUCCESS, Language, &Audit);
    else if (Record->EventType == EVENTLOG_AUDIT_FAILURE)
        Error = LoadName(EVENT_NAME_AUDIT_FAILURE, Language, &Audit);
    if (Error == ERROR_SUCCESS)
        Error = LoadName(EVENT_NAME_CLASSIC, Language, &Classic);
    if (Error == ERROR_SUCCESS)
    {
        AuditLength = Audit != NULL ? TrimName(Audit) + 1 : 0;
        ClassicLength = TrimName(Classic) + 1;
        *Length = AuditLength + ClassicLength;
        *Text = LocalAlloc(LMEM_ZEROINIT, (*Length + 1) * sizeof(WCHAR));
        if (*Text == NULL)
            Error = ERROR_OUTOFMEMORY;
        else
        {
            CopyMemory(*Text, Audit, AuditLength * sizeof(WCHAR));
            CopyMemory(*Text + AuditLength, Classic, ClassicLength * sizeof(WCHAR));
        }
    }
    LocalFree(Audit);
    LocalFree(Classic);
    return Error;
}

DWORD
GetEventName(
    _In_opt_ const struct channel_handle *Publisher,
    _In_ const EVENTLOGRECORD *Record,
    _In_ DWORD Kind,
    _Outptr_ PWSTR *Text,
    _Out_ PULONG Length)
{
    const LANGID Language = Publisher != NULL ? Publisher->language : 0;
    DWORD Error = ERROR_EVT_MESSAGE_ID_NOT_FOUND;

    *Text = NULL;
    *Length = 0;
    switch (Kind)
    {
        case EvtFormatMessageLevel:
            Error = GetLevelName(Record, Language, Text);
            break;
        case EvtFormatMessageTask:
            if (Record->EventCategory == 0)
                Error = LoadName(EVENT_NAME_NO_TASK, Language, Text);
            else if (Publisher != NULL)
                Error = load_message(Publisher->category_files, Language, Record->EventCategory, FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Text);
            else
                Error = ERROR_EVT_MESSAGE_NOT_FOUND;
            if (Error == ERROR_EVT_MESSAGE_LOCALE_NOT_FOUND)
                Error = ERROR_EVT_MESSAGE_NOT_FOUND;
            break;
        case EvtFormatMessageOpcode:
            if (HIWORD(Record->EventID) == 0)
                Error = LoadName(EVENT_NAME_OPCODE_INFO, Language, Text);
            break;
        case EvtFormatMessageKeyword:
            Error = GetKeywordNames(Record, Language, Text, Length);
            break;
        default:
            ASSERT(Kind == EvtFormatMessageChannel || Kind == EvtFormatMessageProvider);
            break;
    }
    ASSERT((*Text != NULL) == (Error == ERROR_SUCCESS));
    if (Error == ERROR_SUCCESS && Kind != EvtFormatMessageKeyword)
    {
        *Length = TrimName(*Text);
        if (Kind == EvtFormatMessageOpcode)
            ++*Length;
    }
    return Error;
}

DWORD
RenderEventWithNames(
    _In_opt_ const struct channel_handle *Publisher,
    _In_ const EVENTLOGRECORD *Record,
    _In_opt_ PWSTR Message,
    _Outptr_ PWSTR *Text)
{
    static const DWORD Kinds[] = { EvtFormatMessageLevel, EvtFormatMessageTask, EvtFormatMessageOpcode, EvtFormatMessageKeyword };
    PWSTR Names[ARRAYSIZE(Kinds)] = { NULL };
    WCHAR Culture[LOCALE_NAME_MAX_LENGTH];
    PEVENT_DOCUMENT Document = NULL;
    RENDERING_INFO Info;
    DWORD Error, i;
    ULONG Length;
    LCID Locale;

    *Text = NULL;
    Locale = Publisher != NULL && Publisher->language != 0 ? MAKELCID(Publisher->language, SORT_DEFAULT) : LOCALE_USER_DEFAULT;
    if (!LCIDToLocaleName(Locale, Culture, ARRAYSIZE(Culture), 0))
        return GetLastError();
    if (Message != NULL)
        TrimName(Message);
    Error = CreateEventDocument(Record, (PCWSTR)((const BYTE *)Record + Record->Length), &Document);
    for (i = 0; Error == ERROR_SUCCESS && i < ARRAYSIZE(Kinds); i++)
    {
        Error = GetEventName(Publisher, Record, Kinds[i], &Names[i], &Length);
        if (Error == ERROR_EVT_MESSAGE_NOT_FOUND || Error == ERROR_EVT_MESSAGE_ID_NOT_FOUND)
            Error = ERROR_SUCCESS;
    }
    if (Error == ERROR_SUCCESS)
    {
        Info.Culture = Culture;
        Info.Message = Message;
        Info.Level = Names[0];
        Info.Task = Names[1];
        Info.Opcode = Names[2];
        Info.Keywords = Names[3];
        Error = RenderEventXml(Document, &Info, Text);
    }
    for (i = 0; i < ARRAYSIZE(Names); i++)
        LocalFree(Names[i]);
    FreeEventDocument(Document);
    return Error;
}
