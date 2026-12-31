/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WS-Discovery: the messages on the wire and the record of one probe, with no OS
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The encoder and the parser of the six shapes the client speaks (SOAP 1.2: Probe, ProbeMatches,
 * Resolve and ResolveMatches over UDP 3702, Get and GetResponse over HTTP 5357) and the record of one
 * probe cycle. Everything is a function of (buffer, length) so that this file compiles
 * natively for the host test; the sockets, the interfaces and the cache are discovery.c.
 * Elements are found by local name: a device picks its own prefixes, and the names used here
 * (RelatesTo, ProbeMatch, XAddrs, FriendlyName, Computer) occur once in each document.
 * Whether the namespaces must be checked too is decided by a capture of a Windows 11 PC
 * (INFO_NEEDED, decisions.md). Every length is explicit; a truncated or oversized document
 * is refused, never read past its end.
 */
#ifndef _SMBC_DISCOVERY_CORE_H_
#define _SMBC_DISCOVERY_CORE_H_

#include <string.h>

#define SMBC_WSD_UUID_SIZE        36                       /* 8-4-4-4-12 */
#define SMBC_WSD_MESSAGE_ID_SIZE  (SMBC_WSD_UUID_SIZE + 10) /* urn:uuid: and the terminator */
#define SMBC_WSD_ENDPOINT_SIZE    128                      /* urn:uuid: and its UUID, or another URI */
#define SMBC_WSD_ENVELOPE_SIZE    1536                     /* the largest envelope this builds */
#define SMBC_WSD_XADDRS_SIZE      512                      /* one XAddr (the first usable one of a list is kept) */
#define SMBC_WSD_NAME_SIZE        256
#define SMBC_WSD_MATCHES_MAX      32                       /* the answers one probe remembers: a device has one for each of its addresses */
#define SMBC_WSD_SENDER_MAX       4                        /* and how many of them one address may announce */
#define SMBC_WSD_HTTP_SIZE        16384                    /* the GetResponse read at most */
#define SMBC_WSD_HOST_SIZE        256                      /* a host name, an XAddr path */
#define SMBC_WSD_PORT             5357                     /* the metadata exchange's port when an XAddr has none */

/* ---- bounded text ------------------------------------------------------------------------------ */

/* the only way text enters a buffer here: 0 on success, -1 when it would not fit */
static inline int
SmbcWsdAppend(char *Dst, size_t Cap, size_t *Used, const char *Text, size_t Length)
{
    if (Length >= Cap - *Used)
        return -1;
    memcpy(Dst + *Used, Text, Length);
    *Used += Length;
    Dst[*Used] = 0;
    return 0;
}

static inline int
SmbcWsdAppendStr(char *Dst, size_t Cap, size_t *Used, const char *Text)
{
    return SmbcWsdAppend(Dst, Cap, Used, Text, strlen(Text));
}

static inline int
SmbcWsdIsSpace(char Ch)
{
    return Ch == ' ' || Ch == '\t' || Ch == '\r' || Ch == '\n';
}

static inline int
SmbcWsdIsDigit(char Ch)
{
    return Ch >= '0' && Ch <= '9';
}

static inline int
SmbcWsdHexDigit(char Ch)
{
    if (Ch >= '0' && Ch <= '9')
        return Ch - '0';
    if (Ch >= 'a' && Ch <= 'f')
        return Ch - 'a' + 10;
    if (Ch >= 'A' && Ch <= 'F')
        return Ch - 'A' + 10;
    return -1;
}

static inline const char *
SmbcWsdFindChar(const char *Buf, size_t Len, char Ch, size_t From)
{
    if (From >= Len)
        return NULL;
    return (const char *)memchr(Buf + From, Ch, Len - From);
}

/* ---- the probe's identifiers -------------------------------------------------------------------- */

/* a UUID as xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx (RFC 4122 text, lower case) */
static inline void
SmbcWsdUuidText(const unsigned char Uuid[16], char Out[SMBC_WSD_UUID_SIZE + 1])
{
    static const char Hex[] = "0123456789abcdef";
    size_t i, Used = 0;

    for (i = 0; i < 16; i++)
    {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            Out[Used++] = '-';
        Out[Used++] = Hex[Uuid[i] >> 4];
        Out[Used++] = Hex[Uuid[i] & 15];
    }
    Out[Used] = 0;
}

/* "urn:uuid:" + the UUID text: the a:MessageID of an envelope, matched by a:RelatesTo */
static inline void
SmbcWsdMessageId(const unsigned char Uuid[16], char Out[SMBC_WSD_MESSAGE_ID_SIZE])
{
    SmbcWsdUuidText(Uuid, Out + 9);
    memcpy(Out, "urn:uuid:", 9);
}

/* the ID of a question at its target Index: a device that hears the question on several networks takes the ones
 * with a known ID for repeats and does not answer them, so its last byte tells the targets apart */
static inline void
SmbcWsdQuestionId(const char *MessageId, unsigned int Index, char Out[SMBC_WSD_MESSAGE_ID_SIZE])
{
    static const char Hex[] = "0123456789abcdef";
    char *Last = Out + SMBC_WSD_MESSAGE_ID_SIZE - 3;
    unsigned int Byte;

    memcpy(Out, MessageId, SMBC_WSD_MESSAGE_ID_SIZE);
    if (Index == 0)
        return;
    Byte = (unsigned int)(SmbcWsdHexDigit(Last[0]) * 16 + SmbcWsdHexDigit(Last[1])) ^ Index;
    Last[0] = Hex[(Byte >> 4) & 15];
    Last[1] = Hex[Byte & 15];
}

/* ---- the envelopes ------------------------------------------------------------------------------ */

