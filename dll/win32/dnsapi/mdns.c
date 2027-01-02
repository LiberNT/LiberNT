/*
 * PROJECT:     LiberNT DNS API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Multicast DNS messages that advertise one DNS-SD service, RFC 6762 and RFC 6763
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <string.h>
#include "mdns.h"

#define TYPE_A      1
#define TYPE_PTR    12
#define TYPE_TXT    16
#define TYPE_AAAA   28
#define TYPE_SRV    33
#define TYPE_ANY    255

#define CLASS_IN    1
#define CLASS_ANY   255
#define CLASS_FLUSH 0x8000

#define TTL_HOST    120
#define TTL_OTHER   4500
#define TTL_LEGACY  10

#define MAX_NAME    255

enum
{
    RecordServices,
    RecordPtr,
    RecordSrv,
    RecordTxt,
    RecordA,
    RecordAaaa,
    RecordCount
};

#define BIT(Record) (1u << (Record))

typedef struct _NAME
{
    unsigned char Data[MAX_NAME];
    int Length;
} NAME;

typedef struct _NAMES
{
    NAME Services;
    NAME Type;
    NAME Instance;
    NAME Host;
} NAMES;

typedef struct _WRITER
{
    unsigned char *Data;
    int Size;
    int Length;
    int Failed;
} WRITER;

static int
AddLabel(NAME *Name, const char *Label, int Length)
{
    if (Length < 1 || Length > 63 || Name->Length + Length + 2 > MAX_NAME)
        return 0;

    Name->Data[Name->Length++] = (unsigned char)Length;
    memcpy(Name->Data + Name->Length, Label, Length);
    Name->Length += Length;
    Name->Data[Name->Length] = 0;
    return 1;
}

static int
AddLabels(NAME *Name, const char *Text)
{
    const char *Dot;

    while (*Text)
    {
        Dot = strchr(Text, '.');
        if (!AddLabel(Name, Text, Dot ? (int)(Dot - Text) : (int)strlen(Text)))
            return 0;
        Text = Dot ? Dot + 1 : Text + strlen(Text);
    }
    return 1;
}

static int
IsProtocol(const char *Text, const char *Protocol)
{
    for (; *Protocol; Text++, Protocol++)
    {
        if ((*Text >= 'A' && *Text <= 'Z' ? *Text + 'a' - 'A' : *Text) != *Protocol)
            return 0;
    }
    return 1;
}

/* The instance label may contain dots, so the name is split at the service label */
static int
BuildNames(const MDNS_SERVICE *Service, NAMES *Names)
{
    const char *Instance = Service->InstanceName, *Protocol = NULL, *Type, *Next;

    memset(Names, 0, sizeof(*Names));
    for (Next = Instance; *Next; Next++)
    {
        if (IsProtocol(Next, "._tcp") || IsProtocol(Next, "._udp"))
            Protocol = Next;
    }
    if (!Protocol)
        return 0;

    for (Type = Protocol - 1; Type > Instance && *Type != '.'; Type--)
        ;
    if (Type <= Instance || Type[1] != '_')
        return 0;

    if (!AddLabel(&Names->Instance, Instance, (int)(Type - Instance)) ||
        !AddLabels(&Names->Instance, Type + 1) ||
        !AddLabels(&Names->Type, Type + 1) ||
        !AddLabels(&Names->Services, "_services._dns-sd._udp.local") ||
        !AddLabels(&Names->Host, Service->HostName))
    {
        return 0;
    }
    return Names->Host.Length != 0;
}

static void
Write(WRITER *Writer, const void *Data, int Length)
{
    if (Writer->Failed || Length > Writer->Size - Writer->Length)
    {
        Writer->Failed = 1;
        return;
    }
    memcpy(Writer->Data + Writer->Length, Data, Length);
    Writer->Length += Length;
}

static void
Write16(WRITER *Writer, unsigned int Value)
{
    unsigned char Data[2] = { (unsigned char)(Value >> 8), (unsigned char)Value };

    Write(Writer, Data, sizeof(Data));
}

