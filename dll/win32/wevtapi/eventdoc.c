/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Element tree of a classic event record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "eventdoc.h"
#include "logfile.h"
#include <winmeta.h>

#define NDEBUG
#include <libernt/debug.h>

#define FIXED_NODES       32
#define TICKS_PER_SECOND  10000000ULL
#define TICKS_UNTIL_1970  116444736000000000ULL

static PEVENT_NODE
AddNode(PEVENT_DOCUMENT Document, PEVENT_NODE Parent, PEVENT_NODE Previous, PCWSTR Name, BOOL Attribute)
{
    PEVENT_NODE Node;

    ASSERT(Document->Count < Document->Capacity);
    ASSERT(Previous == NULL || Previous->Next == NULL);

    Node = &Document->Nodes[Document->Count++];
    Node->Name = Name;
    Node->Attribute = Attribute;
    if (Previous != NULL)
        Previous->Next = Node;
    else if (Parent != NULL)
        Parent->Child = Node;
    return Node;
}

static VOID
SetNumber(PEVENT_NODE Node, DWORD Type, ULONGLONG Value)
{
    Node->Value.Type = Type;
    if (Type == EvtVarTypeByte)
        Node->Value.ByteVal = (UINT8)Value;
    else if (Type == EvtVarTypeUInt16)
        Node->Value.UInt16Val = (UINT16)Value;
    else if (Type == EvtVarTypeUInt32)
        Node->Value.UInt32Val = (UINT32)Value;
    else
        Node->Value.UInt64Val = Value;
}

static VOID
SetString(PEVENT_NODE Node, PCWSTR Value, ULONG Length)
{
    ASSERT(Value[Length] == UNICODE_NULL);

    Node->Value.Type = EvtVarTypeString;
    Node->Value.Count = Length;
    Node->Value.StringVal = Value;
}

static BOOL
TakeString(PCWSTR *Text, PULONG Remaining, PCWSTR *Value, PULONG Length)
{
    *Value = *Text;
    *Length = wcsnlen(*Text, *Remaining);
    if (*Length == *Remaining)
        return FALSE;
    *Text += *Length + 1;
    *Remaining -= *Length + 1;
    return TRUE;
}

static BYTE
LevelFromType(WORD Type)
{
    switch (Type)
    {
        case EVENTLOG_ERROR_TYPE:
            return WINEVENT_LEVEL_ERROR;
        case EVENTLOG_WARNING_TYPE:
            return WINEVENT_LEVEL_WARNING;
        case EVENTLOG_INFORMATION_TYPE:
            return WINEVENT_LEVEL_INFO;
        default:
            return WINEVENT_LEVEL_LOG_ALWAYS;
    }
}

static ULONGLONG
KeywordsFromType(WORD Type)
{
    if (Type == EVENTLOG_AUDIT_SUCCESS)
        return WINEVENT_KEYWORD_EVENTLOG_CLASSIC | WINEVENT_KEYWORD_AUDIT_SUCCESS;
    if (Type == EVENTLOG_AUDIT_FAILURE)
        return WINEVENT_KEYWORD_EVENTLOG_CLASSIC | WINEVENT_KEYWORD_AUDIT_FAILURE;
    return WINEVENT_KEYWORD_EVENTLOG_CLASSIC;
}

static BOOL
IsInRecord(const EVENTLOGRECORD *Record, DWORD Offset, DWORD Length)
{
    const DWORD End = Record->Length - sizeof(DWORD);

    return Offset >= sizeof(*Record) && Offset <= End && Length <= End - Offset;
}

static DWORD
AddUserSid(PEVENT_DOCUMENT Document, PEVENT_NODE Security, const EVENTLOGRECORD *Record)
{
    PEVENT_NODE Node;
    PSID Sid;

    if (Record->UserSidLength == 0)
        return ERROR_SUCCESS;
    if (!IsInRecord(Record, Record->UserSidOffset, Record->UserSidLength) ||
        Record->UserSidOffset % sizeof(DWORD) != 0 ||
        Record->UserSidLength < FIELD_OFFSET(SID, SubAuthority))
        return ERROR_INVALID_DATA;
    Sid = (PSID)((PBYTE)Record + Record->UserSidOffset);
    if (GetSidLengthRequired(((SID *)Sid)->SubAuthorityCount) != Record->UserSidLength || !IsValidSid(Sid))
        return ERROR_INVALID_DATA;

    Node = AddNode(Document, Security, NULL, L"UserID", TRUE);
    Node->Value.Type = EvtVarTypeSid;
    Node->Value.Count = Record->UserSidLength;
    Node->Value.SidVal = Sid;
    return ERROR_SUCCESS;
}