static const char SmbcWsdSoapPrefix[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<s:Envelope xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\""
    " xmlns:a=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\""
    " xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\""
    " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">"
    "<s:Header>";
static const char SmbcWsdSoapSuffix[] = "</s:Body></s:Envelope>";

/* the Probe of one cycle: Types wsdp:Device, answered with ProbeMatches on the same socket;
 * returns the bytes written, -1 when it does not fit. Some devices (wsdd) compare the type as a text, prefix included. */
static inline int
SmbcWsdBuildProbe(char *Out, size_t Cap, const char *MessageId)
{
    size_t Used = 0;

    if (SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapPrefix) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe</a:Action>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:MessageID>") ||
        SmbcWsdAppend(Out, Cap, &Used, MessageId, strlen(MessageId)) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</a:MessageID><a:To>urn:schemas-xmlsoap-org:ws:2005:04:discovery</a:To>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</s:Header><s:Body><d:Probe><d:Types>wsdp:Device</d:Types></d:Probe>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapSuffix))
        return -1;
    return (int)Used;
}

/* the question to the one device Endpoint where it is, answered with ResolveMatches */
static inline int
SmbcWsdBuildResolve(char *Out, size_t Cap, const char *MessageId, const char *Endpoint)
{
    size_t Used = 0;

    if (SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapPrefix) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/Resolve</a:Action>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:MessageID>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, MessageId) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</a:MessageID><a:To>urn:schemas-xmlsoap-org:ws:2005:04:discovery</a:To>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</s:Header><s:Body><d:Resolve><a:EndpointReference><a:Address>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, Endpoint) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</a:Address></a:EndpointReference></d:Resolve>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapSuffix))
        return -1;
    return (int)Used;
}

/* the metadata exchange: Get over HTTP, answered with GetResponse. To is the endpoint of the ProbeMatch (urn:uuid:...):
 * Windows answers a Get that names its transport address with DestinationUnreachable. */
static inline int
SmbcWsdBuildGet(char *Out, size_t Cap, const char *MessageId, const char *Endpoint)
{
    size_t Used = 0;

    if (SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapPrefix) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/Get</a:Action>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "<a:MessageID>") ||
        SmbcWsdAppend(Out, Cap, &Used, MessageId, strlen(MessageId)) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</a:MessageID><a:To>") ||
        SmbcWsdAppend(Out, Cap, &Used, Endpoint, strlen(Endpoint)) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</a:To><a:ReplyTo><a:Address>"
                           "http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</a:Address></a:ReplyTo>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, "</s:Header><s:Body>") ||
        SmbcWsdAppendStr(Out, Cap, &Used, SmbcWsdSoapSuffix))
        return -1;
    return (int)Used;
}

/* ---- XML: one element by local name, its text, its attributes ---------------------------------- */

typedef struct _SMBC_XML_TAG {
    size_t LocalStart;   /* the local name inside the tag */
    size_t LocalEnd;
    size_t End;          /* the '>' of the tag */
    int Closing;
    int Empty;           /* "/>" */
} SMBC_XML_TAG, *PSMBC_XML_TAG;

/* the tag at Pos (its '<'); 0 when it is well formed, -1 when truncated or nameless */
static inline int
SmbcXmlScanTag(const char *Buf, size_t Len, size_t Pos, PSMBC_XML_TAG Tag)
{
    size_t P = Pos + 1, NameStart, NameEnd;
    const char *Close;

    Tag->Closing = Tag->Empty = 0;
    if (P >= Len)
        return -1;
    if (Buf[P] == '/')
    {
        Tag->Closing = 1;
        P++;
    }
    /* past the prefix: the local name runs to ':', whitespace, '/' or '>' */
    NameStart = P;
    while (P < Len && Buf[P] != ':' && Buf[P] != '>' && Buf[P] != '/' && !SmbcWsdIsSpace(Buf[P]))
        P++;
    if (P < Len && Buf[P] == ':')
    {
        P++;
        NameStart = P;
        while (P < Len && Buf[P] != '>' && Buf[P] != '/' && !SmbcWsdIsSpace(Buf[P]))
            P++;
    }
    NameEnd = P;
    if (NameEnd == NameStart || P >= Len)
        return -1;
    Close = SmbcWsdFindChar(Buf, Len, '>', P);
    if (Close == NULL)
        return -1;
    Tag->LocalStart = NameStart;
    Tag->LocalEnd = NameEnd;
    Tag->End = (size_t)(Close - Buf);
    if (!Tag->Closing && Tag->End > P && Buf[Tag->End - 1] == '/')
        Tag->Empty = 1;
    return 0;
}

static inline int
SmbcXmlTagIs(const char *Buf, const SMBC_XML_TAG *Tag, const char *Local)
{
    size_t Length = strlen(Local);

    return Tag->LocalEnd - Tag->LocalStart == Length && memcmp(Buf + Tag->LocalStart, Local, Length) == 0;
}

/* the element Local at or after From (the one nested inside an element of the same name
 * skipped): 0 with *TagStart at its '<' and its content at [ContentStart, ContentEnd), both
 * past the tag for "<x/>"; -1 when there is none or the document is truncated */
static inline int
SmbcXmlFind(const char *Buf, size_t Len, const char *Local, size_t From,
            size_t *TagStart, size_t *ContentStart, size_t *ContentEnd)
{
    size_t Pos = From, Depth = 0, Opened = 0;
    SMBC_XML_TAG Opening, Tag;

    memset(&Opening, 0, sizeof(Opening));
    for (;;)
    {
        const char *Lt = SmbcWsdFindChar(Buf, Len, '<', Pos);

        if (Lt == NULL)
            return -1;
        Pos = (size_t)(Lt - Buf) + 1;
        if (Pos >= Len)
            return -1;
        if (Buf[Pos] == '?' || Buf[Pos] == '!')
        {
            /* a declaration or a comment: past its '>' */
            const char *Gt = SmbcWsdFindChar(Buf, Len, '>', Pos);

            if (Gt == NULL)
                return -1;
            Pos = (size_t)(Gt - Buf) + 1;
            continue;
        }
        if (SmbcXmlScanTag(Buf, Len, Pos - 1, &Tag))
            return -1;
        if (!SmbcXmlTagIs(Buf, &Tag, Local))
            continue;
        if (Tag.Closing)
        {
            if (Depth == 0)
                continue;
            if (--Depth == 0)
            {
                *TagStart = Opened;
                *ContentStart = Opening.End + 1;
                *ContentEnd = Pos - 1;
                return 0;
            }
            continue;
        }
        if (Depth == 0)
        {
            if (Tag.Empty)
            {
                *TagStart = (size_t)(Lt - Buf);
                *ContentStart = *ContentEnd = Tag.End + 1;
                return 0;
            }
            Opening = Tag;
            Opened = (size_t)(Lt - Buf);
        }
        Depth++;
        Pos = Tag.End + 1;
    }
}