static void
Write32(WRITER *Writer, unsigned int Value)
{
    Write16(Writer, Value >> 16);
    Write16(Writer, Value & 0xffff);
}

static void
WriteName(WRITER *Writer, const NAME *Name)
{
    Write(Writer, Name->Data, Name->Length + 1);
}

static void
WriteText(WRITER *Writer, const MDNS_SERVICE *Service)
{
    unsigned char Length;
    size_t Key, Value;
    unsigned int i;

    if (!Service->PropertyCount)
    {
        Write(Writer, "", 1);
        return;
    }

    for (i = 0; i < Service->PropertyCount; i++)
    {
        Key = strlen(Service->Keys[i]);
        Value = Service->Values[i] ? strlen(Service->Values[i]) + 1 : 0;
        if (Key + Value > 255)
        {
            Writer->Failed = 1;
            return;
        }
        Length = (unsigned char)(Key + Value);
        Write(Writer, &Length, 1);
        Write(Writer, Service->Keys[i], (int)Key);
        if (Value)
        {
            Write(Writer, "=", 1);
            Write(Writer, Service->Values[i], (int)Value - 1);
        }
    }
}

static void
WriteRecord(WRITER *Writer, const MDNS_SERVICE *Service, const NAMES *Names, int Record,
            unsigned int Class, unsigned int TtlLimit)
{
    static const unsigned short Types[RecordCount] =
        { TYPE_PTR, TYPE_PTR, TYPE_SRV, TYPE_TXT, TYPE_A, TYPE_AAAA };
    const NAME *Owner;
    unsigned int Ttl;
    int SizeOffset, Size;

    switch (Record)
    {
        case RecordServices: Owner = &Names->Services; break;
        case RecordPtr: Owner = &Names->Type; break;
        case RecordSrv:
        case RecordTxt: Owner = &Names->Instance; break;
        default: Owner = &Names->Host; break;
    }

    if (Record == RecordServices || Record == RecordPtr)
        Class &= ~CLASS_FLUSH;
    Ttl = (Record == RecordSrv || Record == RecordA || Record == RecordAaaa) ? TTL_HOST : TTL_OTHER;
    if (Ttl > TtlLimit)
        Ttl = TtlLimit;

    WriteName(Writer, Owner);
    Write16(Writer, Types[Record]);
    Write16(Writer, Class);
    Write32(Writer, Ttl);
    SizeOffset = Writer->Length;
    Write16(Writer, 0);

    switch (Record)
    {
        case RecordServices:
            WriteName(Writer, &Names->Type);
            break;
        case RecordPtr:
            WriteName(Writer, &Names->Instance);
            break;
        case RecordSrv:
            Write16(Writer, Service->Priority);
            Write16(Writer, Service->Weight);
            Write16(Writer, Service->Port);
            WriteName(Writer, &Names->Host);
            break;
        case RecordTxt:
            WriteText(Writer, Service);
            break;
        case RecordA:
            Write(Writer, Service->Ip4, 4);
            break;
        case RecordAaaa:
            Write(Writer, Service->Ip6, 16);
            break;
    }

    if (!Writer->Failed)
    {
        Size = Writer->Length - SizeOffset - 2;
        Writer->Data[SizeOffset] = (unsigned char)(Size >> 8);
        Writer->Data[SizeOffset + 1] = (unsigned char)Size;
    }
}

static unsigned int
PresentRecords(const MDNS_SERVICE *Service)
{
    unsigned int Records = BIT(RecordServices) | BIT(RecordPtr) | BIT(RecordSrv) | BIT(RecordTxt);

    if (Service->Ip4)
        Records |= BIT(RecordA);
    if (Service->Ip6)
        Records |= BIT(RecordAaaa);
    return Records;
}

static int
CountRecords(unsigned int Records)
{
    int Count = 0;

    for (; Records; Records >>= 1)
        Count += Records & 1;
    return Count;
}

static void
WriteRecords(WRITER *Writer, const MDNS_SERVICE *Service, const NAMES *Names, unsigned int Records,
             unsigned int Class, unsigned int TtlLimit)
{
    int i;

    for (i = 0; i < RecordCount; i++)
    {
        if (Records & BIT(i))
            WriteRecord(Writer, Service, Names, i, Class, TtlLimit);
    }
}

