/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LDAP ping messages of the domain controller locator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include "cldap.h"

#define BER_BOOLEAN             0x01
#define BER_INTEGER             0x02
#define BER_OCTET_STRING        0x04
#define BER_ENUMERATED          0x0A
#define BER_SEQUENCE            0x30
#define BER_SET                 0x31
#define LDAP_SEARCH_REQUEST     0x63
#define LDAP_SEARCH_ENTRY       0x64
#define LDAP_FILTER_AND         0xA0
#define LDAP_FILTER_EQUALITY    0xA3

#define BER_LONG_HEADER_SIZE    6

typedef struct _BER_WRITER
{
    PUCHAR Buffer;
    ULONG Size;
    ULONG Used;
    BOOL Failed;
} BER_WRITER, *PBER_WRITER;

typedef struct _BER_READER
{
    const UCHAR *Data;
    ULONG Length;
} BER_READER, *PBER_READER;

static
VOID
BerWrite(
    _Inout_ PBER_WRITER Writer,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    if (Writer->Failed || Length > Writer->Size - Writer->Used)
    {
        Writer->Failed = TRUE;
        return;
    }
    memcpy(Writer->Buffer + Writer->Used, Data, Length);
    Writer->Used += Length;
}

static
VOID
BerWriteValue(
    _Inout_ PBER_WRITER Writer,
    _In_ UCHAR Tag,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    UCHAR Header[4] = { Tag };
    ULONG HeaderSize;

    if (Length < 0x80)
    {
        Header[1] = (UCHAR)Length;
        HeaderSize = 2;
    }
    else
    {
        Header[1] = 0x82;
        Header[2] = (UCHAR)(Length >> 8);
        Header[3] = (UCHAR)Length;
        HeaderSize = 4;
    }
    if (Length > MAXWORD)
        Writer->Failed = TRUE;
    BerWrite(Writer, Header, HeaderSize);
    BerWrite(Writer, Data, Length);
}

static
ULONG
BerOpen(
    _Inout_ PBER_WRITER Writer,
    _In_ UCHAR Tag)
{
    UCHAR Header[BER_LONG_HEADER_SIZE] = { Tag, 0x84 };

    BerWrite(Writer, Header, sizeof(Header));
    return Writer->Used;
}

static
VOID
BerClose(
    _Inout_ PBER_WRITER Writer,
    _In_ ULONG Start)
{
    ULONG Length = Writer->Used - Start;

    if (Writer->Failed)
        return;
    Writer->Buffer[Start - 4] = (UCHAR)(Length >> 24);
    Writer->Buffer[Start - 3] = (UCHAR)(Length >> 16);
    Writer->Buffer[Start - 2] = (UCHAR)(Length >> 8);
    Writer->Buffer[Start - 1] = (UCHAR)Length;
}

static
VOID
BerWriteByte(
    _Inout_ PBER_WRITER Writer,
    _In_ UCHAR Tag,
    _In_ UCHAR Value)
{
    BerWriteValue(Writer, Tag, &Value, sizeof(Value));
}

static
VOID
BerWriteEquality(
    _Inout_ PBER_WRITER Writer,
    _In_ PCSTR Attribute,
    _In_reads_bytes_(Length) const VOID *Value,
    _In_ ULONG Length)
{
    ULONG Item = BerOpen(Writer, LDAP_FILTER_EQUALITY);

    BerWriteValue(Writer, BER_OCTET_STRING, Attribute, (ULONG)strlen(Attribute));
    BerWriteValue(Writer, BER_OCTET_STRING, Value, Length);
    BerClose(Writer, Item);
}