/* a bounded text buffer: Used counts what the text needs, the buffer holds what fits */
typedef struct _SMBC_XML_OUT {
    char *Out;
    size_t Cap;
    size_t Used;
} SMBC_XML_OUT, *PSMBC_XML_OUT;

static inline void
SmbcXmlOutByte(PSMBC_XML_OUT Out, unsigned char Byte)
{
    if (Out->Used < Out->Cap - 1)
        Out->Out[Out->Used] = (char)Byte;
    Out->Used++;
}

static inline void
SmbcXmlOutUtf8(PSMBC_XML_OUT Out, size_t Code)
{
    unsigned char Utf8[4];
    size_t N, k;

    if (Code > 0x10FFFF || (Code >= 0xD800 && Code <= 0xDFFF))
        Code = 0xFFFD;
    if (Code < 0x80)
    {
        Utf8[0] = (unsigned char)Code;
        N = 1;
    }
    else if (Code < 0x800)
    {
        Utf8[0] = (unsigned char)(0xC0 | (Code >> 6));
        Utf8[1] = (unsigned char)(0x80 | (Code & 0x3F));
        N = 2;
    }
    else if (Code < 0x10000)
    {
        Utf8[0] = (unsigned char)(0xE0 | (Code >> 12));
        Utf8[1] = (unsigned char)(0x80 | ((Code >> 6) & 0x3F));
        Utf8[2] = (unsigned char)(0x80 | (Code & 0x3F));
        N = 3;
    }
    else
    {
        Utf8[0] = (unsigned char)(0xF0 | (Code >> 18));
        Utf8[1] = (unsigned char)(0x80 | ((Code >> 12) & 0x3F));
        Utf8[2] = (unsigned char)(0x80 | ((Code >> 6) & 0x3F));
        Utf8[3] = (unsigned char)(0x80 | (Code & 0x3F));
        N = 4;
    }
    for (k = 0; k < N; k++)
        SmbcXmlOutByte(Out, Utf8[k]);
}

/* the reference at Pos (its '&'), whose ';' is at Pos + Length + 1: the character (or code
 * point), -1 when it is not a reference this reads */
static inline int
SmbcXmlReference(const char *Buf, size_t Pos, size_t Length, size_t *Code)
{
    size_t i, Value = 0;
    int Digit;

    if (Buf[Pos + 1] == '#')
    {
        if (Length < 3)
            return -1;
        if (Buf[Pos + 2] == 'x' || Buf[Pos + 2] == 'X')
        {
            if (Length < 4)
                return -1;
            for (i = 3; i <= Length; i++)
            {
                Digit = SmbcWsdHexDigit(Buf[Pos + i]);
                if (Digit < 0 || Value > 0x10FFFF)
                    return -1;
                Value = Value * 16 + (size_t)Digit;
            }
        }
        else
        {
            for (i = 2; i <= Length; i++)
            {
                if (!SmbcWsdIsDigit(Buf[Pos + i]) || Value > 0x10FFFF)
                    return -1;
                Value = Value * 10 + (size_t)(Buf[Pos + i] - '0');
            }
        }
        *Code = Value;
        return 0;
    }
    if (Length == 3 && memcmp(Buf + Pos + 1, "amp", 3) == 0)
        *Code = '&';
    else if (Length == 2 && memcmp(Buf + Pos + 1, "lt", 2) == 0)
        *Code = '<';
    else if (Length == 2 && memcmp(Buf + Pos + 1, "gt", 2) == 0)
        *Code = '>';
    else if (Length == 4 && memcmp(Buf + Pos + 1, "quot", 4) == 0)
        *Code = '"';
    else if (Length == 4 && memcmp(Buf + Pos + 1, "apos", 4) == 0)
        *Code = '\'';
    else
        return -1;
    return 0;
}

/* the character data of [Start, End): the child elements' tags are dropped, their text is
 * kept, the references are decoded, the result trimmed; returns the length the text needs,
 * the buffer holds min(length, Cap - 1) bytes and is terminated */
static inline size_t
SmbcXmlText(const char *Buf, size_t Start, size_t End, char *Out, size_t Cap)
{
    SMBC_XML_OUT O;
    size_t Pos = Start, Code, Held, i;
    int Inside = 0;   /* inside a child element's tag */
    char Ch;

    if (Cap == 0)
        return 0;
    O.Out = Out;
    O.Cap = Cap;
    O.Used = 0;
    while (Pos < End)
    {
        Ch = Buf[Pos];
        if (Ch == '<')
        {
            Inside = 1;
            Pos++;
            continue;
        }
        if (Ch == '>')
        {
            Inside = 0;
            Pos++;
            continue;
        }
        if (Inside)
        {
            Pos++;
            continue;
        }
        if (Ch == '&')
        {
            const char *Semi = SmbcWsdFindChar(Buf, End, ';', Pos + 1);

            if (Semi != NULL && SmbcXmlReference(Buf, Pos, (size_t)(Semi - Buf) - Pos - 1, &Code) == 0)
            {
                SmbcXmlOutUtf8(&O, Code);
                Pos = (size_t)(Semi - Buf) + 1;
                continue;
            }
        }
        SmbcXmlOutByte(&O, (unsigned char)Ch);
        Pos++;
    }
    Held = O.Used < Cap - 1 ? O.Used : Cap - 1;
    Out[Held] = 0;
    /* trim what the buffer holds */
    while (Held > 0 && SmbcWsdIsSpace(Out[Held - 1]))
        Out[--Held] = 0;
    for (i = 0; i < Held && SmbcWsdIsSpace(Out[i]); i++)
        ;
    if (i)
    {
        memmove(Out, Out + i, Held - i + 1);
        Held -= i;
    }
    return Held;
}