static void
WriteHeader(WRITER *Writer, unsigned int Id, unsigned int Flags, int Questions, int Answers,
            int Authorities, int Additionals)
{
    Write16(Writer, Id);
    Write16(Writer, Flags);
    Write16(Writer, Questions);
    Write16(Writer, Answers);
    Write16(Writer, Authorities);
    Write16(Writer, Additionals);
}

static unsigned int
Read16(const unsigned char *Data)
{
    return (Data[0] << 8) | Data[1];
}

static int
ReadName(const unsigned char *Message, int Length, int Offset, NAME *Name)
{
    int End = 0, Jumps = 0, Size;

    Name->Length = 0;
    Name->Data[0] = 0;
    while (Offset < Length)
    {
        Size = Message[Offset];
        if (!Size)
            return End ? End : Offset + 1;

        if ((Size & 0xc0) == 0xc0)
        {
            if (Offset + 1 >= Length || ++Jumps > 32)
                break;
            if (!End)
                End = Offset + 2;
            Offset = ((Size & 0x3f) << 8) | Message[Offset + 1];
            continue;
        }

        if (Offset + 1 + Size > Length ||
            !AddLabel(Name, (const char *)Message + Offset + 1, (Size & 0xc0) ? 0 : Size))
        {
            break;
        }
        Offset += Size + 1;
    }
    return -1;
}

static int
SameName(const NAME *First, const NAME *Second)
{
    unsigned char a, b;
    int i;

    if (First->Length != Second->Length)
        return 0;

    for (i = 0; i < First->Length; i++)
    {
        a = First->Data[i];
        b = Second->Data[i];
        if (a >= 'A' && a <= 'Z')
            a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z')
            b += 'a' - 'A';
        if (a != b)
            return 0;
    }
    return 1;
}

int
MdnsCheckService(const MDNS_SERVICE *Service, int Size)
{
    unsigned char Message[MDNS_MAX_MESSAGE];

    return Size <= MDNS_MAX_MESSAGE && MdnsBuildAnnouncement(Service, 0, Message, Size) != 0;
}

int
MdnsBuildProbe(const MDNS_SERVICE *Service, unsigned char *Out, int Size)
{
    WRITER Writer = { Out, Size, 0, 0 };
    NAMES Names;

    if (!BuildNames(Service, &Names))
        return 0;

    WriteHeader(&Writer, 0, 0, 1, 0, 1, 0);
    WriteName(&Writer, &Names.Instance);
    Write16(&Writer, TYPE_ANY);
    Write16(&Writer, CLASS_IN);
    WriteRecord(&Writer, Service, &Names, RecordSrv, CLASS_IN, TTL_HOST);
    return Writer.Failed ? 0 : Writer.Length;
}

int
MdnsBuildAnnouncement(const MDNS_SERVICE *Service, int Goodbye, unsigned char *Out, int Size)
{
    WRITER Writer = { Out, Size, 0, 0 };
    unsigned int Records;
    NAMES Names;

    if (!BuildNames(Service, &Names))
        return 0;

    /* The service type and the host name can outlive this instance, so they get no goodbye */
    Records = Goodbye ? BIT(RecordPtr) | BIT(RecordSrv) | BIT(RecordTxt) : PresentRecords(Service);

    WriteHeader(&Writer, 0, 0x8400, 0, CountRecords(Records), 0, 0);
    WriteRecords(&Writer, Service, &Names, Records, CLASS_IN | CLASS_FLUSH, Goodbye ? 0 : ~0u);
    return Writer.Failed ? 0 : Writer.Length;
}

typedef struct _RECORD
{
    NAME Owner;
    unsigned int Type;
    unsigned int Class;
    unsigned int Ttl;
    int Data;
    int Size;
} RECORD;