ULONG
CldapBuildPing(
    _In_ const DC_PING_REQUEST *Request,
    _Out_writes_bytes_(Size) PUCHAR Buffer,
    _In_ ULONG Size)
{
    static const CHAR Attribute[] = "Netlogon";
    BER_WRITER Writer = { Buffer, Size, 0, FALSE };
    ULONG Message, Search, Filter, Attributes;
    UCHAR NtVersion[4];

    NtVersion[0] = (UCHAR)Request->NtVersion;
    NtVersion[1] = (UCHAR)(Request->NtVersion >> 8);
    NtVersion[2] = (UCHAR)(Request->NtVersion >> 16);
    NtVersion[3] = (UCHAR)(Request->NtVersion >> 24);

    if (Request->MessageId > CLDAP_MAX_MESSAGE_ID)
        return 0;

    Message = BerOpen(&Writer, BER_SEQUENCE);
    BerWriteByte(&Writer, BER_INTEGER, (UCHAR)Request->MessageId);
    Search = BerOpen(&Writer, LDAP_SEARCH_REQUEST);
    BerWriteValue(&Writer, BER_OCTET_STRING, "", 0);
    BerWriteByte(&Writer, BER_ENUMERATED, 0);
    BerWriteByte(&Writer, BER_ENUMERATED, 0);
    BerWriteByte(&Writer, BER_INTEGER, 0);
    BerWriteByte(&Writer, BER_INTEGER, 0);
    BerWriteByte(&Writer, BER_BOOLEAN, FALSE);

    Filter = BerOpen(&Writer, LDAP_FILTER_AND);
    BerWriteEquality(&Writer, "DnsDomain", Request->DomainName, (ULONG)strlen(Request->DomainName));
    BerWriteEquality(&Writer, "Host", Request->ComputerName, (ULONG)strlen(Request->ComputerName));
    if (Request->DomainGuid)
        BerWriteEquality(&Writer, "DomainGuid", Request->DomainGuid, sizeof(GUID));
    BerWriteEquality(&Writer, "NtVer", NtVersion, sizeof(NtVersion));
    BerWriteEquality(&Writer, "DnsHostName", Request->DnsHostName, (ULONG)strlen(Request->DnsHostName));
    BerClose(&Writer, Filter);

    Attributes = BerOpen(&Writer, BER_SEQUENCE);
    BerWriteValue(&Writer, BER_OCTET_STRING, Attribute, sizeof(Attribute) - 1);
    BerClose(&Writer, Attributes);
    BerClose(&Writer, Search);
    BerClose(&Writer, Message);

    return Writer.Failed ? 0 : Writer.Used;
}

static
BOOL
BerRead(
    _Inout_ PBER_READER Reader,
    _In_ UCHAR Tag,
    _Out_ PBER_READER Value)
{
    ULONG Length, HeaderSize = 2, Count;

    if (Reader->Length < 2 || Reader->Data[0] != Tag)
        return FALSE;

    Length = Reader->Data[1];
    if (Length & 0x80)
    {
        Count = Length & 0x7F;
        if (Count == 0 || Count > sizeof(ULONG) || Reader->Length < 2 + Count)
            return FALSE;
        for (Length = 0; Count != 0; Count--)
            Length = (Length << 8) | Reader->Data[HeaderSize++];
    }
    if (Length > Reader->Length - HeaderSize)
        return FALSE;

    Value->Data = Reader->Data + HeaderSize;
    Value->Length = Length;
    Reader->Data += HeaderSize + Length;
    Reader->Length -= HeaderSize + Length;
    return TRUE;
}

static
BOOL
BerReadInteger(
    _Inout_ PBER_READER Reader,
    _Out_ PULONG Result)
{
    BER_READER Value;
    ULONG i;

    if (!BerRead(Reader, BER_INTEGER, &Value) || Value.Length == 0 || Value.Length > sizeof(ULONG) + 1)
        return FALSE;
    if (Value.Length > sizeof(ULONG) && Value.Data[0] != 0)
        return FALSE;
    for (*Result = 0, i = 0; i < Value.Length; i++)
        *Result = (*Result << 8) | Value.Data[i];
    return TRUE;
}