/* the attribute Name of the tag [TagStart, TagEnd) (its '<' and its '>'); the length the
 * value needs (the buffer holds what fits), -1 when the tag has no such attribute */
static inline int
SmbcXmlAttribute(const char *Buf, size_t TagStart, size_t TagEnd, const char *Name, char *Out, size_t Cap)
{
    size_t Length = strlen(Name), Pos = TagStart + 1, ValueStart, ValueEnd;
    SMBC_XML_OUT O;
    char Quote;

    if (Cap == 0)
        return -1;
    while (Pos + Length + 2 < TagEnd)
    {
        if (SmbcWsdIsSpace(Buf[Pos]) && memcmp(Buf + Pos + 1, Name, Length) == 0 &&
            Buf[Pos + Length + 1] == '=')
        {
            ValueStart = Pos + Length + 2;
            Quote = Buf[ValueStart];
            if (Quote != '"' && Quote != '\'')
                return -1;
            ValueStart++;
            for (ValueEnd = ValueStart; ValueEnd < TagEnd && Buf[ValueEnd] != Quote; ValueEnd++)
                ;
            if (ValueEnd >= TagEnd)
                return -1;
            O.Out = Out;
            O.Cap = Cap;
            O.Used = 0;
            for (Pos = ValueStart; Pos < ValueEnd;)
            {
                if (Buf[Pos] == '&')
                {
                    const char *Semi = SmbcWsdFindChar(Buf, ValueEnd, ';', Pos + 1);
                    size_t Code;

                    if (Semi != NULL && SmbcXmlReference(Buf, Pos, (size_t)(Semi - Buf) - Pos - 1, &Code) == 0)
                    {
                        SmbcXmlOutUtf8(&O, Code);
                        Pos = (size_t)(Semi - Buf) + 1;
                        continue;
                    }
                }
                SmbcXmlOutByte(&O, (unsigned char)Buf[Pos]);
                Pos++;
            }
            Out[O.Used < Cap - 1 ? O.Used : Cap - 1] = 0;
            return (int)O.Used;
        }
        Pos++;
    }
    return -1;
}

/* ---- one probe cycle ---------------------------------------------------------------------------- */

/* a device as a ProbeMatch announced it */
#define SMBC_WSD_SENDER_SIZE 72

typedef struct _SMBC_WSD_MATCH {
    char Endpoint[SMBC_WSD_ENDPOINT_SIZE];               /* urn:uuid:... */
    char XAddrs[SMBC_WSD_XADDRS_SIZE];                   /* the first usable XAddr of its list, empty when not known yet */
    unsigned long MetadataVersion;
    char Sender[SMBC_WSD_SENDER_SIZE];                   /* the address the answer came from */
    char ResolveId[SMBC_WSD_MESSAGE_ID_SIZE];            /* the MessageID of the Resolve for it, empty when none went out */
    int Asked;                                           /* its Get was handed out */
    int Named;                                           /* and brought the names of the device */
    int Later;                                           /* it took too long once: the others go first */
} SMBC_WSD_MATCH, *PSMBC_WSD_MATCH;

/* the device as its GetResponse describes it */
typedef struct _SMBC_WSD_DEVICE {
    char FriendlyName[SMBC_WSD_NAME_SIZE];               /* wsdp:ThisDevice/wsdp:FriendlyName */
    char Computer[SMBC_WSD_NAME_SIZE];                   /* pub:Computer: the name a UNC names it by */
    char Domain[SMBC_WSD_NAME_SIZE];                     /* pub:Computer: its workgroup or domain */
    char Address[SMBC_WSD_HOST_SIZE + 8];                /* the host:port the names came from */
} SMBC_WSD_DEVICE, *PSMBC_WSD_DEVICE;

typedef enum _SMBC_WSD_STATE {
    SMBC_WSD_IDLE = 0,     /* no cycle */
    SMBC_WSD_PROBING,      /* the Probe is out, ProbeMatches are collected */
    SMBC_WSD_RESOLVING,    /* the Get of each match, over HTTP */
    SMBC_WSD_DONE          /* the cycle ended (devices found or not) */
} SMBC_WSD_STATE;

typedef struct _SMBC_WSD_PROBE {
    int State;
    char MessageId[SMBC_WSD_MESSAGE_ID_SIZE];
    unsigned int Questions;                              /* the targets, each with an ID of its own (SmbcWsdQuestionId) */
    SMBC_WSD_MATCH Matches[SMBC_WSD_MATCHES_MAX];
    size_t Count;
    int Full;                                            /* an answer found no place any more */
} SMBC_WSD_PROBE, *PSMBC_WSD_PROBE;

static inline void
SmbcWsdProbeStart(SMBC_WSD_PROBE *Probe, const char *MessageId)
{
    memset(Probe, 0, sizeof(*Probe));
    memcpy(Probe->MessageId, MessageId, sizeof(Probe->MessageId) - 1);
    Probe->Questions = 1;
    Probe->State = SMBC_WSD_PROBING;
}

/* the collection window closed: the matches found are resolved, or the cycle is over */
static inline void
SmbcWsdProbeEnd(SMBC_WSD_PROBE *Probe)
{
    Probe->State = Probe->Count != 0 ? SMBC_WSD_RESOLVING : SMBC_WSD_DONE;
}