static int
ReadRecord(const unsigned char *Message, int Length, int Offset, RECORD *Record)
{
    Offset = ReadName(Message, Length, Offset, &Record->Owner);
    if (Offset < 0 || Offset + 10 > Length)
        return -1;
    Record->Type = Read16(Message + Offset);
    Record->Class = Read16(Message + Offset + 2) & ~CLASS_FLUSH;
    Record->Ttl = (Read16(Message + Offset + 4) << 16) | Read16(Message + Offset + 6);
    Record->Size = (int)Read16(Message + Offset + 8);
    Record->Data = Offset + 10;
    return Record->Size > Length - Record->Data ? -1 : Record->Data + Record->Size;
}

static int
SkipQuestions(const unsigned char *Message, int Length)
{
    int Offset = 12;
    unsigned int i;
    NAME Name;

    for (i = 0; i < Read16(Message + 4); i++)
    {
        Offset = ReadName(Message, Length, Offset, &Name);
        if (Offset < 0 || Offset + 4 > Length)
            return -1;
        Offset += 4;
    }
    return Offset;
}

/* Record data with its names expanded, so that compressed data compares equal */
static int
ExpandData(const unsigned char *Message, int Length, const RECORD *Record, unsigned char *Out)
{
    int Prefix = Record->Type == TYPE_SRV ? 6 : 0;
    NAME Name;

    if (Record->Type != TYPE_PTR && Record->Type != TYPE_SRV)
    {
        memcpy(Out, Message + Record->Data, Record->Size);
        return Record->Size;
    }

    if (Record->Size <= Prefix || ReadName(Message, Length, Record->Data + Prefix, &Name) < 0)
        return -1;
    memcpy(Out, Message + Record->Data, Prefix);
    memcpy(Out + Prefix, Name.Data, Name.Length + 1);
    return Prefix + Name.Length + 1;
}

/* The records the querier already holds with half their lifetime left, RFC 6762 section 7.1 */
static unsigned int
KnownRecords(const MDNS_SERVICE *Service, const NAMES *Names, const unsigned char *Query, int Length,
             unsigned int Wanted)
{
    unsigned char Own[MDNS_MAX_MESSAGE], Theirs[MDNS_MAX_MESSAGE], Data[MDNS_MAX_MESSAGE];
    unsigned int Known = 0, i, Record;
    int Offset, Size;
    RECORD Held, Ours;

    Offset = SkipQuestions(Query, Length);
    for (i = 0; Offset >= 0 && i < Read16(Query + 6); i++)
    {
        Offset = ReadRecord(Query, Length, Offset, &Held);
        if (Offset < 0)
            break;

        Size = ExpandData(Query, Length, &Held, Theirs);
        for (Record = 0; Size >= 0 && Record < RecordCount; Record++)
        {
            WRITER Writer = { Own, sizeof(Own), 0, 0 };

            if (!(Wanted & BIT(Record)))
                continue;
            WriteRecord(&Writer, Service, Names, Record, CLASS_IN, ~0u);
            if (!Writer.Failed && ReadRecord(Own, Writer.Length, 0, &Ours) >= 0 &&
                Ours.Type == Held.Type && Ours.Class == Held.Class && Held.Ttl >= Ours.Ttl / 2 &&
                SameName(&Ours.Owner, &Held.Owner) &&
                ExpandData(Own, Writer.Length, &Ours, Data) == Size && !memcmp(Data, Theirs, Size))
            {
                Known |= BIT(Record);
            }
        }
    }
    return Known;
}

