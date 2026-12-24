/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List and show publishers of events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wevtutil.h"
#include <objbase.h>

typedef struct _FIELD
{
    PCWSTR Name;
    EVT_PUBLISHER_METADATA_PROPERTY_ID Property;
} FIELD;

typedef struct _PUBLISHER_GROUP
{
    PCWSTR Group;
    PCWSTR Item;
    EVT_PUBLISHER_METADATA_PROPERTY_ID Property;
    FIELD Fields[3];
    EVT_PUBLISHER_METADATA_PROPERTY_ID Message;
} PUBLISHER_GROUP;

static const PUBLISHER_GROUP Groups[] =
{
    { L"channels", L"channel", EvtPublisherMetadataChannelReferences,
      { { L"name", EvtPublisherMetadataChannelReferencePath }, { L"id", EvtPublisherMetadataChannelReferenceID },
        { L"flags", EvtPublisherMetadataChannelReferenceFlags } }, EvtPublisherMetadataChannelReferenceMessageID },
    { L"levels", L"level", EvtPublisherMetadataLevels,
      { { L"name", EvtPublisherMetadataLevelName }, { L"value", EvtPublisherMetadataLevelValue } },
      EvtPublisherMetadataLevelMessageID },
    { L"opcodes", L"opcode", EvtPublisherMetadataOpcodes,
      { { L"name", EvtPublisherMetadataOpcodeName }, { L"value", EvtPublisherMetadataOpcodeValue } },
      EvtPublisherMetadataOpcodeMessageID },
    { L"tasks", L"task", EvtPublisherMetadataTasks,
      { { L"name", EvtPublisherMetadataTaskName }, { L"value", EvtPublisherMetadataTaskValue },
        { L"eventGUID", EvtPublisherMetadataTaskEventGuid } }, EvtPublisherMetadataTaskMessageID },
    { L"keywords", L"keyword", EvtPublisherMetadataKeywords,
      { { L"name", EvtPublisherMetadataKeywordName }, { L"mask", EvtPublisherMetadataKeywordValue } },
      EvtPublisherMetadataKeywordMessageID },
};

typedef struct _PUBLISHER_VIEW
{
    EVT_HANDLE Publisher;
    BOOL Xml;
    BOOL Messages;
} PUBLISHER_VIEW;

DWORD
ListPublishers(const COMMAND_LINE *Line)
{
    WCHAR Name[1024];
    EVT_HANDLE Publishers;
    DWORD Used, Error;

    Publishers = EvtOpenPublisherEnum(Line->Session, 0);
    if (Publishers == NULL)
        return Report(GetLastError(), IDS_LIST_PUBLISHERS, NULL);
    while (EvtNextPublisherId(Publishers, ARRAYSIZE(Name), Name, &Used))
        Print(L"%ls\r\n", Name);
    Error = GetLastError();
    EvtClose(Publishers);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Report(Error, IDS_LIST_PUBLISHERS, NULL);
}