/* whether the names of the device of Match were read, at any of its addresses */
static inline int
SmbcWsdProbeNamed(const SMBC_WSD_PROBE *Probe, const SMBC_WSD_MATCH *Match)
{
    size_t i;

    for (i = 0; i < Probe->Count; i++)
        if (Probe->Matches[i].Named && strcmp(Probe->Matches[i].Endpoint, Match->Endpoint) == 0)
            return 1;
    return 0;
}

/* the devices that answered and whose names were read at none of their addresses */
static inline unsigned int
SmbcWsdProbeNameless(const SMBC_WSD_PROBE *Probe)
{
    unsigned int Nameless = 0;
    size_t i, First;

    for (i = 0; i < Probe->Count; i++)
    {
        for (First = 0; strcmp(Probe->Matches[First].Endpoint, Probe->Matches[i].Endpoint) != 0; First++)
            ;
        Nameless += First == i && !SmbcWsdProbeNamed(Probe, &Probe->Matches[i]);
    }
    return Nameless;
}

/* whether the device of Match said another address too, which was not asked yet */
static inline int
SmbcWsdProbeElsewhere(const SMBC_WSD_PROBE *Probe, const SMBC_WSD_MATCH *Match)
{
    size_t i;

    for (i = 0; i < Probe->Count; i++)
        if (!Probe->Matches[i].Asked && !Probe->Matches[i].Later && Probe->Matches[i].XAddrs[0] &&
            strcmp(Probe->Matches[i].Endpoint, Match->Endpoint) == 0)
            return 1;
    return 0;
}

/* the next match to send the Get for; 1 with *Match, 0 when no address is left to ask */
static inline int
SmbcWsdProbeNext(SMBC_WSD_PROBE *Probe, SMBC_WSD_MATCH **Match)
{
    size_t i;
    int Later, Last = Probe->State == SMBC_WSD_RESOLVING ? 1 : 0;

    if (Probe->State != SMBC_WSD_PROBING && Probe->State != SMBC_WSD_RESOLVING)
        return 0;
    /* those that took too long get their second turn when no other answer can come */
    for (Later = 0; Later <= Last; Later++)
    {
        for (i = 0; i < Probe->Count; i++)
        {
            if (Probe->Matches[i].Asked || Probe->Matches[i].Later != Later || !Probe->Matches[i].XAddrs[0] ||
                SmbcWsdProbeNamed(Probe, &Probe->Matches[i]))
                continue;
            Probe->Matches[i].Asked = 1;
            *Match = &Probe->Matches[i];
            return 1;
        }
    }
    if (Probe->State == SMBC_WSD_RESOLVING)
        Probe->State = SMBC_WSD_DONE;
    return 0;
}

/* a match whose answer did not say where it is, to send a Resolve for; NULL when there is none */
static inline PSMBC_WSD_MATCH
SmbcWsdProbeUnresolved(PSMBC_WSD_PROBE Probe)
{
    size_t i;

    for (i = 0; i < Probe->Count; i++)
        if (!Probe->Matches[i].XAddrs[0] && !Probe->Matches[i].ResolveId[0])
            return &Probe->Matches[i];
    return NULL;
}

static inline int
SmbcWsdSplitXAddr(const char *XAddr, char *Host, size_t HostCap, unsigned short *Port, char *Path, size_t PathCap);