static int
ResponseSets(const MDNS_SERVICE *Service, const unsigned char *Query, int QueryLength, const NAMES *Names,
             unsigned int *Answers, unsigned int *Additionals)
{
    unsigned int Type, Class, Known, i;
    int Offset = 12, Questions;
    NAME Name;

    *Answers = *Additionals = 0;
    Questions = (int)Read16(Query + 4);
    for (i = 0; i < (unsigned int)Questions; i++)
    {
        Offset = ReadName(Query, QueryLength, Offset, &Name);
        if (Offset < 0 || Offset + 4 > QueryLength)
            return 0;
        Type = Read16(Query + Offset);
        Class = Read16(Query + Offset + 2) & ~CLASS_FLUSH;
        Offset += 4;
        if (Class != CLASS_IN && Class != CLASS_ANY)
            continue;

        if (SameName(&Name, &Names->Services) && (Type == TYPE_PTR || Type == TYPE_ANY))
            *Answers |= BIT(RecordServices);
        if (SameName(&Name, &Names->Type) && (Type == TYPE_PTR || Type == TYPE_ANY))
        {
            *Answers |= BIT(RecordPtr);
            *Additionals |= BIT(RecordSrv) | BIT(RecordTxt) | BIT(RecordA) | BIT(RecordAaaa);
        }
        if (SameName(&Name, &Names->Instance))
        {
            if (Type == TYPE_SRV || Type == TYPE_ANY)
            {
                *Answers |= BIT(RecordSrv);
                *Additionals |= BIT(RecordA) | BIT(RecordAaaa);
            }
            if (Type == TYPE_TXT || Type == TYPE_ANY)
                *Answers |= BIT(RecordTxt);
        }
        if (SameName(&Name, &Names->Host))
        {
            if (Type == TYPE_A || Type == TYPE_ANY)
                *Answers |= BIT(RecordA);
            if (Type == TYPE_AAAA || Type == TYPE_ANY)
                *Answers |= BIT(RecordAaaa);
        }
    }

    *Answers &= PresentRecords(Service) & ~Service->Recent;
    Known = KnownRecords(Service, Names, Query, QueryLength,
                         (*Answers | *Additionals) & PresentRecords(Service));
    *Answers &= ~Known;
    *Additionals &= PresentRecords(Service) & ~(*Answers | Known | Service->Recent);
    return 1;
}

/* Every question carries the unicast response bit, RFC 6762 section 5.4 */
int
MdnsWantsUnicast(const unsigned char *Query, int QueryLength)
{
    int Offset = 12;
    unsigned int i;
    NAME Name;

    if (QueryLength < 12 || !Read16(Query + 4))
        return 0;

    for (i = 0; i < Read16(Query + 4); i++)
    {
        Offset = ReadName(Query, QueryLength, Offset, &Name);
        if (Offset < 0 || Offset + 4 > QueryLength || !(Read16(Query + Offset + 2) & CLASS_FLUSH))
            return 0;
        Offset += 4;
    }
    return 1;
}

unsigned int
MdnsResponseRecords(const MDNS_SERVICE *Service, const unsigned char *Query, int QueryLength)
{
    unsigned int Answers, Additionals;
    NAMES Names;

    if (QueryLength < 12 || (Query[2] & 0xf8) || !BuildNames(Service, &Names) ||
        !ResponseSets(Service, Query, QueryLength, &Names, &Answers, &Additionals) || !Answers)
    {
        return 0;
    }
    return Answers | Additionals;
}

int
MdnsBuildResponse(const MDNS_SERVICE *Service, const unsigned char *Query, int QueryLength,
                  int Legacy, unsigned char *Out, int Size)
{
    WRITER Writer = { Out, Size, 0, 0 };
    unsigned int Answers, Additionals, Class, i;
    int Offset, Questions;
    NAMES Names;
    NAME Name;

    if (QueryLength < 12 || (Query[2] & 0xf8) || !BuildNames(Service, &Names) ||
        !ResponseSets(Service, Query, QueryLength, &Names, &Answers, &Additionals) || !Answers)
    {
        return 0;
    }
    Questions = (int)Read16(Query + 4);

    /* A legacy unicast response repeats the ID and the questions, RFC 6762 section 6.7 */
    WriteHeader(&Writer, Legacy ? Read16(Query) : 0, 0x8400, Legacy ? Questions : 0,
                CountRecords(Answers), 0, CountRecords(Additionals));
    if (Legacy)
    {
        for (i = 0, Offset = 12; i < (unsigned int)Questions; i++)
        {
            Offset = ReadName(Query, QueryLength, Offset, &Name);
            WriteName(&Writer, &Name);
            Write(&Writer, Query + Offset, 4);
            Offset += 4;
        }
    }

    Class = Legacy ? CLASS_IN : CLASS_IN | CLASS_FLUSH;
    WriteRecords(&Writer, Service, &Names, Answers, Class, Legacy ? TTL_LEGACY : ~0u);
    WriteRecords(&Writer, Service, &Names, Additionals, Class, Legacy ? TTL_LEGACY : ~0u);
    return Writer.Failed ? 0 : Writer.Length;
}