static DWORD
AddSystem(PEVENT_DOCUMENT Document, PEVENT_NODE System, const EVENTLOGRECORD *Record, PCWSTR Channel)
{
    PCWSTR Text = (PCWSTR)(Record + 1), Provider, Computer;
    ULONG Remaining = (Record->Length - sizeof(*Record) - sizeof(DWORD)) / sizeof(WCHAR);
    ULONG ProviderLength, ComputerLength;
    PEVENT_NODE Node, Attribute;

    if (!TakeString(&Text, &Remaining, &Provider, &ProviderLength) ||
        !TakeString(&Text, &Remaining, &Computer, &ComputerLength))
        return ERROR_INVALID_DATA;

    Node = AddNode(Document, System, NULL, L"Provider", FALSE);
    SetString(AddNode(Document, Node, NULL, L"Name", TRUE), Provider, ProviderLength);
    Node = AddNode(Document, System, Node, L"EventID", FALSE);
    SetNumber(Node, EvtVarTypeUInt16, LOWORD(Record->EventID));
    SetNumber(AddNode(Document, Node, NULL, L"Qualifiers", TRUE), EvtVarTypeUInt16, HIWORD(Record->EventID));
    Node = AddNode(Document, System, Node, L"Version", FALSE);
    SetNumber(Node, EvtVarTypeByte, 0);
    Node = AddNode(Document, System, Node, L"Level", FALSE);
    SetNumber(Node, EvtVarTypeByte, LevelFromType(Record->EventType));
    Node = AddNode(Document, System, Node, L"Task", FALSE);
    SetNumber(Node, EvtVarTypeUInt16, Record->EventCategory);
    Node = AddNode(Document, System, Node, L"Opcode", FALSE);
    SetNumber(Node, EvtVarTypeByte, WINEVENT_OPCODE_INFO);
    Node = AddNode(Document, System, Node, L"Keywords", FALSE);
    SetNumber(Node, EvtVarTypeHexInt64, KeywordsFromType(Record->EventType));
    Node = AddNode(Document, System, Node, L"TimeCreated", FALSE);
    SetNumber(AddNode(Document, Node, NULL, L"SystemTime", TRUE), EvtVarTypeFileTime,
              Record->TimeGenerated * TICKS_PER_SECOND + TICKS_UNTIL_1970);
    Node = AddNode(Document, System, Node, L"EventRecordID", FALSE);
    SetNumber(Node, EvtVarTypeUInt64, GetEventRecordId(Record));
    Node = AddNode(Document, System, Node, L"Correlation", FALSE);
    Node = AddNode(Document, System, Node, L"Execution", FALSE);
    /* FIXME: the event log service does not record which process reported the event, 0 is returned */
    Attribute = AddNode(Document, Node, NULL, L"ProcessID", TRUE);
    SetNumber(Attribute, EvtVarTypeUInt32, 0);
    SetNumber(AddNode(Document, Node, Attribute, L"ThreadID", TRUE), EvtVarTypeUInt32, 0);
    Node = AddNode(Document, System, Node, L"Channel", FALSE);
    SetString(Node, Channel, wcslen(Channel));
    Node = AddNode(Document, System, Node, L"Computer", FALSE);
    SetString(Node, Computer, ComputerLength);
    Node = AddNode(Document, System, Node, L"Security", FALSE);
    return AddUserSid(Document, Node, Record);
}

static DWORD
AddEventData(PEVENT_DOCUMENT Document, PEVENT_NODE EventData, const EVENTLOGRECORD *Record)
{
    PEVENT_NODE Node = NULL;
    ULONG Remaining, Length;
    PCWSTR Text, Value;
    WORD i;

    if (Record->NumStrings != 0)
    {
        if (!IsInRecord(Record, Record->StringOffset, 0) || Record->StringOffset % sizeof(WCHAR) != 0)
            return ERROR_INVALID_DATA;
        Text = (PCWSTR)((const BYTE *)Record + Record->StringOffset);
        Remaining = (Record->Length - sizeof(DWORD) - Record->StringOffset) / sizeof(WCHAR);
        for (i = 0; i < Record->NumStrings; i++)
        {
            if (!TakeString(&Text, &Remaining, &Value, &Length))
                return ERROR_INVALID_DATA;
            Node = AddNode(Document, EventData, Node, L"Data", FALSE);
            SetString(Node, Value, Length);
        }
    }
    if (Record->DataLength != 0)
    {
        if (!IsInRecord(Record, Record->DataOffset, Record->DataLength))
            return ERROR_INVALID_DATA;
        Node = AddNode(Document, EventData, Node, L"Binary", FALSE);
        Node->Value.Type = EvtVarTypeBinary;
        Node->Value.Count = Record->DataLength;
        Node->Value.BinaryVal = (PBYTE)Record + Record->DataOffset;
    }
    return ERROR_SUCCESS;
}

DWORD
CreateEventDocument(
    _In_ const EVENTLOGRECORD *Record,
    _In_ PCWSTR Channel,
    _Outptr_ PEVENT_DOCUMENT *Document)
{
    PEVENT_DOCUMENT New;
    PEVENT_NODE Node;
    ULONG Capacity;
    DWORD Error;

    ASSERT(Channel != NULL);

    *Document = NULL;
    if (Record->Length < sizeof(*Record) + 2 * sizeof(WCHAR) + sizeof(DWORD) || Record->Length % sizeof(DWORD) != 0)
        return ERROR_INVALID_DATA;
    Capacity = FIXED_NODES + Record->NumStrings;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(EVENT_DOCUMENT, Nodes) + Capacity * sizeof(EVENT_NODE));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    New->Capacity = Capacity;
    New->Root = AddNode(New, NULL, NULL, L"Event", FALSE);
    Node = AddNode(New, New->Root, NULL, L"System", FALSE);
    Error = AddSystem(New, Node, Record, Channel);
    if (Error == ERROR_SUCCESS)
        Error = AddEventData(New, AddNode(New, New->Root, Node, L"EventData", FALSE), Record);
    if (Error != ERROR_SUCCESS)
    {
        FreeEventDocument(New);
        return Error;
    }
    ASSERT(New->Root->Next == NULL);
    *Document = New;
    return ERROR_SUCCESS;
}

VOID
FreeEventDocument(
    _In_opt_ PEVENT_DOCUMENT Document)
{
    if (Document != NULL)
        HeapFree(GetProcessHeap(), 0, Document);
}