static PWSTR
GetMessageText(const PUBLISHER_VIEW *View, DWORD Id)
{
    WCHAR Number[16];
    DWORD Used = 0;
    PWSTR Text;

    if (Id == MAXDWORD)
        return NULL;
    if (!View->Messages)
    {
        _snwprintf(Number, ARRAYSIZE(Number), L"%lu", Id);
        return _wcsdup(Number);
    }
    if (EvtFormatMessage(View->Publisher, NULL, Id, 0, NULL, EvtFormatMessageId, 0, NULL, &Used) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Text = calloc(Used + 1, sizeof(WCHAR));
    if (Text != NULL)
        EvtFormatMessage(View->Publisher, NULL, Id, 0, NULL, EvtFormatMessageId, Used, Text, &Used);
    return Text;
}

static VOID
PrintField(const PUBLISHER_VIEW *View, PCWSTR Indent, PCWSTR Name, PCWSTR Text)
{
    if (!View->Xml)
    {
        Print(L"%ls%ls: %ls\r\n", Indent, Name, Text);
        return;
    }
    Print(L" %ls=\"", Name);
    PrintXml(Text);
    Print(L"\"");
}

static VOID
PrintPublisherMessage(const PUBLISHER_VIEW *View, PCWSTR Indent, const EVT_VARIANT *Value)
{
    PWSTR Text = Value != NULL && Value->Type == EvtVarTypeUInt32 ? GetMessageText(View, Value->UInt32Val) : NULL;

    PrintField(View, Indent, L"message", Text != NULL ? Text : L"");
    free(Text);
}

static VOID
PrintVariant(const PUBLISHER_VIEW *View, PCWSTR Indent, PCWSTR Name, const EVT_VARIANT *Value)
{
    WCHAR Text[40];

    Text[0] = UNICODE_NULL;
    if (Value->Type == EvtVarTypeString)
    {
        PrintField(View, Indent, Name, Value->StringVal != NULL ? Value->StringVal : L"");
        return;
    }
    if (Value->Type == EvtVarTypeUInt32)
        _snwprintf(Text, ARRAYSIZE(Text), L"%lu", (ULONG)Value->UInt32Val);
    else if (Value->Type == EvtVarTypeUInt64)
        _snwprintf(Text, ARRAYSIZE(Text), L"%I64x", Value->UInt64Val);
    else if (Value->Type == EvtVarTypeGuid && StringFromGUID2(Value->GuidVal, Text, ARRAYSIZE(Text)))
    {
        _wcslwr(Text);
        Text[37] = UNICODE_NULL;
        PrintField(View, Indent, Name, Text + 1);
        return;
    }
    PrintField(View, Indent, Name, Text);
}

static PEVT_VARIANT
GetProperty(EVT_HANDLE Publisher, EVT_PUBLISHER_METADATA_PROPERTY_ID Property)
{
    PEVT_VARIANT Value;
    DWORD Used = 0;

    if (EvtGetPublisherMetadataProperty(Publisher, Property, 0, 0, NULL, &Used) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Value = calloc(1, Used);
    if (Value != NULL && EvtGetPublisherMetadataProperty(Publisher, Property, 0, Used, Value, &Used))
        return Value;
    free(Value);
    return NULL;
}

static PEVT_VARIANT
GetElement(EVT_HANDLE Array, EVT_PUBLISHER_METADATA_PROPERTY_ID Property, DWORD Index)
{
    PEVT_VARIANT Value;
    DWORD Used = 0;

    if (EvtGetObjectArrayProperty(Array, Property, Index, 0, 0, NULL, &Used) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Value = calloc(1, Used);
    if (Value != NULL && EvtGetObjectArrayProperty(Array, Property, Index, 0, Used, Value, &Used))
        return Value;
    free(Value);
    return NULL;
}

static VOID
PrintElement(const PUBLISHER_VIEW *View, const PUBLISHER_GROUP *Group, EVT_HANDLE Array, DWORD Index)
{
    PEVT_VARIANT Value;
    ULONG i;

    Print(View->Xml ? L"    <%ls" : L"  %ls:\r\n", Group->Item);
    for (i = 0; i < ARRAYSIZE(Group->Fields) && Group->Fields[i].Name != NULL; i++)
    {
        Value = GetElement(Array, Group->Fields[i].Property, Index);
        if (Value == NULL)
            continue;
        PrintVariant(View, L"    ", Group->Fields[i].Name, Value);
        if (!View->Xml && Group->Fields[i].Property == EvtPublisherMetadataOpcodeValue)
            Print(L"      task: %u\r\n      opcode: %u\r\n", LOWORD(Value->UInt32Val), HIWORD(Value->UInt32Val));
        free(Value);
    }
    Value = GetElement(Array, Group->Message, Index);
    PrintPublisherMessage(View, L"    ", Value);
    free(Value);
    if (View->Xml)
        Print(L">\r\n    </%ls>\r\n", Group->Item);
}

static VOID
PrintGroup(const PUBLISHER_VIEW *View, const PUBLISHER_GROUP *Group)
{
    const PEVT_VARIANT Value = GetProperty(View->Publisher, Group->Property);
    DWORD Count = 0, Index;

    Print(View->Xml ? L"  <%ls>\r\n" : L"%ls:\r\n", Group->Group);
    if (Value != NULL && Value->Type == EvtVarTypeEvtHandle)
    {
        if (!EvtGetObjectArraySize(Value->EvtHandleVal, &Count))
            Count = 0;
        for (Index = 0; Index < Count; Index++)
            PrintElement(View, Group, Value->EvtHandleVal, Index);
        EvtClose(Value->EvtHandleVal);
    }
    free(Value);
    if (View->Xml)
        Print(L"  </%ls>\r\n", Group->Group);
}

static VOID
PrintPublisher(const PUBLISHER_VIEW *View, PCWSTR Name)
{
    static const FIELD Fields[] =
    {
        { L"guid", EvtPublisherMetadataPublisherGuid },
        { L"helpLink", EvtPublisherMetadataHelpLink },
        { L"resourceFileName", EvtPublisherMetadataResourceFilePath },
        { L"parameterFileName", EvtPublisherMetadataParameterFilePath },
        { L"messageFileName", EvtPublisherMetadataMessageFilePath },
    };
    PEVT_VARIANT Value;
    ULONG i;

    if (View->Xml)
        Print(L"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<provider");
    PrintField(View, L"", L"name", Name);
    for (i = 0; i < ARRAYSIZE(Fields); i++)
    {
        Value = GetProperty(View->Publisher, Fields[i].Property);
        if (Value != NULL && (Value->Type != EvtVarTypeNull || Fields[i].Property == EvtPublisherMetadataHelpLink))
            PrintVariant(View, L"", Fields[i].Name, Value);
        free(Value);
    }
    Value = GetProperty(View->Publisher, EvtPublisherMetadataPublisherMessageID);
    PrintPublisherMessage(View, L"", Value);
    free(Value);
    if (View->Xml)
        Print(L" xmlns=\"http://schemas.microsoft.com/win/2004/08/events\">\r\n");
    for (i = 0; i < ARRAYSIZE(Groups); i++)
        PrintGroup(View, &Groups[i]);
}

DWORD
ShowPublisher(const COMMAND_LINE *Line)
{
    static const PCWSTR Formats[] = { L"Text", L"XML" };
    const PCWSTR Name = Line->Arguments[0];
    PUBLISHER_VIEW View;
    EVT_HANDLE Events;
    ULONG Format;
    BOOL ShowEvents;
    DWORD Error;

    Error = GetFormatOption(Line, Formats, ARRAYSIZE(Formats), &Format);
    if (Error != ERROR_SUCCESS)
        return Error;
    GetBooleanOption(Line, OptionGetEvents, &ShowEvents);
    GetBooleanOption(Line, OptionGetMessage, &View.Messages);
    View.Xml = Format != 0;
    View.Publisher = EvtOpenPublisherMetadata(Line->Session, Name, NULL, 0, 0);
    if (View.Publisher == NULL)
        return Report(GetLastError(), IDS_OPEN_PUBLISHER, Name);
    PrintPublisher(&View, Name);
    if (ShowEvents)
    {
        Events = EvtOpenEventMetadataEnum(View.Publisher, 0);
        if (Events == NULL)
            Error = Report(GetLastError(), IDS_OPEN_EVENTS, Name);
        else
            EvtClose(Events);
        /* TODO: list the events of publishers with a manifest, EvtNextEventMetadata does not exist yet */
    }
    if (Error == ERROR_SUCCESS && View.Xml)
        Print(L"</provider>\r\n");
    EvtClose(View.Publisher);
    return Error;
}