/* Both hosts probe for the name at once and the one whose data sorts first gives way, RFC 6762 section 8.2 */
int
MdnsProbeLoses(const MDNS_SERVICE *Service, const unsigned char *Message, int Length)
{
    unsigned char Own[MDNS_MAX_MESSAGE], Data[MDNS_MAX_MESSAGE], Theirs[MDNS_MAX_MESSAGE];
    WRITER Writer = { Own, sizeof(Own), 0, 0 };
    int Offset, Size, OwnSize, Order, Lower = 0, Equal = 0, Higher = 0;
    unsigned int Records, i;
    RECORD Record, Ours;
    NAMES Names;

    if (Length < 12 || (Message[2] & 0xf8) || !BuildNames(Service, &Names))
        return 0;

    WriteRecord(&Writer, Service, &Names, RecordSrv, CLASS_IN, TTL_HOST);
    if (Writer.Failed || ReadRecord(Own, Writer.Length, 0, &Ours) < 0)
        return 0;
    OwnSize = ExpandData(Own, Writer.Length, &Ours, Data);

    Offset = SkipQuestions(Message, Length);
    for (i = 0; Offset >= 0 && i < Read16(Message + 6); i++)
        Offset = ReadRecord(Message, Length, Offset, &Record);

    Records = Read16(Message + 8);
    for (i = 0; Offset >= 0 && i < Records; i++)
    {
        Offset = ReadRecord(Message, Length, Offset, &Record);
        if (Offset < 0 || !SameName(&Record.Owner, &Names.Instance))
            continue;
        Size = ExpandData(Message, Length, &Record, Theirs);
        if (Size < 0)
            continue;

        if (Record.Class != Ours.Class)
            Order = (int)Record.Class - (int)Ours.Class;
        else if (Record.Type != Ours.Type)
            Order = (int)Record.Type - (int)Ours.Type;
        else
        {
            Order = memcmp(Theirs, Data, Size < OwnSize ? Size : OwnSize);
            if (!Order)
                Order = Size - OwnSize;
        }

        if (Order < 0)
            Lower++;
        else if (Order > 0)
            Higher++;
        else
            Equal++;
    }

    if (Lower)
        return 0;
    return Equal ? Equal > 1 || Higher : Higher;
}

/* Another host conflicts when it answers for the instance name with other SRV data */
int
MdnsIsConflict(const MDNS_SERVICE *Service, const unsigned char *Message, int Length)
{
    unsigned int Records, Type, Size, Ttl, i;
    int Offset = 12;
    NAMES Names;
    NAME Name;

    if (Length < 12 || !(Message[2] & 0x80) || !BuildNames(Service, &Names))
        return 0;

    for (i = 0; i < Read16(Message + 4); i++)
    {
        Offset = ReadName(Message, Length, Offset, &Name);
        if (Offset < 0 || Offset + 4 > Length)
            return 0;
        Offset += 4;
    }

    Records = Read16(Message + 6) + Read16(Message + 8) + Read16(Message + 10);
    for (i = 0; i < Records; i++)
    {
        Offset = ReadName(Message, Length, Offset, &Name);
        if (Offset < 0 || Offset + 10 > Length)
            return 0;
        Type = Read16(Message + Offset);
        Size = Read16(Message + Offset + 8);
        Ttl = Read16(Message + Offset + 4) | Read16(Message + Offset + 6);
        Offset += 10;
        if (Size > (unsigned int)(Length - Offset))
            return 0;

        /* A record with no lifetime is a goodbye, not a claim */
        if (Type == TYPE_SRV && Ttl && Size > 6 && SameName(&Name, &Names.Instance))
        {
            NAME Target;

            if (ReadName(Message, Length, Offset + 6, &Target) < 0 ||
                Read16(Message + Offset + 4) != Service->Port || !SameName(&Target, &Names.Host))
            {
                return 1;
            }
        }
        Offset += Size;
    }
    return 0;
}