static
BOOL
ReadCompressedName(
    _In_ const BER_READER *Message,
    _Inout_ PULONG Offset,
    _Out_writes_(DC_PING_NAME_SIZE) PSTR Name)
{
    ULONG Position = *Offset, Used = 0, Length, Target;
    BOOL Jumped = FALSE;

    for (;;)
    {
        if (Position >= Message->Length)
            return FALSE;
        Length = Message->Data[Position++];
        if (Length == 0)
            break;

        if ((Length & 0xC0) == 0xC0)
        {
            if (Position >= Message->Length)
                return FALSE;
            Target = ((Length & 0x3F) << 8) | Message->Data[Position];
            if (Target >= Position - 1)
                return FALSE;
            if (!Jumped)
                *Offset = Position + 1;
            Jumped = TRUE;
            Position = Target;
            continue;
        }

        if ((Length & 0xC0) != 0 || Length > Message->Length - Position ||
            Length + 2 > DC_PING_NAME_SIZE - Used || memchr(Message->Data + Position, 0, Length))
        {
            return FALSE;
        }
        if (Used != 0)
            Name[Used++] = '.';
        memcpy(Name + Used, Message->Data + Position, Length);
        Used += Length;
        Position += Length;
    }

    Name[Used] = ANSI_NULL;
    if (!Jumped)
        *Offset = Position;
    return TRUE;
}

static
BOOL
ParseLogonResponse(
    _In_ const BER_READER *Message,
    _Out_ PDC_PING_REPLY Reply)
{
    PSTR Names[] =
    {
        Reply->ForestName, Reply->DomainName, Reply->HostName, Reply->FlatDomainName,
        Reply->FlatHostName, Reply->UserName, Reply->DcSiteName, Reply->ClientSiteName
    };
    ULONG Offset = 2 * sizeof(USHORT) + sizeof(ULONG) + sizeof(GUID), i;
    const UCHAR *Data = Message->Data;

    if (Message->Length < Offset || (Data[0] | (Data[1] << 8)) != LOGON_SAM_LOGON_RESPONSE_EX)
        return FALSE;

    Reply->Flags = Data[4] | (Data[5] << 8) | (Data[6] << 16) | ((ULONG)Data[7] << 24);
    memcpy(&Reply->DomainGuid, Data + 8, sizeof(GUID));

    for (i = 0; i < sizeof(Names) / sizeof(Names[0]); i++)
    {
        if (!ReadCompressedName(Message, &Offset, Names[i]))
            return FALSE;
    }
    return TRUE;
}

BOOL
CldapParsePing(
    _In_reads_bytes_(Size) const UCHAR *Buffer,
    _In_ ULONG Size,
    _Out_ PULONG MessageId,
    _Out_ PDC_PING_REPLY Reply)
{
    static const CHAR Attribute[] = "Netlogon";
    BER_READER Packet = { Buffer, Size }, Message, Entry, Name, Attributes, Item, Type, Values, Value;

    memset(Reply, 0, sizeof(*Reply));
    *MessageId = 0;

    if (!BerRead(&Packet, BER_SEQUENCE, &Message) ||
        !BerReadInteger(&Message, MessageId) ||
        !BerRead(&Message, LDAP_SEARCH_ENTRY, &Entry) ||
        !BerRead(&Entry, BER_OCTET_STRING, &Name) ||
        !BerRead(&Entry, BER_SEQUENCE, &Attributes))
    {
        return FALSE;
    }

    while (BerRead(&Attributes, BER_SEQUENCE, &Item))
    {
        if (!BerRead(&Item, BER_OCTET_STRING, &Type) || !BerRead(&Item, BER_SET, &Values))
            return FALSE;
        if (Type.Length != sizeof(Attribute) - 1 || _strnicmp((PCSTR)Type.Data, Attribute, Type.Length))
            continue;
        return BerRead(&Values, BER_OCTET_STRING, &Value) && ParseLogonResponse(&Value, Reply);
    }
    return FALSE;
}