/* the first transport address of a list that this client can ask, into Out; 0 when there is none */
static inline int
SmbcWsdUsableXAddr(char *List, char *Out)
{
    char Host[SMBC_WSD_HOST_SIZE], Path[SMBC_WSD_HOST_SIZE];
    unsigned short Port;
    size_t Length;

    for (;;)
    {
        while (SmbcWsdIsSpace(*List))
            List++;
        if (*List == 0)
            return 0;
        for (Length = 0; List[Length] && !SmbcWsdIsSpace(List[Length]); Length++)
            ;
        if (List[Length])
            List[Length++] = 0;
        if (SmbcWsdSplitXAddr(List, Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0)
        {
            memcpy(Out, List, strlen(List) + 1);
            return 1;
        }
        List += Length;
    }
}

/* the Action of an envelope, its last path segment ("Probe", "ProbeMatches", "Get",
 * "GetResponse"), terminated in Out; -1 when there is none or the document is truncated */
static inline int
SmbcWsdAction(const char *Buf, size_t Len, char *Out, size_t Cap)
{
    size_t Tag, Start, End, i, Last = 0;

    if (SmbcXmlFind(Buf, Len, "Action", 0, &Tag, &Start, &End))
        return -1;
    i = SmbcXmlText(Buf, Start, End, Out, Cap);
    for (Start = 0; Start < i; Start++)
        if (Out[Start] == '/')
            Last = Start + 1;
    if (Last)
    {
        memmove(Out, Out + Last, i - Last + 1);
        i -= Last;
    }
    return (int)i;
}

/* the RelatesTo of an envelope compared with a MessageID: 1 when it is the answer to it,
 * 0 when it is another message's answer, -1 when the document is truncated */
static inline int
SmbcWsdRelatesTo(const char *Buf, size_t Len, const char *MessageId)
{
    size_t Tag, Start, End;
    char RelatesTo[SMBC_WSD_MESSAGE_ID_SIZE + 8];

    /* a datagram is whole or it is nothing: the Envelope must close inside the buffer */
    if (SmbcXmlFind(Buf, Len, "Envelope", 0, &Tag, &Start, &End))
        return -1;
    if (SmbcXmlFind(Buf, End, "Header", 0, &Tag, &Start, &End))
        return -1;
    if (SmbcXmlFind(Buf, End, "RelatesTo", Start, &Tag, &Start, &End))
        return -1;
    if (SmbcXmlText(Buf, Start, End, RelatesTo, sizeof(RelatesTo)) != strlen(MessageId))
        return 0;
    return memcmp(RelatesTo, MessageId, strlen(MessageId)) == 0 ? 1 : 0;
}

/* the same for the ID of each of the Questions */
static inline int
SmbcWsdRelatesToAny(const char *Buf, size_t Len, const char *MessageId, unsigned int Questions)
{
    char Own[SMBC_WSD_MESSAGE_ID_SIZE];
    unsigned int i;
    int Related = 0;

    for (i = 0; i < Questions && Related == 0; i++)
    {
        SmbcWsdQuestionId(MessageId, i, Own);
        Related = SmbcWsdRelatesTo(Buf, Len, Own);
    }
    return Related;
}

/* the ProbeMatch or ResolveMatch at [Start, End): its endpoint, and where it is when it says that; -1 when malformed */
static inline int
SmbcWsdParseMatch(const char *Packet, size_t Start, size_t End, const char *Sender, PSMBC_WSD_MATCH Match)
{
    char Text[SMBC_WSD_XADDRS_SIZE], Number[12];
    size_t Tag, S, E, i;

    memset(Match, 0, sizeof(*Match));
    if (strlen(Sender) >= sizeof(Match->Sender))
        return -1;
    memcpy(Match->Sender, Sender, strlen(Sender) + 1);
    if (SmbcXmlFind(Packet, End, "Address", Start, &Tag, &S, &E))
        return -1;
    i = SmbcXmlText(Packet, S, E, Match->Endpoint, sizeof(Match->Endpoint));
    /* it goes into the questions to the device as it is */
    if (i == 0 || i >= sizeof(Match->Endpoint) - 1 || Match->Endpoint[strcspn(Match->Endpoint, "<>&\"' \t\r\n")] != 0)
        return -1;
    if (SmbcXmlFind(Packet, End, "XAddrs", Start, &Tag, &S, &E) == 0)
    {
        i = SmbcXmlText(Packet, S, E, Text, sizeof(Text));
        /* the last address of a list that did not fit is not whole */
        if (i == sizeof(Text) - 1)
            while (i != 0 && !SmbcWsdIsSpace(Text[i - 1]))
                Text[--i] = 0;
        SmbcWsdUsableXAddr(Text, Match->XAddrs);
    }
    if (SmbcXmlFind(Packet, End, "MetadataVersion", Start, &Tag, &S, &E) == 0)
    {
        SmbcXmlText(Packet, S, E, Number, sizeof(Number));
        for (i = 0; i < sizeof(Number) && SmbcWsdIsDigit(Number[i]); i++)
            Match->MetadataVersion = Match->MetadataVersion * 10 + (unsigned long)(Number[i] - '0');
    }
    return 0;
}

/* one datagram of the Probe's answers: the ProbeMatches whose RelatesTo is the probe's
 * MessageID join the matches (once per endpoint and address), and one that says where a known match is
 * completes it; 1 when one joined or was completed, 0 when none was, -1 when the document is
 * malformed */
static inline int
SmbcWsdProbeFeed(SMBC_WSD_PROBE *Probe, const char *Sender, const char *Packet, size_t Len)
{
    size_t Tag, Start, End, MatchesEnd, Pos, Same, i;
    SMBC_WSD_MATCH Match;
    int Added = 0, Related;

    if (Probe->State != SMBC_WSD_PROBING)
        return -1;
    Related = SmbcWsdRelatesToAny(Packet, Len, Probe->MessageId, Probe->Questions);
    if (Related < 0)
        return -1;
    if (Related == 0)
        return 0;   /* another probe's answer, or a stranger */
    if (SmbcXmlFind(Packet, Len, "ProbeMatches", 0, &Tag, &Start, &MatchesEnd))
        return -1;
    Pos = Start;
    while (SmbcXmlFind(Packet, MatchesEnd, "ProbeMatch", Pos, &Tag, &Start, &End) == 0)
    {
        Pos = End + 1;
        if (SmbcWsdParseMatch(Packet, Start, End, Sender, &Match))
            return -1;
        for (i = Same = 0; i < Probe->Count; i++)
        {
            if (strcmp(Probe->Matches[i].Sender, Sender) != 0)
                continue;
            if (strcmp(Probe->Matches[i].Endpoint, Match.Endpoint) == 0)
                break;
            Same++;
        }
        if (i == SMBC_WSD_MATCHES_MAX)
            Probe->Full = 1;
        if (i == SMBC_WSD_MATCHES_MAX || (i == Probe->Count && Same == SMBC_WSD_SENDER_MAX) ||
            (i < Probe->Count && (Probe->Matches[i].XAddrs[0] || !Match.XAddrs[0])))
            continue;
        Probe->Matches[i] = Match;
        if (i == Probe->Count)
            Probe->Count++;
        Added = 1;
    }
    return Added;
}

/* one datagram of a Resolve's answers: the match that the Resolve was for gets its address, when the device itself says
 * it; 1 when it did, 0 when this is no such answer, -1 when the document is malformed */
static inline int
SmbcWsdResolveFeed(PSMBC_WSD_PROBE Probe, const char *Sender, const char *Packet, size_t Len)
{
    size_t Tag, Start, End, MatchesEnd, i;
    PSMBC_WSD_MATCH Known;
    SMBC_WSD_MATCH Match;
    int Related;

    if (Probe->State != SMBC_WSD_PROBING)
        return -1;
    for (i = 0; i < Probe->Count; i++)
    {
        Known = &Probe->Matches[i];
        if (!Known->ResolveId[0] || Known->XAddrs[0])
            continue;
        Related = SmbcWsdRelatesToAny(Packet, Len, Known->ResolveId, Probe->Questions);
        if (Related < 0)
            return -1;
        if (Related == 0)
            continue;
        if (SmbcXmlFind(Packet, Len, "ResolveMatches", 0, &Tag, &Start, &MatchesEnd))
            return -1;
        if (SmbcXmlFind(Packet, MatchesEnd, "ResolveMatch", Start, &Tag, &Start, &End))
            return 0;
        if (SmbcWsdParseMatch(Packet, Start, End, Sender, &Match))
            return -1;
        if (!Match.XAddrs[0] || strcmp(Match.Endpoint, Known->Endpoint) != 0 || strcmp(Match.Sender, Known->Sender) != 0)
            return 0;
        *Known = Match;
        return 1;
    }
    return 0;
}

/* "PC/Workgroup:HOME" or "PC\Domain:EXAMPLE", as Windows and the Samba companions publish it, into its two names */
static inline void
SmbcWsdSplitComputer(PSMBC_WSD_DEVICE Device)
{
    size_t Name = strcspn(Device->Computer, "/\\"), Length;
    const char *Rest = Device->Computer + Name;

    if (*Rest == 0)
        return;
    Rest = strchr(Rest, ':');
    if (Rest != NULL && !Device->Domain[0])
    {
        Length = strlen(++Rest);
        memcpy(Device->Domain, Rest, Length + 1);
    }
    Device->Computer[Name] = 0;
}

/* the GetResponse for our MessageID: the device's names; 0 when read, 1 when it is another
 * message's answer, -1 when the document is malformed */
static inline int
SmbcWsdParseGetResponse(const char *Reply, size_t Len, const char *MessageId, PSMBC_WSD_DEVICE Device)
{
    size_t Tag, Computer, Start, End, S, E, Child;
    char Text[SMBC_WSD_NAME_SIZE];
    int Related;

    memset(Device, 0, sizeof(*Device));
    Related = SmbcWsdRelatesTo(Reply, Len, MessageId);
    if (Related != 1)
        return Related == 0 ? 1 : -1;
    /* ThisDevice/FriendlyName: the name the device shows (the first of its languages) */
    if (SmbcXmlFind(Reply, Len, "ThisDevice", 0, &Tag, &Start, &End) == 0 &&
        SmbcXmlFind(Reply, End, "FriendlyName", Start, &Tag, &S, &E) == 0)
        SmbcXmlText(Reply, S, E, Device->FriendlyName, sizeof(Device->FriendlyName));
    /* pub:Computer (wsc:Computer on the newer systems): a child element named Name is the
     * computer, a child or an attribute named Domain (NameDomain) its workgroup; a Computer
     * of bare text is the computer itself */
    if (SmbcXmlFind(Reply, Len, "Computer", 0, &Computer, &Start, &End) == 0)
    {
        Child = Start;
        while (!Device->Computer[0] && SmbcXmlFind(Reply, End, "Name", Child, &Tag, &S, &E) == 0)
        {
            SmbcXmlText(Reply, S, E, Device->Computer, sizeof(Device->Computer));
            if (!Device->Domain[0])
                SmbcXmlAttribute(Reply, Tag, S - 1, "Domain", Device->Domain, sizeof(Device->Domain));
            Child = E + 1;
        }
        if (!Device->Computer[0])
            SmbcXmlText(Reply, Start, End, Device->Computer, sizeof(Device->Computer));
        if (!Device->Domain[0])
        {
            Child = Start;
            if (SmbcXmlFind(Reply, End, "Domain", Child, &Tag, &S, &E) == 0)
                SmbcXmlText(Reply, S, E, Device->Domain, sizeof(Device->Domain));
            else if (SmbcXmlAttribute(Reply, Computer, Start - 1, "Domain", Text, sizeof(Text)) > 0)
                memcpy(Device->Domain, Text, strlen(Text) + 1);
            else if (SmbcXmlAttribute(Reply, Computer, Start - 1, "NameDomain", Text, sizeof(Text)) > 0)
                memcpy(Device->Domain, Text, strlen(Text) + 1);
        }
        SmbcWsdSplitComputer(Device);
    }
    return 0;
}

/* "http://host[:port]/path" into its parts for the exchange (the port defaults to the
 * metadata exchange's); 0 on success, -1 when it is not an http transport address or a part
 * does not fit */
static inline int
SmbcWsdSplitXAddr(const char *XAddr, char *Host, size_t HostCap, unsigned short *Port, char *Path, size_t PathCap)
{
    size_t Len = strlen(XAddr), Pos, HostStart = 7, HostEnd, PortStart = 0, PortEnd = 0, i;
    unsigned long Value = 0;

    if (Len < 7 || strncmp(XAddr, "http://", 7) != 0)
        return -1;
    Pos = 7;
    if (XAddr[Pos] == '[')
    {
        /* an IPv6 literal: the brackets stay out of the host */
        Pos++;
        HostStart = Pos;
        while (Pos < Len && XAddr[Pos] != ']')
            Pos++;
        if (Pos >= Len)
            return -1;
        HostEnd = Pos++;
    }
    else
    {
        while (Pos < Len && XAddr[Pos] != ':' && XAddr[Pos] != '/' && XAddr[Pos] != '?')
            Pos++;
        HostEnd = Pos;
    }
    if (Pos < Len && XAddr[Pos] == ':')
    {
        PortStart = ++Pos;
        while (Pos < Len && SmbcWsdIsDigit(XAddr[Pos]))
            Pos++;
        PortEnd = Pos;
    }
    if (HostEnd == HostStart || HostEnd - HostStart >= HostCap)
        return -1;
    memcpy(Host, XAddr + HostStart, HostEnd - HostStart);
    Host[HostEnd - HostStart] = 0;
    *Port = SMBC_WSD_PORT;
    if (PortEnd != PortStart)
    {
        if (PortEnd - PortStart > 5)
            return -1;
        for (i = PortStart; i < PortEnd; i++)
            Value = Value * 10 + (unsigned long)(XAddr[i] - '0');
        if (Value == 0 || Value > 65535)
            return -1;
        *Port = (unsigned short)Value;
    }
    if (Pos >= Len || XAddr[Pos] == '?')
    {
        if (PathCap < 2)
            return -1;
        Path[0] = '/';
        Path[1] = 0;
        return 0;
    }
    if (XAddr[Pos] != '/' || Len - Pos >= PathCap)
        return -1;
    memcpy(Path, XAddr + Pos, Len - Pos + 1);
    return 0;
}

/* ---- HTTP --------------------------------------------------------------------------------------- */

/* the POST of an envelope; returns the bytes written, -1 when it does not fit */
static inline int
SmbcWsdBuildHttpPost(char *Out, size_t Cap, const char *HostAndPort, const char *Path, const char *Envelope)
{
    size_t Used = 0, BodyLength = strlen(Envelope), n = 0;
    char Digits[12];

    if (SmbcWsdAppendStr(Out, Cap, &Used, "POST ") ||
        SmbcWsdAppend(Out, Cap, &Used, Path, strlen(Path)) ||
        SmbcWsdAppendStr(Out, Cap, &Used, " HTTP/1.1\r\nHost: ") ||
        SmbcWsdAppend(Out, Cap, &Used, HostAndPort, strlen(HostAndPort)) ||
        SmbcWsdAppendStr(Out, Cap, &Used, "\r\nContent-Type: application/soap+xml; charset=utf-8"
                           "\r\nContent-Length: "))
        return -1;
    do
    {
        Digits[n++] = (char)('0' + BodyLength % 10);
        BodyLength /= 10;
    } while (BodyLength);
    while (n)
        if (SmbcWsdAppend(Out, Cap, &Used, &Digits[--n], 1))
            return -1;
    if (SmbcWsdAppendStr(Out, Cap, &Used, "\r\n\r\n") ||
        SmbcWsdAppend(Out, Cap, &Used, Envelope, strlen(Envelope)))
        return -1;
    return (int)Used;
}

static inline int
SmbcWsdHeaderIs(const char *Line, size_t Length, const char *Name)
{
    size_t i;

    if (Length != strlen(Name))
        return 0;
    for (i = 0; i < Length; i++)
    {
        char A = Line[i], B = Name[i];

        if (A >= 'A' && A <= 'Z')
            A += 'a' - 'A';
        if (B >= 'A' && B <= 'Z')
            B += 'a' - 'A';
        if (A != B)
            return 0;
    }
    return 1;
}

/* the reply as received so far: the status code (100 to 999) with the body at [BodyStart,
 * BodyStart + BodyLength); 0 while the reply is incomplete (*Needed the bytes it takes, 0
 * when the body runs until the server closes, *BodyLength what came so far, and Closed says that
 * no more comes); -1 when the reply is malformed, chunked, or larger than SMBC_WSD_HTTP_SIZE */
static inline int
SmbcWsdParseHttpReply(const char *Buf, size_t Len, int Closed, size_t *BodyStart, size_t *BodyLength, size_t *Needed)
{
    size_t LineStart, LineEnd, NameEnd, ContentStart, i;
    const char *Nl;
    unsigned long ContentLength = 0;
    int HaveLength = 0, Status;

    *BodyStart = *BodyLength = *Needed = 0;
    /* the status line: "HTTP/1.x NNN " */
    Nl = SmbcWsdFindChar(Buf, Len, '\n', 0);
    if (Nl == NULL)
        return Len >= SMBC_WSD_HTTP_SIZE ? -1 : 0;
    LineEnd = (size_t)(Nl - Buf);
    if (LineEnd < 12 || memcmp(Buf, "HTTP/", 5) != 0 || !SmbcWsdIsDigit(Buf[5]) || Buf[6] != '.' ||
        !SmbcWsdIsDigit(Buf[7]) || Buf[8] != ' ' || !SmbcWsdIsDigit(Buf[9]) || !SmbcWsdIsDigit(Buf[10]) ||
        !SmbcWsdIsDigit(Buf[11]) || Buf[12] != ' ')
        return -1;
    Status = (Buf[9] - '0') * 100 + (Buf[10] - '0') * 10 + (Buf[11] - '0');
    /* the headers end at the first empty line */
    LineStart = LineEnd + 1;
    for (;;)
    {
        Nl = SmbcWsdFindChar(Buf, Len, '\n', LineStart);
        if (Nl == NULL)
            return Len >= SMBC_WSD_HTTP_SIZE ? -1 : 0;
        LineEnd = (size_t)(Nl - Buf);
        if (LineEnd == LineStart || (LineEnd == LineStart + 1 && Buf[LineStart] == '\r'))
        {
            LineStart = LineEnd + 1;
            break;
        }
        for (NameEnd = LineStart; NameEnd < LineEnd && Buf[NameEnd] != ':'; NameEnd++)
            ;
        if (SmbcWsdHeaderIs(Buf + LineStart, NameEnd - LineStart, "Content-Length"))
        {
            for (i = NameEnd + 1; i < LineEnd && SmbcWsdIsSpace(Buf[i]); i++)
                ;
            ContentStart = i;
            for (; i < LineEnd && SmbcWsdIsDigit(Buf[i]); i++)
                ContentLength = ContentLength * 10 + (unsigned long)(Buf[i] - '0');
            if (i == ContentStart || i - ContentStart > 10 || (i != LineEnd && Buf[i] != '\r'))
                return -1;
            HaveLength = 1;
        }
        else if (SmbcWsdHeaderIs(Buf + LineStart, NameEnd - LineStart, "Transfer-Encoding"))
            return -1;   /* chunked or unknown: a GetResponse comes with a Content-Length */
        LineStart = LineEnd + 1;
    }
    *BodyStart = LineStart;
    if (LineStart > Len)
        return 0;
    if (!HaveLength)
    {
        *BodyLength = Len - LineStart;
        return Closed ? Status : 0;
    }
    if (ContentLength > SMBC_WSD_HTTP_SIZE)
        return -1;
    *BodyLength = (size_t)ContentLength;
    *Needed = LineStart + (size_t)ContentLength;
    if (Len < *Needed)
        return 0;
    return Status;
}

#endif /* _SMBC_DISCOVERY_CORE_H_ */
