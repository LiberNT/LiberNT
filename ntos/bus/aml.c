/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounded ACPI 6.6 AML namespace loader and interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <string.h>
#ifdef _NTOSKRNL_
#include <ntifs.h>
#else
#include <assert.h>
#define ASSERT assert
#endif

typedef struct
{
    const uint8_t *At, *End;
} AML_STREAM;

typedef struct _AML_CONTROL
{
    struct _AML_CONTROL *Parent;
    AML_STREAM Resume;
    const uint8_t *While;
} AML_CONTROL;

typedef struct _AML_LOCK
{
    struct _AML_LOCK *Parent;
    AML_NODE *Mutex;
    unsigned Count;
} AML_LOCK;

#define AML_LOAD_BUDGET 1000000u
#define AML_METHOD_BUDGET (32u * 1024 * 1024)
#define AML_DEPTH_LIMIT 256u
#define AML_TABLE_LIMIT (16u * 1024 * 1024)
#define AML_HEADER_SIZE 36
#define AML_CHANNEL_SPACE 0x0a
#define AML_FIXED_SPACE 0x7f
#define AML_STATUS_PRESENT 0x01u
#define AML_STATUS_DEFAULT 0x0fu
#define AML_REVISION 0x20261222u

typedef struct _AML_DYNAMIC_NODE
{
    AML_NODE Node;
    struct _AML_DYNAMIC_NODE *Next;
} AML_DYNAMIC_NODE;

typedef struct _AML_DEPENDENCY
{
    AML_TABLE *Table;
    struct _AML_DEPENDENCY *Next;
} AML_DEPENDENCY;

typedef struct _AML_ALLOCATION
{
    struct _AML_ALLOCATION *Next;
    size_t Size;
} AML_ALLOCATION;

struct _AML_TABLE
{
    AML_TABLES *Tables;
    AML_TABLE *Next;
    AML_ALLOCATION *Blocks;
    AML_DYNAMIC_NODE *Nodes;
    AML_DEPENDENCY *Dependencies;
    size_t Bytes;
    uint64_t Id;
    unsigned References;
    int Failed;
};

typedef struct _AML_SAVED
{
    AML_TABLE Arena;
    struct _AML_SAVED *Next, *Parent, *Source;
    struct _AML_SAVED *Children, *Sibling, *Pending;
    AML_TABLE *Owner;
    AML_VALUE *Slot;
    AML_VALUE Value;
    int Live, Pinned;
} AML_SAVED;

typedef struct _AML_FRAME
{
    AML_CONTEXT *Context;
    AML_NODE *Scope;
    AML_NODE *Private;
    struct _AML_FRAME *Caller;
    struct _AML_TARGET *Expiring;
    struct _AML_TARGET *Inner;
    void *Mark;
    AML_VALUE Slots[15];
    AML_VALUE Return;
    unsigned Flow, Initialized, Active, Module, Retained;
} AML_FRAME;

typedef struct _AML_TARGET
{
    AML_VALUE *Slot;
    AML_NODE *Field, *Node;
    uint8_t *Byte;
    AML_FRAME *Frame;
    struct _AML_TARGET *Next;
    struct _AML_SAVED *Saved;
    uint64_t Visit;
    int Local, ReadOnly, Indirect, Fixed, Index, Argument, Expired, Named;
} AML_TARGET;

static int AmlTerm(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value);
static int AmlBlock(AML_FRAME *Frame, AML_STREAM Code, int Load);
static int AmlCall(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result);
static AML_NODE *AmlTablePath(AML_NODE *Scope, const AML_VALUE *Name, int Search);

static void *
AmlAllocate(AML_CONTEXT *Context, size_t Size)
{
    void *Data = Context->Allocate(Context->Heap, Size);
    if (Data)
    {
        if (Context->Frame && Context->Frame->Context == Context && !Context->Frame->Mark)
            Context->Frame->Mark = Data;
        memset(Data, 0, Size);
    }
    else
        Context->Error = AmlNoMemory;
    return Data;
}

static int
AmlEnter(AML_CONTEXT *Context)
{
    if (!Context->Budget || Context->Depth >= AML_DEPTH_LIMIT || (Context->StackAvailable && !Context->StackAvailable()))
        return 0;
    --Context->Budget;
    ++Context->Depth;
    return 1;
}

static int
AmlRead(AML_STREAM *Stream, unsigned Bytes, uint64_t *Result)
{
    uint64_t Data = 0;
    unsigned Index;

    if (Bytes > 8 || (size_t)(Stream->End - Stream->At) < Bytes)
        return 0;
    for (Index = 0; Index < Bytes; Index++)
        Data |= (uint64_t)*Stream->At++ << (Index * 8);
    *Result = Data;
    return 1;
}

static int
AmlLength(AML_STREAM *Stream, uint32_t *Length)
{
    uint64_t Tail;
    unsigned Lead, Extra;

    if (Stream->At == Stream->End)
        return 0;
    Lead = *Stream->At++;
    Extra = Lead >> 6;
    if ((Extra && (Lead & 0x30)) || !AmlRead(Stream, Extra, &Tail))
        return 0;
    *Length = Extra ? ((uint32_t)Tail << 4) | (Lead & 15) : Lead;
    return 1;
}

static int
AmlBody(AML_STREAM *Stream, AML_STREAM *Body)
{
    const uint8_t *Start = Stream->At;
    uint32_t Length;

    if (!AmlLength(Stream, &Length) || Length < (size_t)(Stream->At - Start) ||
        Length > (size_t)(Stream->End - Start))
        return 0;
    Body->At = Stream->At;
    Stream->At = Body->End = Start + Length;
    return 1;
}

static int
AmlLead(unsigned Ch)
{
    return Ch == '_' || (Ch >= 'A' && Ch <= 'Z');
}

static int
AmlValidName(const uint8_t *Name)
{
    unsigned I;
    for (I = 0; I < 4; I++)
        if (!AmlLead(Name[I]) && (!I || Name[I] < '0' || Name[I] > '9'))
            return 0;
    return 1;
}

AML_NODE *
AmlChild(AML_NODE *Scope, const char *Name)
{
    AML_NODE *Node;
    for (Node = Scope ? Scope->Child : NULL; Node; Node = Node->Next)
        if (!memcmp(Node->Name, Name, 4))
            return Node->Value.Kind == AmlAlias ? Node->Value.Object : Node;
    return NULL;
}

AML_NODE *
AmlPath(AML_NODE *Scope, const char *Path, size_t Length)
{
    char Name[4];
    unsigned I;

    if (!Scope || !Length)
        return NULL;
    if (*Path == '\\')
    {
        while (Scope->Parent)
            Scope = Scope->Parent;
        Path++;
        Length--;
    }
    while (Length && Scope)
    {
        memset(Name, '_', 4);
        for (I = 0; I < Length && Path[I] != '.'; I++)
        {
            if (I == 4)
                return NULL;
            Name[I] = Path[I];
        }
        if (!I || !AmlValidName((const uint8_t *)Name))
            return NULL;
        Scope = AmlChild(Scope, Name);
        if (I == Length)
            break;
        if (I + 1 == Length)
            return NULL;
        Path += I + 1;
        Length -= I + 1;
    }
    return Scope;
}

size_t
AmlFormatPath(const AML_NODE *Node, char *Buffer, size_t Size)
{
    size_t Start = Size, Count;

    if (!Size || !Node)
        return 0;
    Buffer[--Start] = 0;
    while (Node->Parent)
    {
        Count = 4;
        while (Count > 1 && Node->Name[Count - 1] == '_')
            Count--;
        if (Start <= Count)
            return 0;
        Start -= Count;
        memcpy(Buffer + Start, Node->Name, Count);
        Node = Node->Parent;
        if (Node->Parent)
            Buffer[--Start] = '.';
    }
    if (!Start)
        return 0;
    Buffer[--Start] = '\\';
    memmove(Buffer, Buffer + Start, Size - Start);
    return Size - Start;
}

size_t
AmlFormatReference(const AML_VALUE *Value, char *Buffer, size_t Size)
{
    ASSERT(Value->Kind == AmlReference);
    if (!Value->Size)
        return AmlFormatPath(Value->Object, Buffer, Size);

    ASSERT(Value->Size == sizeof(Value->Object->Name));
    if (!Value->Object || Size <= sizeof(Value->Object->Name))
        return 0;
    memcpy(Buffer, Value->Object->Name, sizeof(Value->Object->Name));
    Buffer[sizeof(Value->Object->Name)] = 0;
    return sizeof(Value->Object->Name) + 1;
}

static void *
AmlTableAllocate(void *Heap, size_t Size)
{
    AML_TABLE *Table = Heap;
    AML_TABLES *Tables = Table->Tables;
    AML_ALLOCATION *Block;

    ASSERT(Tables->Bytes <= AML_TABLE_LIMIT);
    if (Size > AML_TABLE_LIMIT - sizeof(*Block))
        goto Failed;
    Size = (Size + 7) & ~(size_t)7;
    if (Size + sizeof(*Block) > AML_TABLE_LIMIT - Tables->Bytes)
        goto Failed;
    Size += sizeof(*Block);
    Block = Tables->Allocate(Size);
    if (!Block)
        goto Failed;
    Block->Next = Table->Blocks;
    Block->Size = Size - sizeof(*Block);
    Table->Blocks = Block;
    Tables->Bytes += Size;
    Table->Bytes += Size;
    return Block + 1;
Failed:
    Table->Failed = 1;
    return NULL;
}

static void
AmlFreeTable(AML_TABLE *Table)
{
    AML_TABLES *Tables = Table->Tables;
    AML_ALLOCATION *Block;

    ASSERT(!Table->References);
    ASSERT(Tables->Bytes >= Table->Bytes);
    Tables->Bytes -= Table->Bytes;
    while ((Block = Table->Blocks) != NULL)
    {
        Table->Blocks = Block->Next;
        Tables->Free(Block);
    }
    Tables->Free(Table);
}

static int
AmlHasValue(AML_SAVED *Item, int KeepRetired)
{
    AML_VALUE *Slot = Item->Slot;

    if (!Slot || Slot->Kind != Item->Value.Kind || (Item->Owner && !Item->Owner->Id && !KeepRetired))
        return 0;
    switch (Slot->Kind)
    {
        case AmlMethod:
        case AmlString:
        case AmlBuffer: return Slot->Bytes == Item->Value.Bytes;
        case AmlPackage: return Slot->Items == Item->Value.Items;
        case AmlIndirect: return Slot->Target == Item->Value.Target;
        default: return 0;
    }
}

static void
AmlCollectValues(AML_TABLES *Tables, int KeepRetired)
{
    AML_SAVED *Item, *Child, *Pending = NULL, **Link;

    for (Item = Tables->Saved; Item; Item = Item->Next)
    {
        Item->Live = 0;
        Item->Children = NULL;
    }
    for (Item = Tables->Saved; Item; Item = Item->Next)
    {
        if (Item->Pinned)
        {
            Item->Live = 1;
            Item->Pending = Pending;
            Pending = Item;
        }
        else if (!AmlHasValue(Item, KeepRetired))
        {
            Item->Slot = NULL;
            Item->Parent = NULL;
            Item->Owner = NULL;
        }
        else if (Item->Parent)
        {
            Item->Sibling = Item->Parent->Children;
            Item->Parent->Children = Item;
        }
        else
        {
            Item->Live = 1;
            Item->Pending = Pending;
            Pending = Item;
        }
    }
    while ((Item = Pending) != NULL)
    {
        Pending = Item->Pending;
        for (Child = Item->Children; Child; Child = Child->Sibling)
        {
            if (Child->Live)
                continue;
            Child->Live = 1;
            Child->Pending = Pending;
            Pending = Child;
        }
        if (Item->Source && !Item->Source->Live)
        {
            Item->Source->Live = 1;
            Item->Source->Pending = Pending;
            Pending = Item->Source;
        }
    }
    for (Item = Tables->Saved; Item; Item = Item->Next)
    {
        if (Item->Live && Item->Parent && !Item->Parent->Live)
        {
            Item->Slot = NULL;
            Item->Parent = NULL;
            Item->Owner = NULL;
        }
    }
    Link = &Tables->Saved;
    while ((Item = *Link) != NULL)
    {
        if (Item->Live)
            Link = &Item->Next;
        else
        {
            *Link = Item->Next;
            AmlFreeTable(&Item->Arena);
        }
    }
}

void
AmlFreeValues(AML_TABLES *Tables)
{
    AML_SAVED *Item;
    while ((Item = Tables->Saved) != NULL)
    {
        Tables->Saved = Item->Next;
        AmlFreeTable(&Item->Arena);
    }
}

int
AmlTableBound(const AML_TABLE *Table)
{
    const AML_DYNAMIC_NODE *Item;

    for (Item = Table->Nodes; Item; Item = Item->Next)
        if (Item->Node.Binding)
            return 1;
    return 0;
}

int
AmlNodeRetired(const AML_NODE *Node)
{
    return Node->Table && !Node->Table->Id;
}

void
AmlReclaimTables(AML_TABLES *Tables)
{
    AML_TABLE *Table;

    /* A device that still holds its node may also look at the nodes above it, which another table may have defined */
    for (Table = Tables->Retired; Table && !AmlTableBound(Table); Table = Table->Next)
        ;
    AmlCollectValues(Tables, Table != NULL);
    if (Table)
        return;
    while ((Table = Tables->Retired) != NULL)
    {
        Tables->Retired = Table->Next;
        AmlFreeTable(Table);
    }
}

static void *
AmlNodeAllocate(AML_CONTEXT *Context, size_t Size)
{
    void *Data;

    if (!Context->Table)
        return AmlAllocate(Context, Size);
    Data = AmlTableAllocate(Context->Table, Size);
    if (Data)
        memset(Data, 0, Size);
    else
        Context->Error = AmlNoMemory;
    return Data;
}

static int
AmlDepend(AML_CONTEXT *Context, AML_NODE *Node)
{
    AML_TABLE *Table = Context->Table;
    AML_DEPENDENCY *Item;

    if (!Table || !Node->Table || Node->Table == Table)
        return 1;
    for (Item = Table->Dependencies; Item; Item = Item->Next)
        if (Item->Table == Node->Table)
            return 1;
    Item = AmlNodeAllocate(Context, sizeof(*Item));
    if (!Item)
        return 0;
    Item->Next = Table->Dependencies;
    Item->Table = Node->Table;
    ++Item->Table->References;
    Table->Dependencies = Item;
    return 1;
}

static void
AmlUnlinkTable(AML_TABLE *Table)
{
    AML_DYNAMIC_NODE *Item;
    AML_DEPENDENCY *Dependency;

    ASSERT(!Table->References);
    for (Item = Table->Nodes; Item; Item = Item->Next)
    {
        AML_NODE *Node = &Item->Node;
        AML_NODE *Parent = Node->Parent, *Previous = NULL, *Entry;
        ASSERT(Node->Table == Table);
        ASSERT(!Node->Child);
        ASSERT(!Node->Pins);
        ASSERT(!Node->Owner);
        ASSERT(!Node->Registered);
        for (Entry = Parent->Child; Entry != Node; Entry = Entry->Next)
        {
            ASSERT(Entry != NULL);
            Previous = Entry;
        }
        if (Previous)
            Previous->Next = Node->Next;
        else
            Parent->Child = Node->Next;
        if (!Node->Next)
        {
            ASSERT(Parent->Last == Node);
            Parent->Last = Previous;
        }
    }
    for (Dependency = Table->Dependencies; Dependency; Dependency = Dependency->Next)
    {
        ASSERT(Dependency->Table->References);
        --Dependency->Table->References;
    }
}

static AML_NODE *
AmlNew(AML_CONTEXT *Context, AML_NODE *Scope, const char *Name)
{
    AML_NODE *Node;

    if (Context->Table)
    {
        AML_DYNAMIC_NODE *Item = AmlNodeAllocate(Context, sizeof(*Item));
        if (!Item || !AmlDepend(Context, Scope))
            return NULL;
        Item->Next = Context->Table->Nodes;
        Context->Table->Nodes = Item;
        Node = &Item->Node;
        Node->Table = Context->Table;
    }
    else
    {
        Node = AmlAllocate(Context, sizeof(*Node));
        if (Node && Scope->Table)
            ++Scope->Table->References;
    }
    if (Node)
    {
        memcpy(Node->Name, Name, 4);
        Node->Parent = Scope;
        if (Scope->Last)
            Scope->Last->Next = Node;
        else
            Scope->Child = Node;
        Scope->Last = Node;
    }
    return Node;
}

#define AML_PREDEFINED 0x100
#define AML_TABLE_SPACE 0x7e

typedef struct
{
    AML_NODE Node, Global;
} AML_ROOT;

static AML_NODE *
AmlGlobalLock(AML_CONTEXT *Context)
{
    return &((AML_ROOT *)Context->Root)->Global;
}

static int
AmlInitialize(AML_CONTEXT *Context)
{
    static const char System[] = "Microsoft Windows NT";
    static const char Scopes[][5] = {"_GPE", "_PR_", "_SB_", "_SI_", "_TZ_"};
    AML_NODE *Root, *Os, *Osi, *Revision, *Global, *Lock;
    unsigned I;

    ASSERT(!Context->Root);
    ASSERT(!Context->Table);
    Root = AmlAllocate(Context, sizeof(AML_ROOT));
    if (!Root)
        return 0;
    Lock = &((AML_ROOT *)Root)->Global;
    Os = AmlNew(Context, Root, "_OS_");
    Osi = AmlNew(Context, Root, "_OSI");
    Revision = AmlNew(Context, Root, "_REV");
    Global = AmlNew(Context, Root, "_GL_");
    if (!Os || !Osi || !Revision || !Global)
        return 0;
    memcpy(Lock->Name, "_GL_", 4);
    Lock->Parent = Root;
    Lock->Value.Kind = AmlMutex;
    Lock->Flags = AML_PREDEFINED;
    Global->Value.Kind = AmlAlias;
    Global->Value.Object = Lock;
    Os->Flags = AML_PREDEFINED;
    Os->Value.Kind = AmlString;
    Os->Value.Size = sizeof(System);
    Os->Value.Bytes = (uint8_t *)System;
    Osi->Value.Kind = AmlMethod;
    Osi->Flags = AML_PREDEFINED | 1;
    Revision->Value.Kind = AmlInteger;
    Revision->Value.Number = 2;
    Revision->Flags = AML_PREDEFINED;
    for (I = 0; I < sizeof(Scopes) / sizeof(Scopes[0]); ++I)
    {
        AML_NODE *Scope = AmlNew(Context, Root, Scopes[I]);
        if (!Scope)
            return 0;
        Scope->Value.Kind = AmlScope;
    }
    Context->Root = Root;
    return 1;
}

static int AmlModernOs;

int
AmlPortBlocked(uint64_t Port)
{
    static const struct
    {
        uint16_t First, Last, Always;
    } Ports[] = {
        {0x0000, 0x000f, 0}, {0x0020, 0x0021, 1}, {0x0040, 0x0043, 0}, {0x0048, 0x004b, 0},
        {0x0070, 0x0071, 0}, {0x0074, 0x0076, 0}, {0x0081, 0x0083, 0}, {0x0087, 0x0087, 0},
        {0x0089, 0x008b, 0}, {0x008f, 0x0091, 0}, {0x0093, 0x0094, 0}, {0x0096, 0x0097, 0},
        {0x00a0, 0x00a1, 1}, {0x00c0, 0x00df, 0}, {0x04d0, 0x04d1, 1}, {0x0cf8, 0x0cff, 1}
    };
    unsigned I;

    for (I = 0; I < sizeof(Ports) / sizeof(Ports[0]); ++I)
        if (Port >= Ports[I].First && Port <= Ports[I].Last)
            return Ports[I].Always || AmlModernOs;
    return 0;
}

static int
AmlOsi(const AML_VALUE *Argument)
{
    static const char *const Versions[] = {
        "WINDOWS 2000", "WINDOWS 2001", "WINDOWS 2001 SP1", "WINDOWS 2001.1",
        "WINDOWS 2001 SP2", "WINDOWS 2001.1 SP1", "WINDOWS 2006", "WINDOWS 2006 SP1",
        "WINDOWS 2006.1", "WINDOWS 2009", "WINDOWS 2012", "WINDOWS 2013", "WINDOWS 2015",
        "WINDOWS 2016", "WINDOWS 2017", "WINDOWS 2017.2", "WINDOWS 2018", "WINDOWS 2018.2",
        "WINDOWS 2019", "WINDOWS 2020", "WINDOWS 2021", "WINDOWS 2022"
    };
    unsigned I, J, Ch;

    ASSERT(Argument->Kind == AmlString);
    for (I = 0; I < sizeof(Versions) / sizeof(Versions[0]); ++I)
    {
        if (Argument->Size != strlen(Versions[I]) + 1)
            continue;
        for (J = 0; J < Argument->Size; ++J)
        {
            Ch = Argument->Bytes[J];
            if (Ch >= 'a' && Ch <= 'z')
                Ch -= 'a' - 'A';
            if (Ch != (unsigned)Versions[I][J])
                break;
        }
        if (J == Argument->Size)
        {
            if (I)
                AmlModernOs = 1;
            return 1;
        }
    }
    return 0;
}

typedef struct _AML_PATH
{
    AML_NODE *Scope;
    const char *Segments;
    unsigned Count, Search, Prefix, Absolute;
} AML_PATH;

typedef struct _AML_CONNECTION
{
    AML_VALUE Resource;
    uint32_t Start;
} AML_CONNECTION;

typedef struct _AML_SELECTOR
{
    AML_NODE *Register;
    uint64_t Bank;
} AML_SELECTOR;

static int
AmlParsePath(AML_FRAME *Frame, AML_STREAM *Stream, AML_PATH *Path, int Create)
{
    unsigned I;
    Path->Scope = Frame->Scope;
    Path->Search = !Create;
    Path->Count = 1;

    if (Stream->At == Stream->End)
        return 0;
    Path->Absolute = *Stream->At == 0x5c;
    Path->Prefix = Path->Absolute;
    if (Path->Absolute)
    {
        Path->Scope = Frame->Context->Root;
        Stream->At++;
        Path->Search = 0;
    }
    else if (*Stream->At == '^')
    {
        while (Stream->At < Stream->End && *Stream->At == '^')
        {
            if (!Path->Scope->Parent)
                return 0;
            Path->Scope = Path->Scope->Parent;
            ++Path->Prefix;
            Stream->At++;
        }
        Path->Search = 0;
    }
    if (Stream->At == Stream->End)
        return 0;
    if (*Stream->At == 0)
    {
        Stream->At++;
        Path->Count = 0;
        Path->Search = 0;
    }
    else if (*Stream->At == 0x2e)
    {
        Path->Count = 2;
        Path->Search = 0;
        Stream->At++;
    }
    else if (*Stream->At == 0x2f)
    {
        ++Stream->At;
        if (Stream->At == Stream->End)
            return 0;
        Path->Count = *Stream->At++;
        if (!Path->Count)
            return 0;
        Path->Search = 0;
    }
    if ((size_t)(Stream->End - Stream->At) < (size_t)Path->Count * 4)
        return 0;
    Path->Segments = (const char *)Stream->At;
    for (I = 0; I < Path->Count; I++)
    {
        if (!AmlValidName(Stream->At))
            return 0;
        Stream->At += 4;
    }
    return 1;
}

static AML_NODE *
AmlScopedChild(AML_CONTEXT *Context, AML_NODE *Scope, const char *Name)
{
    AML_FRAME *Frame;
    AML_NODE *Node;

    for (Frame = Context->Frame; Frame; Frame = Frame->Caller)
    {
        ASSERT(Frame->Active);
        ASSERT(Frame->Context == Context);
        for (Node = Frame->Private; Node; Node = Node->Next)
            if (Node->Parent == Scope && !memcmp(Node->Name, Name, 4))
                return Node->Value.Kind == AmlAlias ? Node->Value.Object : Node;
    }
    return AmlChild(Scope, Name);
}

static AML_NODE *
AmlLookup(AML_CONTEXT *Context, const AML_PATH *Path)
{
    AML_NODE *Scope = Path->Scope, *Node;
    size_t I;

    ASSERT(!Path->Search || Path->Count == 1);
    for (I = 0; I < Path->Count; I++)
    {
        const char *Name = Path->Segments + I * 4;
        for (;;)
        {
            Node = AmlScopedChild(Context, Scope, Name);
            if (Node || !Path->Search || !Scope->Parent)
                break;
            Scope = Scope->Parent;
        }
        if (!Node || !AmlDepend(Context, Node))
            return NULL;
        Scope = Node;
    }
    return Scope;
}

static AML_NODE *
AmlName(AML_FRAME *Frame, AML_STREAM *Stream)
{
    AML_PATH Path;
    if (!AmlParsePath(Frame, Stream, &Path, 0))
        return NULL;
    return AmlLookup(Frame->Context, &Path);
}

static AML_FRAME *
AmlPrivateOwner(AML_FRAME *Frame, AML_NODE *Node)
{
    AML_NODE *Entry;

    ASSERT(Node != NULL);
    for (; Frame; Frame = Frame->Caller)
        for (Entry = Frame->Private; Entry; Entry = Entry->Next)
            if (Entry == Node)
                return Frame;
    return NULL;
}

static int
AmlDeclare(AML_FRAME *Frame, AML_STREAM *Stream, int Load, AML_NODE **Result)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_NODE *Scope, *Node;
    const char *Name;
    AML_PATH Path;

    *Result = NULL;
    if (!AmlParsePath(Frame, Stream, &Path, 1) || !Path.Count)
        return 0;
    --Path.Count;
    Name = Path.Segments + 4 * Path.Count;
    Scope = AmlLookup(Context, &Path);
    if (!Scope)
        return 0;
    if (AmlScopedChild(Context, Scope, Name))
        return Load && Frame->Module;
    if (Load)
    {
        *Result = AmlNew(Context, Scope, Name);
        return *Result != NULL;
    }
    ASSERT(Frame->Active);
    ASSERT(Frame == Context->Frame);
    Node = AmlAllocate(Context, sizeof(*Node));
    if (!Node)
        return 0;
    memcpy(Node->Name, Name, 4);
    Node->Parent = Scope;
    Node->Next = Frame->Private;
    Frame->Private = Node;
    *Result = Node;
    return 1;
}

/* What a table defines is new, only a field may repeat a name */
static int
AmlDefinition(AML_FRAME *Frame, AML_STREAM *Stream, int Load, AML_NODE **Result)
{
    return AmlDeclare(Frame, Stream, Load, Result) && *Result;
}

static int
AmlPackageElement(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    unsigned Op = *Stream->At;

    if (AmlLead(Op) || Op == 0x5c || Op == '^' || Op == 0x2e || Op == 0x2f)
    {
        if (!Context->Budget)
            return 0;
        --Context->Budget;
        Value->Kind = AmlPending;
        Value->Path = AmlAllocate(Context, sizeof(AML_PATH));
        return Value->Path && AmlParsePath(Frame, Stream, Value->Path, 0) && Value->Path->Count;
    }
    if (Op != 0 && Op != 1 && Op != 0xff && (Op < 0x0a || Op > 0x0e) && (Op < 0x11 || Op > 0x13))
        return 0;
    return AmlTerm(Frame, Stream, Value);
}

static int
AmlResolve(AML_CONTEXT *Context, const AML_VALUE *Element, AML_VALUE *Result)
{
    AML_NODE *Node;

    if (Element->Kind != AmlPending)
    {
        *Result = *Element;
        return 1;
    }
    Node = AmlLookup(Context, Element->Path);
    if (!Node || Node->Value.Kind == AmlEmpty)
        return 0;
    if (Node->Value.Kind == AmlField)
        return AmlCall(Context, Node, NULL, 0, Result);
    if (Node->Value.Kind == AmlInteger || Node->Value.Kind == AmlString ||
        Node->Value.Kind == AmlBuffer || Node->Value.Kind == AmlPackage)
        *Result = Node->Value;
    else
    {
        Result->Kind = AmlReference;
        Result->Size = 0;
        Result->Object = Node;
    }
    return 1;
}

static int
AmlPackageName(AML_CONTEXT *Context, const AML_PATH *Path, AML_VALUE *Result)
{
    unsigned I, Length;
    uint8_t *Text;

    ASSERT(Path != NULL);
    ASSERT(Path->Count && Path->Count <= 255);
    ASSERT(!Path->Absolute || Path->Prefix == 1);
    if (Path->Prefix > UINT32_MAX - 5 * Path->Count)
        return 0;
    Length = Path->Prefix + 5 * Path->Count;
    Text = AmlAllocate(Context, Length);
    if (!Text)
        return 0;
    *Result = (AML_VALUE){AmlString, Length, {.Bytes = Text}};
    memset(Text, Path->Absolute ? '\\' : '^', Path->Prefix);
    Text += Path->Prefix;
    for (I = 0; I < Path->Count; ++I)
    {
        if (I)
            *Text++ = '.';
        memcpy(Text, Path->Segments + 4 * I, 4);
        Text += 4;
    }
    ASSERT(Text == Result->Bytes + Length - 1);
    *Text = 0;
    return 1;
}

typedef enum
{
    AmlPackageCopy, AmlPackageResolve, AmlPackageNames, AmlPackageCheck
} AML_PACKAGE_ACTION;

static int
AmlLocateValue(AML_CONTEXT *Context, const void *Address, AML_SAVED **Parent, AML_TABLE **Owner);

static int
AmlKeepName(AML_CONTEXT *Context, AML_VALUE *Value)
{
    AML_CONTEXT *Origin = Context->Origin;
    AML_SAVED *Parent = NULL;
    AML_TABLE *Owner = NULL;
    AML_PATH *Path;
    char *Segments;

    ASSERT(Value->Kind == AmlPending);
    ASSERT(Context->Loading != NULL);
    if (!Origin || (Origin->Temporary && Origin->Temporary(Origin->Heap, Value->Path->Scope)) ||
        !AmlLocateValue(Origin, Value->Path->Scope, &Parent, &Owner) || Parent || (Owner && Owner != Context->Keeper))
        return AmlPackageName(Context, Value->Path, Value);
    ASSERT(Value->Path->Count && Value->Path->Count <= 255);
    Path = AmlAllocate(Context, sizeof(*Path) + 4 * Value->Path->Count);
    if (!Path)
        return 0;
    Segments = (char *)(Path + 1);
    *Path = *Value->Path;
    memcpy(Segments, Path->Segments, 4 * Path->Count);
    Path->Segments = Segments;
    Value->Path = Path;
    return 1;
}

static int
AmlCopyLeaf(AML_CONTEXT *Context, AML_VALUE *Value)
{
    uint8_t *Bytes;

    ASSERT(Value->Kind != AmlPackage || !Value->Size);
    if (Value->Kind == AmlPending && !Context->Loading && Context->Allocate == AmlTableAllocate)
    {
        AML_PATH *Path = AmlAllocate(Context, sizeof(*Path));
        if (!Path)
            return 0;
        *Path = *Value->Path;
        Value->Path = Path;
        return 1;
    }
    if (Context->Loading && Value->Kind == AmlPending)
        return AmlKeepName(Context, Value);
    if (Context->Loading && Value->Kind > AmlPackage)
        return 0;
    if ((Value->Kind == AmlBuffer || Value->Kind == AmlString) && Value->Size)
    {
        if (!Value->Bytes)
            return 0;
        Bytes = AmlAllocate(Context, Value->Size);
        if (!Bytes)
            return 0;
        memcpy(Bytes, Value->Bytes, Value->Size);
        Value->Bytes = Bytes;
    }
    else if (!Value->Size && (Value->Kind == AmlBuffer || Value->Kind == AmlPackage))
        Value->Number = 0;
    return 1;
}

static int AmlAcyclic(AML_CONTEXT *Context, const AML_VALUE *Value, const AML_VALUE *Slot);

static int
AmlWalkPackage(AML_CONTEXT *Context, AML_VALUE *Value, AML_PACKAGE_ACTION Action, const AML_VALUE *Watched)
{
    typedef struct _AML_PACKAGE_WALK
    {
        struct _AML_PACKAGE_WALK *Parent;
        AML_VALUE Source;
        AML_VALUE *Copy;
        unsigned Index;
    } AML_PACKAGE_WALK;
    AML_PACKAGE_WALK Inline[2], *Current = NULL, *Level, *Free = Inline;
    AML_VALUE Item = *Value, *Slot;
    int Success = 0;

    ASSERT(Value->Kind == AmlPackage);
    ASSERT((Action == AmlPackageCheck) == (Watched != NULL));
    if (!AmlEnter(Context))
        return 0;
    Inline[0].Parent = Inline + 1;
    Inline[1].Parent = NULL;
    for (;;)
    {
        if (Item.Kind == AmlPackage && Item.Size)
        {
            if (!Item.Items || Item.Size > Context->Budget)
                break;
            Context->Budget -= Item.Size;
            for (Level = Current; Level; Level = Level->Parent)
            {
                if (!Context->Budget || Level->Source.Items == Item.Items)
                    goto Done;
                --Context->Budget;
            }
            Level = Free;
            if (Free)
                Free = Free->Parent;
            else if (!(Level = AmlAllocate(Context, sizeof(*Level))))
                break;
            *Level = (AML_PACKAGE_WALK){Current, Item, NULL, 0};
            Current = Level;
        }
        else
        {
            if (Action == AmlPackageCopy && !AmlCopyLeaf(Context, &Item))
                break;
            if (Action == AmlPackageCheck && Item.Kind == AmlIndirect && !AmlAcyclic(Context, &Item, Watched))
                break;
            while (Current)
            {
                ASSERT(Current->Index < Current->Source.Size);
                Slot = Current->Source.Items + Current->Index;
                if (Action == AmlPackageCopy || Slot->Kind == AmlPending ||
                    (Item.Kind == AmlPackage && Item.Items != Slot->Items))
                {
                    if (!Current->Copy)
                    {
                        size_t Bytes = Current->Source.Size * sizeof(*Slot);
                        Current->Copy = AmlAllocate(Context, Bytes);
                        if (!Current->Copy)
                            goto Done;
                        memcpy(Current->Copy, Current->Source.Items, Bytes);
                    }
                    Current->Copy[Current->Index] = Item;
                }
                if (++Current->Index != Current->Source.Size)
                    break;
                Item = Current->Source;
                if (Current->Copy)
                    Item.Items = Current->Copy;
                Level = Current;
                Current = Current->Parent;
                Level->Parent = Free;
                Free = Level;
            }
            if (!Current)
            {
                *Value = Item;
                Success = 1;
                break;
            }
        }
        ASSERT(Current->Index < Current->Source.Size);
        Slot = Current->Source.Items + Current->Index;
        Item = *Slot;
        if (Slot == Watched)
        {
            Context->Error = AmlInvalidObjectType;
            break;
        }
        if (Item.Kind != AmlPending || Action == AmlPackageCopy || Action == AmlPackageCheck)
            continue;
        if (Action == AmlPackageNames)
        {
            if (!AmlPackageName(Context, Slot->Path, &Item))
                break;
        }
        else
        {
            AML_PATH *Path = Slot->Path;
            AML_NODE *Node = AmlLookup(Context, Path);

            /* The other elements keep their meaning when nothing has this name */
            if (!Node || Node->Value.Kind == AmlEmpty ? !AmlPackageName(Context, Path, &Item) : !AmlResolve(Context, Slot, &Item))
                break;
            if (Item.Kind == AmlReference && Path->Search)
            {
                ASSERT(Path->Count == 1);
                ASSERT(Item.Object != NULL);
                Item.Size = sizeof(Item.Object->Name);
            }
        }
    }

Done:
    ASSERT(Context->Depth);
    --Context->Depth;
    return Success;
}

static AML_VALUE
AmlInt(uint64_t Number)
{
    AML_VALUE Value = {AmlInteger, 0, {Number}};
    return Value;
}

static int AmlConvert(AML_CONTEXT *Context, const AML_VALUE *Source, AML_KIND Kind, AML_VALUE *Result);

static int
AmlNumber(AML_FRAME *Frame, AML_STREAM *Stream, uint64_t *Number)
{
    AML_VALUE Value;
    if (!AmlTerm(Frame, Stream, &Value))
        return 0;
    if (Value.Kind == AmlDdb)
        Value = AmlInt(UINT64_MAX);
    if (!AmlConvert(Frame->Context, &Value, AmlInteger, &Value))
        return 0;
    ASSERT(Value.Kind == AmlInteger);
    *Number = Value.Number;
    return 1;
}

#define AML_FIELD_BUFFER 0x100
#define AML_FIELD_REGION 0x200

static void
AmlTransferBits(uint8_t *Bytes, unsigned Size, unsigned Position, unsigned Shift, unsigned Bits,
                int Write, uint64_t *Word)
{
    while (Bits)
    {
        unsigned Index = Position / 8;
        unsigned Bit = Position & 7;
        unsigned Take = Bits < 8 - Bit ? Bits : 8 - Bit;
        uint64_t Mask = (1u << Take) - 1;

        ASSERT(Shift + Take <= 64);
        if (Write)
        {
            uint64_t Part = Index < Size ? (Bytes[Index] >> Bit) & Mask : 0;
            *Word = (*Word & ~(Mask << Shift)) | (Part << Shift);
        }
        else
        {
            ASSERT(Index < Size);
            Bytes[Index] |= (uint8_t)(((*Word >> Shift) & Mask) << Bit);
        }
        Position += Take;
        Shift += Take;
        Bits -= Take;
    }
}

static unsigned
AmlWord(const uint8_t *Data)
{
    return Data[0] | ((unsigned)Data[1] << 8);
}

AML_NODE *
AmlResourceSource(AML_NODE *Scope, const uint8_t *Source, unsigned Size)
{
    AML_VALUE Path;

    ASSERT(Scope != NULL);
    if (Size < 2 || Source[Size - 1] || memchr(Source, 0, Size - 1))
        return NULL;
    Path.Kind = AmlString;
    Path.Size = Size;
    Path.Bytes = (uint8_t *)Source;
    return AmlTablePath(Scope, &Path, 1);
}

static int
AmlSerialField(AML_CONTEXT *Context, AML_NODE *Field, const uint8_t *Data, unsigned Length, int Write, AML_VALUE *Value)
{
    AML_NODE *Region = Field->Value.Object, *Controller;
    AML_VALUE Result;
    unsigned Offset, Source, Protocol = Field->Attribute, Size = 0, Prefix = 1, Send = 0, Receive = 0;
    uint8_t *Output;
    int Status = 0x19;

    ASSERT(Region->Space == 9);
    if (!Context->Serial || (Field->Flags & 15) != 5 || Field->Value.Size != 8 || (Field->Address & 7) ||
        Length < 19 || Data[0] != 0x8e || (Data[3] != 1 && Data[3] != 2) || Data[5] != 1 ||
        (Data[6] & 0xf9) || AmlWord(Data + 7) > 1 || Data[9] != 1 || AmlWord(Data + 10) < 6 ||
        (!AmlWord(Data + 12) && !AmlWord(Data + 14)) || AmlWord(Data + 16) > (Data[7] ? 0x3ff : 0x7f))
        return 0;
    Source = 12 + AmlWord(Data + 10);
    if (Source >= Length)
        return 0;
    Controller = AmlResourceSource(Region->Parent, Data + Source, Length - Source);
    if (!Controller || Controller->Value.Kind != AmlDevice || Controller != Region->Parent)
        return 0;
    Offset = (unsigned)(Field->Address / 8);
    if (Offset >= Region->Value.Size ||
        (Write && (Value->Kind != AmlBuffer || !Value->Bytes || Value->Size < 2)))
        return 0;
    switch (Protocol)
    {
        case 0x04:
            Prefix = 0;
            Size = 1;
            break;
        case 0x06:
            Size = 1;
            break;
        case 0x08:
            Size = 2;
            break;
        case 0x0a:
            if (Write)
            {
                Prefix = 2;
                Size = Value->Bytes[1];
            }
            break;
        case 0x0b:
            Size = Field->AccessLength;
            break;
        case 0x0c:
            if (Write)
                Size = Receive = 2;
            break;
        case 0x0e:
            Prefix = 0;
            Size = Field->AccessLength;
            break;
        case 0x0f:
            Prefix = 0;
            if (Write && Field->AccessLength)
            {
                Size = Value->Bytes[1] ? Value->Bytes[1] : Value->Size - 2;
                Receive = Field->AccessLength;
            }
            break;
    }
    if ((Prefix && Region->Address + Offset > UINT8_MAX) || Size > UINT8_MAX ||
        (Write && Size > Value->Size - 2))
        return 0;
    if (Write)
        Send = Size;
    else
        Receive = Size;
    Result.Kind = AmlBuffer;
    Result.Size = Write && Value->Size > Receive + 2 ? Value->Size : Receive + 2;
    Result.Bytes = AmlAllocate(Context, Result.Size);
    if (!Result.Bytes)
        return 0;
    if (Write)
        memcpy(Result.Bytes, Value->Bytes, Value->Size);
    if (Size)
    {
        Output = AmlAllocate(Context, Send + Prefix + 1);
        if (!Output)
            return 0;
        if (Prefix)
            Output[0] = (uint8_t)(Region->Address + Offset);
        if (Prefix == 2)
            Output[1] = (uint8_t)Send;
        if (Send)
            memcpy(Output + Prefix, Value->Bytes + 2, Send);
        Status = Context->Serial(Context, Controller, Data, Length, Output, Send + Prefix, Result.Bytes + 2, Receive);
        if (Status < 0 || Status > UINT8_MAX)
            return 0;
        if (Status && Receive)
            memset(Result.Bytes + 2, 0, Receive);
    }
    Result.Bytes[0] = (uint8_t)Status;
    *Value = Result;
    return 1;
}

static int
AmlConnectedField(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value)
{
    AML_CONNECTION *Connection = Field->Connection;
    AML_NODE *Region = Field->Value.Object, *Controller, *Template;
    const AML_VALUE *Resource;
    const uint8_t *Data;
    unsigned Length, Pins, Source, End, Index, Width = Field->Value.Size;
    uint64_t Bits, Mask;

    if (!Connection || Field->Address < Connection->Start)
        return 0;
    Resource = &Connection->Resource;
    if (Resource->Kind == AmlPending)
    {
        Template = AmlLookup(Context, Resource->Path);
        if (!Template)
            return 0;
        Resource = &Template->Value;
    }
    Data = Resource->Bytes;
    if (Resource->Kind != AmlBuffer || !Data || Resource->Size < 3)
        return 0;
    Length = 3 + AmlWord(Data + 1);
    if (Length > Resource->Size)
        return 0;
    if (Region->Space == 9)
        return AmlSerialField(Context, Field, Data, Length, Write, Value);
    if (!Context->Gpio || Region->Space != 8 || Length < 23 || Data[0] != 0x8c ||
        Data[3] != 1 || Data[4] != 1 || (Field->Flags & 15) != 1 || Width > 64)
        return 0;
    Pins = AmlWord(Data + 14);
    Source = AmlWord(Data + 17);
    End = AmlWord(Data + 19);
    if (!End)
        End = Length;
    if (Pins < 23 || Pins >= Source || ((Source - Pins) & 1) || Source >= End ||
        End > Length || AmlWord(Data + 21) > Length - End || Data[End - 1])
        return 0;
    Index = (unsigned)(Field->Address - Connection->Start);
    Pins = (Source - Pins) / 2;
    if (Index >= Pins || Width > Pins - Index || Field->Address >= (uint64_t)Region->Value.Size * 8 ||
        Width > (uint64_t)Region->Value.Size * 8 - Field->Address || (Write && Value->Kind != AmlInteger))
        return 0;
    Controller = AmlResourceSource(Region->Parent, Data + Source, End - Source);
    if (Controller && Controller->Value.Kind != AmlDevice)
        return 0;
    Mask = Width == 64 ? UINT64_MAX : (UINT64_C(1) << Width) - 1;
    Context->Connected = Region;
    Bits = Write ? Value->Number & Mask : 0;
    if (!Context->Gpio(Controller, Data, Length, Index, Width, Write, &Bits))
        return 0;
    if (!Write)
        *Value = AmlInt(Bits & Mask);
    return 1;
}

static int AmlFieldAccess(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value);

static int
AmlRegionAccess(AML_CONTEXT *Context, AML_NODE *Region, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    const uint8_t *Data;
    unsigned I;

    if (Region->Space != AML_TABLE_SPACE)
        return Context->Access(Region, Offset, Width, Write, Value);
    ASSERT(Width <= Region->Value.Size);
    ASSERT(Offset <= Region->Value.Size - Width);
    Data = (const uint8_t *)(uintptr_t)Region->Address + Offset;
    if (Write)
        return Context->Tables && Context->Tables->Write && Context->Tables->Write(Data, *Value, Width);
    *Value = 0;
    for (I = 0; I < Width; ++I)
        *Value |= (uint64_t)Data[I] << (8 * I);
    return 1;
}

static int
AmlFieldTransfer(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value)
{
    AML_NODE *Region = Field->Value.Object;
    AML_SELECTOR *Selector = Field->Selector;
    AML_VALUE Datum;
    unsigned Width = Field->Value.Size, Access = Field->Flags & 15, Update = Field->Flags & 0x60;
    unsigned Size, Unit, UnitBits, Shift, Count, Bits, Position, I;
    uint64_t Offset, Word;
    uint8_t Integer[8] = {0}, *Bytes;
    int Indexed = Region->Value.Kind == AmlField;

    ASSERT(Width);
    ASSERT(!Indexed || Selector != NULL);
    if (Access > 4)
        return 0;
    if (Region->Value.Kind == AmlRegion)
    {
        if (!Context->Access && Region->Space != AML_TABLE_SPACE)
            return 0;
    }
    else if (!Indexed && Region->Value.Kind != AmlBuffer)
        return 0;
    Unit = Access ? 1u << (Access - 1) : 1;
    UnitBits = Unit * 8;
    Offset = (Field->Address / 8) & ~(uint64_t)(Unit - 1);
    Shift = (unsigned)(Field->Address % UnitBits);
    Count = (unsigned)(((uint64_t)Width + Shift + UnitBits - 1) / UnitBits);
    if ((!Indexed && (Offset > Region->Value.Size || Count > (Region->Value.Size - Offset) / Unit)) ||
        Count > Context->Budget)
        return 0;
    Context->Budget -= Count;

    if (!Write)
    {
        *Value = AmlInt(0);
        if (Width > 64 || (Field->Flags & AML_FIELD_BUFFER))
        {
            Value->Kind = AmlBuffer;
            Value->Size = (Width - 1) / 8 + 1;
            Value->Bytes = AmlAllocate(Context, Value->Size);
            if (!Value->Bytes)
                return 0;
        }
    }
    if (Value->Kind == AmlInteger)
    {
        Bytes = Integer;
        Size = sizeof(Integer);
        if (Write)
            for (I = 0; I < Size; ++I)
                Integer[I] = (uint8_t)(Value->Number >> (8 * I));
    }
    else if (Value->Kind == AmlBuffer || (Write && Value->Kind == AmlString))
    {
        Bytes = Value->Bytes;
        Size = Value->Size;
    }
    else
        return 0;

    if (Selector && !Indexed)
    {
        Datum = AmlInt(Selector->Bank);
        if (!AmlFieldAccess(Context, Selector->Register, 1, &Datum))
            return 0;
    }
    Position = 0;
    while (Position < Width)
    {
        Bits = UnitBits - Shift;
        if (Bits > Width - Position)
            Bits = Width - Position;
        ASSERT(Bits > 0);
        ASSERT(Indexed || Offset + Unit <= Region->Value.Size);
        if (Indexed)
        {
            Datum = AmlInt(Offset);
            if (!AmlFieldAccess(Context, Selector->Register, 1, &Datum))
                return 0;
        }
        Word = 0;
        if (Region->Value.Kind == AmlBuffer)
        {
            ASSERT(Unit == 1);
            Word = Region->Value.Bytes[Offset];
        }
        else if (!Write || (Bits != UnitBits && !Update))
        {
            if (Indexed)
            {
                if (!AmlFieldAccess(Context, Region, 0, &Datum) || Datum.Kind != AmlInteger)
                    return 0;
                Word = Datum.Number;
            }
            else if (!AmlRegionAccess(Context, Region, Offset, Unit, 0, &Word))
                return 0;
        }
        else if (Update == 0x20)
            Word = UINT64_MAX >> (64 - UnitBits);
        AmlTransferBits(Bytes, Size, Position, Shift, Bits, Write, &Word);
        if (Write)
        {
            if (Region->Value.Kind == AmlBuffer)
                Region->Value.Bytes[Offset] = (uint8_t)Word;
            else if (Indexed)
            {
                Datum = AmlInt(Word);
                if (!AmlFieldAccess(Context, Region, 1, &Datum))
                    return 0;
            }
            else if (!AmlRegionAccess(Context, Region, Offset, Unit, 1, &Word))
                return 0;
        }
        Position += Bits;
        Offset += Unit;
        Shift = 0;
    }
    ASSERT(Position == Width);
    if (!Write && Value->Kind == AmlInteger)
        for (I = 0; I < Size; ++I)
            Value->Number |= (uint64_t)Integer[I] << (8 * I);
    return 1;
}

static unsigned
AmlMessageSize(const AML_NODE *Field)
{
    switch (Field->Value.Object->Space)
    {
        case 4: return 34;
        case 7: return 66;
        case 11: return 26;
        case AML_FIXED_SPACE: return 256;
    }
    ASSERT(Field->Value.Object->Space == 9);
    switch (Field->Attribute)
    {
        case 0x02: return 2;
        case 0x04: case 0x06: return 3;
        case 0x08: case 0x0c: return 4;
        case 0x0b: return Field->AccessLength + 2;
    }
    return 257;
}

static int
AmlBufferedField(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value)
{
    unsigned I, Space = Field->Value.Object->Space, Size = AmlMessageSize(Field), Length = 0;
    uint8_t *Bytes;

    ASSERT(Size != 0);
    if (!Context->Transfer)
    {
        Context->Error = AmlUnsupported;
        return 0;
    }
    if (Write && (Value->Kind == AmlBuffer || Value->Kind == AmlString) && Value->Bytes)
        Length = Value->Size;
    else if (Write && (Value->Kind != AmlInteger || Space != 9))
    {
        Context->Error = AmlInvalidArgType;
        return 0;
    }
    if (Length > Size)
        Size = Length;
    Bytes = AmlAllocate(Context, Size);
    if (!Bytes)
        return 0;
    if (Length)
        memcpy(Bytes, Value->Bytes, Length);
    for (I = 0; Write && Value->Kind == AmlInteger && I < Size && I < 8; ++I)
        Bytes[I] = (uint8_t)(Value->Number >> (8 * I));
    if (!Context->Transfer(Context, Field, Write, Bytes, Size))
        return 0;
    *Value = (AML_VALUE){AmlBuffer, Size, {.Bytes = Bytes}};
    return 1;
}

static AML_WAIT_RESULT AmlClaim(AML_CONTEXT *Context, AML_NODE *Object, unsigned Timeout);
static void AmlDrop(AML_CONTEXT *Context, AML_NODE *Object);

static int
AmlFieldAccess(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value)
{
    AML_NODE *Region = Field->Value.Object, *Lock = NULL;
    AML_VALUE Chunk;
    unsigned Width = Field->Value.Size, Size, Length, Offset, Timeout;
    int Success;

    ASSERT(Field->Value.Kind == AmlField);
    if (!Region || (Field->Flags & 0x60) == 0x60)
        return 0;
    if ((Field->Flags & AML_FIELD_REGION) && Region->Value.Kind != AmlRegion)
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (!Width)
    {
        if (Region->Value.Kind != AmlField && Field->Address > (uint64_t)Region->Value.Size * 8)
            return 0;
        if (!Write)
        {
            *Value = AmlInt(0);
            if (Field->Flags & AML_FIELD_BUFFER)
                Value->Kind = AmlBuffer;
        }
        return 1;
    }
    if (Region->Value.Kind == AmlRegion && Region->Space == 9 && Context->Transfer && !Context->Serial)
        return AmlBufferedField(Context, Field, Write, Value);
    if (Region->Value.Kind == AmlRegion && (Region->Space == 8 || Region->Space == 9))
        return AmlConnectedField(Context, Field, Write, Value);
    if (Region->Value.Kind == AmlRegion && (Region->Space == 4 || Region->Space == 7 || Region->Space == 11 ||
        (Region->Space == AML_FIXED_SPACE && Context->Transfer)))
        return AmlBufferedField(Context, Field, Write, Value);
    Timeout = Field->Flags & 0x10 ? UINT16_MAX : 0;
    if (!Timeout && Region->Value.Kind == AmlRegion && Context->RegionLock)
        Timeout = Context->RegionLock(Region);
    if (Timeout && AmlGlobalLock(Context)->Owner != Context)
    {
        Lock = AmlGlobalLock(Context);
        if (AmlClaim(Context, Lock, Timeout) != AmlWaitGranted)
            return 0;
    }
    if (!AmlEnter(Context))
    {
        if (Lock)
            AmlDrop(Context, Lock);
        return 0;
    }
    if (Write && (Value->Kind == AmlBuffer || Value->Kind == AmlString))
    {
        Success = (!Value->Size || Value->Bytes) && (Value->Kind != AmlString || Value->Size);
        Size = (Width - 1) / 8 + 1;
        Length = Value->Size - (Value->Kind == AmlString);
        Chunk.Kind = AmlBuffer;
        for (Offset = 0; Success && Offset < Length; Offset += Chunk.Size)
        {
            Chunk.Bytes = Value->Bytes + Offset;
            Chunk.Size = Length - Offset < Size ? Length - Offset : Size;
            Success = AmlFieldTransfer(Context, Field, 1, &Chunk);
        }
    }
    else
        Success = AmlFieldTransfer(Context, Field, Write, Value);
    if (Success && Write && Region->Value.Kind == AmlRegion && Region->Space == AML_CHANNEL_SPACE && Context->Complete)
        Success = Context->Complete(Context, Field);
    --Context->Depth;
    if (Lock)
        AmlDrop(Context, Lock);
    return Success;
}

static int
AmlTarget(AML_FRAME *Frame, AML_STREAM *Stream, AML_TARGET *Target)
{
    AML_NODE *Node;
    AML_VALUE Value;
    unsigned Op;

    memset(Target, 0, sizeof(*Target));
    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (!Op || (Op >= 0x60 && Op <= 0x6e))
    {
        Stream->At++;
        Target->Local = 1;
        if (Op)
            Target->Slot = &Frame->Slots[Op - 0x60];
        return 1;
    }
    if (Op == 0x88 || Op == 0x83)
    {
        if (Op == 0x83)
            ++Stream->At;
        if (!AmlTerm(Frame, Stream, &Value) || Value.Kind != AmlIndirect || Value.Target->ReadOnly)
            return 0;
        *Target = *Value.Target;
        Target->Indirect = 1;
        return 1;
    }
    Node = AmlName(Frame, Stream);
    if (!Node)
        return 0;
    Target->Node = Node;
    if (Node->Value.Kind == AmlField)
        Target->Field = Node;
    else if (Node->Value.Kind != AmlEmpty || Node == Frame->Context->Root)
    {
        Target->Slot = &Node->Value;
        Target->Fixed = Node->Value.Kind != AmlDdb && Node->Value.Kind != AmlIndirect;
        Target->Named = 1;
        Target->ReadOnly = (Node->Value.Kind > AmlPackage && Node->Value.Kind != AmlDdb && Node->Value.Kind != AmlIndirect) ||
                           (Node->Flags & AML_PREDEFINED) || Node == Frame->Context->Root;
        Target->Frame = AmlPrivateOwner(Frame, Node);
        Target->Local = Target->Frame != NULL;
        Target->Indirect = Target->Local && Target->Frame != Frame;
    }
    else
        return 0;
    return 1;
}

static int
AmlTargetAccessible(AML_CONTEXT *Context, const AML_TARGET *Target)
{
    ASSERT(Target != NULL);
    if (Target->Frame && Target->Frame->Context != Context)
    {
        Context->Error = AmlBusy;
        return 0;
    }
    return 1;
}

static int
AmlReadTarget(AML_CONTEXT *Context, const AML_TARGET *Target, AML_VALUE *Result)
{
    unsigned Depth = 0;

    for (;;)
    {
        if (!AmlTargetAccessible(Context, Target))
            return 0;
        if (!Target->Slot || Target->Slot->Kind != AmlIndirect)
            break;
        if (!Context->Budget || ++Depth > 64 || !Target->Slot->Target)
            return 0;
        --Context->Budget;
        Target = Target->Slot->Target;
    }
    if (Target->Expired)
    {
        *Result = (AML_VALUE){0};
        return 1;
    }
    if (Target->Field)
        return AmlFieldAccess(Context, Target->Field, 0, Result);
    if (Target->Byte)
    {
        *Result = AmlInt(*Target->Byte);
        return 1;
    }
    if (Target->Node && Target->Slot && (Target->Slot->Kind == AmlMethod || Target->Slot->Kind == AmlEvent ||
                                         Target->Slot->Kind == AmlMutex || Target->Slot->Kind == AmlRegion))
    {
        *Result = (AML_VALUE){AmlReference, 0, {.Object = Target->Node}};
        return 1;
    }
    if (!Target->Slot || Target->Slot->Kind == AmlEmpty)
        return 0;
    if (Target->Slot->Kind == AmlPending)
    {
        AML_NODE *Node = AmlLookup(Context, Target->Slot->Path);
        if (Context->Error == AmlNoMemory)
            return 0;
        Context->Error = AmlNoError;
        return Node && Node->Value.Kind != AmlEmpty ? AmlResolve(Context, Target->Slot, Result) :
                                                     AmlPackageName(Context, Target->Slot->Path, Result);
    }
    *Result = *Target->Slot;
    return 1;
}

static int
AmlCopyLocal(AML_CONTEXT *Context, AML_VALUE *Value)
{
    if (Value->Kind == AmlPackage && Value->Size)
        return AmlWalkPackage(Context, Value, AmlPackageCopy, NULL);
    return AmlCopyLeaf(Context, Value);
}

static int
AmlFollowTarget(AML_CONTEXT *Context, AML_TARGET *Target, int Fixed)
{
    unsigned Depth = 0;
    for (;;)
    {
        if (!AmlTargetAccessible(Context, Target))
            return 0;
        if (!Target->Slot || Target->Slot->Kind != AmlIndirect)
            return 1;
        if (!Context->Budget || ++Depth > 64 || !Target->Slot->Target)
            return 0;
        --Context->Budget;
        *Target = *Target->Slot->Target;
        Target->Indirect = 1;
        if (Fixed && Target->Slot && Target->Slot->Kind != AmlEmpty)
            Target->Fixed = 1;
    }
}

static int
AmlAllocationContains(AML_CONTEXT *Context, AML_TABLE *Table, const void *Address)
{
    AML_ALLOCATION *Block;
    for (Block = Table->Blocks; Block; Block = Block->Next)
    {
        if (!Context->Budget)
            return -1;
        --Context->Budget;
        if ((uintptr_t)Address - (uintptr_t)(Block + 1) < Block->Size)
            return 1;
    }
    return 0;
}

static int
AmlLocateValue(AML_CONTEXT *Context, const void *Address, AML_SAVED **Parent, AML_TABLE **Owner)
{
    AML_SAVED *Item;
    AML_TABLE *Table;
    int Found;

    ASSERT(Address != NULL);
    for (Item = Context->Tables->Saved; Item; Item = Item->Next)
    {
        Found = AmlAllocationContains(Context, &Item->Arena, Address);
        if (Found < 0)
            return 0;
        if (Found)
        {
            *Parent = Item;
            *Owner = Item->Owner;
            return 1;
        }
    }
    for (Table = Context->Tables->Active; Table; Table = Table->Next)
    {
        Found = AmlAllocationContains(Context, Table, Address);
        if (Found < 0)
            return 0;
        if (Found)
        {
            *Owner = Table;
            return 1;
        }
    }
    for (Table = Context->Tables->Retired; Table; Table = Table->Next)
        if (AmlAllocationContains(Context, Table, Address))
            return 0;
    return 1;
}

static void
AmlExpireTarget(AML_TARGET *Target)
{
    memset(Target, 0, sizeof(*Target));
    Target->Expired = 1;
}

static int
AmlPersist(AML_CONTEXT *Context, AML_TABLE *Arena, AML_VALUE *Value)
{
    AML_CONTEXT Copy = {0};
    int Success;

    ASSERT(Arena != NULL);
    Copy.Heap = Arena;
    Copy.Allocate = AmlTableAllocate;
    Copy.StackAvailable = Context->StackAvailable;
    Copy.Depth = Context->Depth;
    Copy.Budget = Context->Budget;
    Success = AmlCopyLocal(&Copy, Value);
    Context->Budget = Copy.Budget;
    if (Copy.Error == AmlNoMemory)
        Context->Error = AmlNoMemory;
    return Success;
}

static void
AmlDetachTarget(AML_CONTEXT *Context, AML_TARGET *Target)
{
    AML_TABLE *Arena;
    AML_NODE *Node;
    AML_VALUE Value;

    ASSERT(Target->Saved != NULL);
    Arena = &Target->Saved->Arena;
    if (!Target->Slot || (Target->Slot->Kind > AmlPackage && Target->Slot->Kind != AmlMethod))
    {
        AmlExpireTarget(Target);
        return;
    }
    Value = *Target->Slot;
    if (Value.Kind == AmlMethod)
        Value.Kind = AmlBuffer;
    Node = AmlTableAllocate(Arena, sizeof(*Node));
    if (!Node || !AmlPersist(Context, Arena, &Value))
    {
        AmlExpireTarget(Target);
        return;
    }
    memset(Node, 0, sizeof(*Node));
    if (Target->Node)
    {
        memcpy(Node->Name, Target->Node->Name, sizeof(Node->Name));
        Node->Parent = Context->Root;
        Node->Flags = Target->Node->Flags;
        Target->Node = Node;
    }
    Value.Kind = Target->Slot->Kind;
    Node->Value = Value;
    Target->Slot = &Node->Value;
    Target->Frame = NULL;
    Target->Next = NULL;
    Target->Local = Target->Indirect = 0;
}

static void
AmlEndFrame(AML_FRAME *Frame)
{
    AML_NODE *Node;

    ASSERT(Frame->Active);
    while (Frame->Expiring)
    {
        AML_TARGET *Target = Frame->Expiring;
        ASSERT(Target->Frame == Frame);
        Frame->Expiring = Target->Next;
        Target->Next = NULL;
        if (Target->Saved)
            AmlDetachTarget(Frame->Context, Target);
    }
    for (Node = Frame->Private; Node; Node = Node->Next)
        if (Node->Value.Kind == AmlRegion)
        {
            if (Frame->Context->Detach)
                Frame->Context->Detach(Frame->Context, Node);
            Node->Value.Kind = AmlEmpty;
        }
    Frame->Active = 0;
}

static int
AmlSaveValue(AML_CONTEXT *Context, AML_VALUE *Slot, AML_VALUE *Data)
{
    AML_VALUE Value = *Data;
    AML_TABLES *Tables = Context->Tables;
    AML_CONTEXT Copy = {0};
    AML_SAVED *Item;
    AML_TABLE *Owner = NULL;
    AML_TARGET *Target;
    const void *Address;

    ASSERT(!Context->Loading);
    ASSERT(Slot != NULL);
    if (Value.Kind == AmlInteger || Value.Kind == AmlEmpty || Value.Kind == AmlDdb ||
        (!Value.Size && (Value.Kind == AmlBuffer || Value.Kind == AmlPackage)))
    {
        if (Value.Kind != AmlInteger && Value.Kind != AmlDdb)
            Value.Number = 0;
        *Data = Value;
        return 1;
    }
    if (Value.Kind != AmlBuffer && Value.Kind != AmlString && Value.Kind != AmlPackage &&
        Value.Kind != AmlIndirect && Value.Kind != AmlMethod)
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Tables)
    {
        if (!Tables->Allocate || !Tables->Free || Tables->Bytes > AML_TABLE_LIMIT - sizeof(*Item) ||
            !(Item = Tables->Allocate(sizeof(*Item))))
        {
            Context->Error = AmlNoMemory;
            return 0;
        }
        memset(Item, 0, sizeof(*Item));
        Item->Arena.Tables = Tables;
        Item->Arena.Bytes = sizeof(*Item);
        Tables->Bytes += sizeof(*Item);
        if (!AmlLocateValue(Context, Slot, &Item->Parent, &Item->Owner))
            goto Fail;
        Copy.Heap = &Item->Arena;
        Copy.Allocate = AmlTableAllocate;
        Copy.Loading = &Item->Arena;
        Copy.Origin = Context;
        Copy.Keeper = Item->Owner;
        Copy.StackAvailable = Context->StackAvailable;
        Copy.Depth = Context->Depth;
    }
    else
    {
        Item = NULL;
        Copy = *Context;
        ++Context->Escapes;
    }
    if (Value.Kind == AmlMethod)
    {
        uint8_t *Body = AmlAllocate(&Copy, Value.Size ? Value.Size : 1);
        if (!Body)
            goto Fail;
        if (Value.Size)
            memcpy(Body, Value.Bytes, Value.Size);
        Value.Bytes = Body;
    }
    else if (Value.Kind == AmlIndirect)
    {
        Target = AmlAllocate(&Copy, sizeof(*Target));
        if (!Target)
            goto Fail;
        *Target = *Value.Target;
        Target->Next = NULL;
        Target->Saved = Item;
        Value.Target = Target;
        Address = Target->Field ? (const void *)Target->Field : Target->Byte ? (const void *)Target->Byte : (const void *)Target->Slot;
        if (Address && Target->Frame)
        {
            if (Target->Frame->Active)
            {
                Target->Next = Target->Frame->Expiring;
                Target->Frame->Expiring = Target;
                ++Context->Escapes;
            }
            else if (Item)
                AmlDetachTarget(Context, Target);
            else
                ++Context->Escapes;
        }
        else if (Address && Item)
        {
            if ((Context->Temporary && Context->Temporary(Context->Heap, Address)) ||
                !AmlLocateValue(Context, Address, &Item->Source, &Owner) || (Owner && Owner != Item->Owner))
                goto Fail;
        }
    }
    else
    {
        int Ok;
        Copy.Budget = Context->Budget;
        Ok = AmlCopyLocal(&Copy, &Value);
        Context->Budget = Copy.Budget;
        if (!Ok)
            goto Fail;
    }
    if (Item)
    {
        Item->Slot = Slot;
        Item->Value = Value;
        Item->Next = Tables->Saved;
        Tables->Saved = Item;
    }
    *Data = Value;
    return 1;

Fail:
    if (Item)
    {
        if (Item->Arena.Failed)
            Context->Error = AmlNoMemory;
        AmlFreeTable(&Item->Arena);
    }
    return 0;
}

static int
AmlStoreData(AML_VALUE *Slot, uint8_t *Byte, const AML_VALUE *Value)
{
    uint8_t Integer[8];
    const uint8_t *Data;
    unsigned Length, I, Capacity;

    ASSERT(Byte || Slot);
    if (Value->Kind == AmlInteger)
    {
        for (I = 0; I < sizeof(Integer); ++I)
            Integer[I] = (uint8_t)(Value->Number >> (8 * I));
        Data = Integer;
        Length = sizeof(Integer);
    }
    else if (Value->Kind == AmlString || Value->Kind == AmlBuffer)
    {
        Data = Value->Bytes;
        Length = Value->Size;
        if (Length && !Data)
            return 0;
    }
    else
        return 0;

    if (Byte)
    {
        if (Value->Kind == AmlInteger)
            *Byte = Integer[0];
        else if (Length > (unsigned)(Value->Kind == AmlString))
            *Byte = Data[Length - 1 - (Value->Kind == AmlString)];
    }
    else if (Slot->Kind == AmlInteger)
    {
        uint64_t Number = 0;
        for (I = 0; I < Length && I < sizeof(Number); ++I)
            Number |= (uint64_t)Data[I] << (8 * I);
        Slot->Number = Number;
    }
    else if (Slot->Kind == AmlString || Slot->Kind == AmlBuffer)
    {
        if ((!Slot->Size && Slot->Kind == AmlString) || (Slot->Size && !Slot->Bytes))
            return 0;
        Capacity = Slot->Size - (Slot->Kind == AmlString);
        if (Length > Capacity)
            Length = Capacity;
        if (Length)
            memmove(Slot->Bytes, Data, Length);
        if (Length < Slot->Size)
            memset(Slot->Bytes + Length, 0, Slot->Size - Length);
    }
    else
        return 0;
    return 1;
}

static int
AmlChangeSpace(AML_CONTEXT *Context, AML_NODE *Scope, unsigned Space, int Available, int Nested)
{
    AML_NODE *Method, *Region;
    AML_VALUE Args[2], Result;
    int Found = 0, Calls, Success;

    ASSERT(Context != NULL);
    ASSERT(Scope != NULL);
    ASSERT(Available == 0 || Available == 1);
    if (Space < 2)
        return 1;
    Method = AmlChild(Scope, "_REG");
    for (Region = Scope->Child; Region; Region = Region->Next)
    {
        if (Region->Space != Space || Region->Value.Kind != AmlRegion)
            continue;
        if (Region->Owner)
            return 0;
        if (Region->Registered != Available)
            ++Found;
    }
    if (!Found || (Available && !Method))
        return 1;

    for (Region = Scope->Child; Region; Region = Region->Next)
    {
        if (Region->Space == Space && Region->Value.Kind == AmlRegion)
        {
            Region->Registered = 0;
            Region->Owner = Context;
        }
    }
    Args[0] = AmlInt(Space);
    Args[1] = AmlInt(Available);
    Success = 1;
    for (Calls = Method ? (Space == AML_TABLE_SPACE ? Found : 1) : 0; Success && Calls; --Calls)
        Success = Nested ? AmlCall(Context, Method, Args, 2, &Result) : AmlEvaluate(Context, Method, Args, 2, &Result);
    for (Region = Scope->Child; Region; Region = Region->Next)
    {
        if (Region->Space != Space || Region->Owner != Context)
            continue;
        Region->Owner = NULL;
        Region->Registered = Available && Success && Region->Value.Kind == AmlRegion;
        if (Region->Value.Kind != AmlRegion)
            Region->Space = 0;
    }
    return Success;
}

static int
AmlConnectRegion(AML_CONTEXT *Context, AML_NODE *Region)
{
    AML_NODE *Method;
    AML_VALUE Args[2], Result;

    ASSERT(Region->Value.Kind == AmlRegion);
    if (Region->Space < 2 || Region->Registered ||
        (Region->Space != AML_TABLE_SPACE && (!Context->Available || !Context->Available(Region, Region->Space))))
        return 1;
    if (Region->Table && Region->Space != AML_TABLE_SPACE)
        return AmlChangeSpace(Context, Region->Parent, Region->Space, 1, 1);
    Method = AmlScopedChild(Context, Region->Parent, "_REG");
    if (!Method || Method->Value.Kind != AmlMethod)
        return 1;
    Args[0] = AmlInt(Region->Space);
    Args[1] = AmlInt(1);
    return AmlCall(Context, Method, Args, 2, &Result);
}

int
AmlRegisterSpace(AML_CONTEXT *Context, AML_NODE *Scope, unsigned Space, int Available)
{
    ASSERT(!Context->Depth);
    return AmlChangeSpace(Context, Scope, Space, Available, 0);
}

static int
AmlDetachRegion(AML_CONTEXT *Context, AML_NODE *Region)
{
    AML_NODE *Other;

    ASSERT(Region->Registered);
    ASSERT(Region->Value.Kind == AmlRegion);
    ASSERT(!Region->Owner);
    for (Other = Region->Parent->Child; Other; Other = Other->Next)
    {
        if (Other != Region && Other->Registered && Other->Space == Region->Space)
        {
            Region->Registered = 0;
            return 1;
        }
    }
    if (AmlChangeSpace(Context, Region->Parent, Region->Space, 0, 1))
        return 1;
    Region->Registered = Region->Value.Kind == AmlRegion;
    return 0;
}

static uint64_t AmlVisit;

static int
AmlAcyclic(AML_CONTEXT *Context, const AML_VALUE *Value, const AML_VALUE *Slot)
{
    AML_VALUE Package;
    int Success = 1;

    if (Value->Kind == AmlIndirect && Value != Slot)
    {
        if (Value->Target->Visit == AmlVisit)
            return 1;
        Value->Target->Visit = AmlVisit;
    }

    if (Value == Slot || !AmlEnter(Context))
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Value->Kind == AmlIndirect && Value->Target->Slot && !Value->Target->Byte)
        Success = AmlAcyclic(Context, Value->Target->Slot, Slot);
    else if (Value->Kind == AmlPackage && Value->Size)
    {
        Package = *Value;
        Success = AmlWalkPackage(Context, &Package, AmlPackageCheck, Slot);
    }
    --Context->Depth;
    return Success;
}

static int
AmlWrite(AML_CONTEXT *Context, const AML_TARGET *Target, AML_VALUE Value)
{
    if (Target->ReadOnly || (Context->Loading && !Target->Local) || !AmlTargetAccessible(Context, Target))
        return 0;
    if (Target->Expired)
        return 1;
    if (Target->Field)
        return AmlFieldAccess(Context, Target->Field, 1, &Value);
    if ((Target->Fixed || Target->Byte) && (Value.Kind == AmlDdb || Value.Kind == AmlIndirect))
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Target->Byte || (Target->Fixed &&
        !(Target->Named && Value.Kind == Target->Slot->Kind &&
          (Value.Kind == AmlString || (Value.Kind == AmlBuffer && !Target->Slot->Size)))))
        return AmlStoreData(Target->Slot, Target->Byte, &Value);
    if (Target->Slot)
    {
        if (Value.Kind == AmlIndirect && (!AmlTargetAccessible(Context, Value.Target) || Value.Target->Slot == Target->Slot))
            return 0;
        if (!Target->Local && !(Context->Temporary && Context->Temporary(Context->Heap, Target->Slot)))
        {
            if (!AmlSaveValue(Context, Target->Slot, &Value))
                return 0;
        }
        else
        {
            if (!AmlCopyLocal(Context, &Value))
                return 0;
            if (Value.Kind != AmlInteger && Value.Kind != AmlEmpty)
            {
                if (Target->Indirect)
                    ++Context->Escapes;
                else if (Context->Frame)
                    Context->Frame->Retained = 1;
            }
        }
        if (Target->Node && Target->Node->Registered && !AmlDetachRegion(Context, Target->Node))
            return 0;
        if (Target->Node && Target->Node->Value.Kind == AmlRegion && Context->Detach)
            Context->Detach(Context, Target->Node);
        ++AmlVisit;
        if ((Value.Kind == AmlIndirect || Value.Kind == AmlPackage) && !AmlAcyclic(Context, &Value, Target->Slot))
            return 0;
        *Target->Slot = Value;
    }
    return 1;
}

static int
AmlReuseLocal(AML_CONTEXT *Context, AML_VALUE *Slot, const AML_VALUE *Value)
{
    unsigned I;

    ASSERT(Slot != NULL);
    if (!Value->Size || Slot->Kind != Value->Kind || Slot->Size != Value->Size)
        return 0;
    if (Value->Kind == AmlBuffer && Slot->Bytes && Value->Bytes)
    {
        memmove(Slot->Bytes, Value->Bytes, Value->Size);
        return 1;
    }
    if (Value->Kind != AmlPackage || !Slot->Items || !Value->Items || Value->Size > Context->Budget)
        return 0;
    for (I = 0; I < Value->Size; ++I)
        if (Value->Items[I].Kind != AmlInteger && Value->Items[I].Kind != AmlEmpty)
            return 0;
    Context->Budget -= Value->Size;
    memmove(Slot->Items, Value->Items, Value->Size * sizeof(*Value->Items));
    return 1;
}

static int
AmlObjectKind(AML_KIND Kind)
{
    return Kind == AmlEvent || Kind == AmlMutex || Kind == AmlRegion || Kind == AmlDevice ||
           Kind == AmlPower || Kind == AmlProcessor || Kind == AmlThermal;
}

static int
AmlCopyObject(AML_CONTEXT *Context, const AML_TARGET *Target, const AML_NODE *Source)
{
    AML_NODE *Node = Target->Node;

    ASSERT(AmlObjectKind(Source->Value.Kind));
    if (Node == Source)
        return 1;
    if (!AmlWrite(Context, Target, AmlInt(0)))
        return 0;
    ASSERT(!Node->Registered);
    ASSERT(!Node->Owner);
    Node->Space = Source->Value.Kind == AmlRegion ? Source->Space : 0;
    Node->Address = Source->Address;
    Node->Value = Source->Value;
    if (Node->Value.Kind == AmlEvent)
        Node->Value.Number = 0;
    return 1;
}

static int
AmlLocalTarget(const AML_TARGET *Target)
{
    return Target->Frame && !Target->Node && !Target->Index &&
           (uintptr_t)Target->Slot - (uintptr_t)Target->Frame->Slots < sizeof(Target->Frame->Slots);
}

static int
AmlStoreValue(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value, int Copy)
{
    AML_TARGET Target;
    const uint8_t *Start = Stream->At;
    int Local, Argument, Element, Rebind;
    if (Stream->End - Stream->At >= 2 && Stream->At[0] == 0x5b && Stream->At[1] == 0x31)
    {
        Stream->At += 2;
        if (Frame->Context->Debug)
            Frame->Context->Debug(Frame->Context, Value);
        return 1;
    }
    if (!AmlTarget(Frame, Stream, &Target))
        return 0;
    Local = *Start >= 0x60 && *Start <= 0x67;
    Argument = *Start >= 0x68 && *Start <= 0x6e;
    Element = Target.Node && Target.Slot && Target.Slot->Kind == AmlIndirect &&
              Target.Slot->Target->Index && Target.Slot->Target->Slot;
    if (Element && !Copy)
    {
        Frame->Context->Error = AmlInvalidTargetType;
        return 0;
    }
    Rebind = Local && Target.Slot->Kind == AmlIndirect && Value->Kind == AmlIndirect;
    if (Local && Target.Slot->Kind == AmlIndirect && !Rebind)
    {
        AML_TARGET Final = Target;
        if (!AmlFollowTarget(Frame->Context, &Final, 0))
            return 0;
        Rebind = Final.Node || (Final.Index && !Final.Byte) ||
                 Target.Slot->Target->Frame != Frame ||
                 (AmlLocalTarget(Target.Slot->Target) && Target.Slot->Target->Slot->Kind == AmlIndirect &&
                  Target.Slot->Target->Slot - Target.Slot->Target->Frame->Slots < 8);
    }
    if (!Rebind && !(Copy && (Local || Element)) && !(*Start == 0x88 && Target.Slot && Value->Kind == AmlIndirect) && !AmlFollowTarget(Frame->Context, &Target, Local || Target.Index))
        return 0;
    if (Local && Target.Slot == &Frame->Slots[*Start - 0x60] && AmlReuseLocal(Frame->Context, Target.Slot, Value))
    {
        ASSERT(!Target.ReadOnly);
        ASSERT(Target.Local);
        ASSERT(Frame->Initialized & (1u << (*Start - 0x60)));
        return 1;
    }
    if (Copy && Target.Node && Target.ReadOnly &&
        ((Target.Node->Flags & AML_PREDEFINED) || Target.Node == Frame->Context->Root))
    {
        AML_NODE *Node = Target.Node;
        if (Node == AmlGlobalLock(Frame->Context))
        {
            for (Node = Frame->Context->Root->Child; memcmp(Node->Name, "_GL_", 4); Node = Node->Next)
                ASSERT(Node->Next != NULL);
            Target.Node = Node;
            Target.Slot = &Node->Value;
        }
        Node->Flags = 0;
        Target.ReadOnly = 0;
    }
    if (Target.ReadOnly && Target.Node && !(Target.Node->Flags & AML_PREDEFINED))
    {
        AML_KIND Kind = Target.Node->Value.Kind;
        int Data = Value->Kind != AmlReference && (Kind == AmlMutex || Kind == AmlEvent);
        if (Copy && (Data || !Target.Node->Pins) && !Target.Node->Binding && !Target.Node->PowerUsers &&
            (Data || !Target.Node->Owner || ((Kind == AmlRegion || Kind == AmlMethod) && Target.Node->Owner == Frame->Context)) &&
            (Kind == AmlMethod || AmlObjectKind(Kind)))
            Target.ReadOnly = 0;
        else if (Argument || Local)
            Frame->Context->Error = AmlInvalidObjectType;
    }
    if ((Copy || Argument) && Target.Node)
        Target.Fixed = 0;
    if (Target.Field && !Frame->Context->Loading)
        return AmlFieldAccess(Frame->Context, Target.Field, 1, Value);
    if (Copy && Target.Node && Value->Kind == AmlReference && (Target.Node->Owner || Target.Node->Pins) &&
        Target.Node->Value.Kind != AmlMethod && Target.Node->Value.Kind != AmlRegion)
    {
        Frame->Context->Error = AmlBusy;
        return 0;
    }
    if (Copy && Target.Node && Value->Kind == AmlReference && Value->Object && AmlObjectKind(Value->Object->Value.Kind))
        return AmlCopyObject(Frame->Context, &Target, Value->Object);
    if (Copy && Target.Node && Value->Kind == AmlReference && Value->Object &&
        Value->Object->Value.Kind == AmlMethod && !(Value->Object->Flags & AML_PREDEFINED))
    {
        unsigned Flags = Value->Object->Flags;
        if (!AmlWrite(Frame->Context, &Target, Value->Object->Value))
            return 0;
        Target.Node->Flags = Flags;
        return 1;
    }
    if (Target.Argument && Target.Local && Value->Kind == AmlIndirect && Value->Target->Frame == Frame)
    {
        AML_TARGET *Alias = AmlAllocate(Frame->Context, sizeof(*Alias));
        if (!Alias)
            return 0;
        *Alias = *Value->Target;
        Alias->Next = Frame->Expiring;
        Frame->Expiring = Alias;
        Value->Target = Alias;
    }
    if (!AmlWrite(Frame->Context, &Target, *Value))
        return 0;
    if (*Start >= 0x60 && *Start <= 0x6e)
        Frame->Initialized |= 1u << (*Start - 0x60);
    return 1;
}

static int
AmlStore(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE Value)
{
    return AmlStoreValue(Frame, Stream, &Value, 0);
}

static int
AmlRefOf(AML_FRAME *Frame, AML_STREAM *Stream, int Conditional, AML_VALUE *Result)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_PATH Path;
    AML_NODE *Node;
    AML_VALUE Reference = {AmlIndirect, 0, {0}};
    AML_TARGET *Target;
    unsigned Op;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    Target = AmlAllocate(Context, sizeof(*Target));
    if (!Target)
        return 0;
    Reference.Target = Target;
    if (Op >= 0x60 && Op <= 0x6e)
    {
        ++Stream->At;
        Target->Local = 1;
        Target->Slot = Frame->Slots + (Op - 0x60);
        Target->Frame = Frame;
    }
    else if (Op == 0x88 || Op == 0x83)
    {
        if (!AmlTarget(Frame, Stream, Target))
            return 0;
    }
    else
    {
        if (!AmlParsePath(Frame, Stream, &Path, 0) || !Path.Count)
            return 0;
        Node = AmlLookup(Context, &Path);
        if (!Node || Node->Value.Kind == AmlEmpty)
        {
            AML_TARGET Unused;
            *Result = AmlInt(0);
            return Conditional && AmlTarget(Frame, Stream, &Unused);
        }
        Target->Node = Node;
        Target->Frame = AmlPrivateOwner(Frame, Node);
        if (Target->Frame)
        {
            Target->Local = 1;
            Target->Next = Target->Frame->Expiring;
            Target->Frame->Expiring = Target;
            if (Target->Frame != Frame)
                ++Context->Escapes;
        }
        if (Node->Value.Kind == AmlField)
            Target->Field = Node;
        else
        {
            Target->Slot = &Node->Value;
            Target->ReadOnly = (Node->Value.Kind > AmlPackage && Node->Value.Kind != AmlIndirect) ||
                               (Node->Flags & AML_PREDEFINED);
            Target->Fixed = 1;
        }
    }
    if (!Conditional)
    {
        *Result = Reference;
        return 1;
    }
    *Result = AmlInt(UINT64_MAX);
    return AmlStore(Frame, Stream, Reference);
}

static int
AmlIndex(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    AML_VALUE Source;
    AML_TARGET *Target;
    uint64_t Index;
    unsigned Op;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (!AmlTerm(Frame, Stream, &Source) ||
        (Source.Kind == AmlIndirect && !AmlReadTarget(Frame->Context, Source.Target, &Source)) ||
        !AmlNumber(Frame, Stream, &Index))
        return 0;
    if (Source.Kind != AmlPackage && Source.Kind != AmlBuffer && Source.Kind != AmlString)
    {
        Frame->Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Index >= Source.Size)
        return 0;
    Target = AmlAllocate(Frame->Context, sizeof(*Target));
    if (!Target)
        return 0;
    if (Source.Kind == AmlPackage)
    {
        Target->Slot = Source.Items + Index;
        Target->Local = Frame->Context->Temporary ? Frame->Context->Temporary(Frame->Context->Heap, Target->Slot) :
                        Op >= 0x60 && Op <= 0x6e;
    }
    else
    {
        Target->Byte = Source.Bytes + Index;
        Target->Local = Frame->Context->Temporary ? Frame->Context->Temporary(Frame->Context->Heap, Target->Byte) :
                        Op >= 0x60 && Op <= 0x6e;
        Target->ReadOnly = Source.Kind == AmlString && Index + 1 == Source.Size;
    }
    Target->Index = 1;
    Target->Argument = Op >= 0x68 && Op <= 0x6e;
    if (Target->Local)
        Target->Frame = Frame;
    Value->Kind = AmlIndirect;
    Value->Size = 0;
    Value->Target = Target;
    return AmlStore(Frame, Stream, *Value);
}

static int
AmlObjectType(AML_FRAME *Frame, AML_STREAM *Stream, uint64_t *Type)
{
    const AML_VALUE *Value;
    AML_VALUE Operand;
    AML_NODE *Node = NULL;
    unsigned Op;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (Op >= 0x60 && Op <= 0x6e)
    {
        Stream->At++;
        Value = &Frame->Slots[Op - 0x60];
    }
    else if (Op == 0x88 || Op == 0x71 || Op == 0x83 || Op == 0x12 || Op == 0x13 || Op == 0x11 || Op == 0x0d)
    {
        if (!AmlTerm(Frame, Stream, &Operand))
            return 0;
        Value = &Operand;
    }
    else if (Stream->End - Stream->At >= 2 && Op == 0x5b && Stream->At[1] == 0x31)
    {
        Stream->At += 2;
        *Type = 16;
        return 1;
    }
    else
    {
        Node = AmlName(Frame, Stream);
        if (!Node)
            return 0;
        Value = &Node->Value;
    }
    while (Value->Kind == AmlIndirect)
    {
        const AML_TARGET *Target = Value->Target;
        if (!Frame->Context->Budget || !AmlTargetAccessible(Frame->Context, Target))
            return 0;
        --Frame->Context->Budget;
        if (Target->Expired)
        {
            *Type = 0;
            return 1;
        }
        if (Target->Byte)
        {
            *Type = 14;
            return 1;
        }
        Node = Target->Field ? Target->Field : Target->Node;
        Value = Target->Field ? &Target->Field->Value : Target->Slot;
        if (!Value)
            return 0;
    }
    if (Value->Kind == AmlPending)
    {
        AML_NODE *Named = AmlLookup(Frame->Context, Value->Path);
        if (Frame->Context->Error == AmlNoMemory)
            return 0;
        Frame->Context->Error = AmlNoError;
        if (Named && Named->Value.Kind != AmlEmpty)
        {
            Node = Named;
            Value = &Node->Value;
        }
    }
    if (Value->Kind == AmlReference && Value->Object)
    {
        Node = Value->Object;
        Value = &Node->Value;
    }
    switch (Value->Kind)
    {
        case AmlScope:
        case AmlEmpty:     *Type = 0; break;
        case AmlInteger:   *Type = 1; break;
        case AmlPending:
        case AmlString:    *Type = 2; break;
        case AmlBuffer:    *Type = 3; break;
        case AmlPackage:   *Type = 4; break;
        case AmlField:
            ASSERT(Value->Object != NULL);
            *Type = Node && !(Node->Flags & AML_FIELD_REGION) && Value->Object->Value.Kind == AmlBuffer ? 14 : 5;
            break;
        case AmlDevice:    *Type = 6; break;
        case AmlEvent:     *Type = 7; break;
        case AmlMethod:    *Type = 8; break;
        case AmlMutex:     *Type = 9; break;
        case AmlRegion:    *Type = 10; break;
        case AmlPower:     *Type = 11; break;
        case AmlProcessor: *Type = 12; break;
        case AmlThermal:   *Type = 13; break;
        case AmlDdb:       *Type = 15; break;
        default: return 0;
    }
    return 1;
}

static int
AmlToBuffer(AML_CONTEXT *Context, const AML_VALUE *Source, AML_VALUE *Result)
{
    unsigned I;

    if (Source->Kind == AmlBuffer)
    {
        *Result = *Source;
        return 1;
    }
    if (Source->Kind != AmlInteger && Source->Kind != AmlString)
    {
        Context->Error = Source->Kind == AmlEmpty ? AmlInvalidObjectType : AmlInvalidArgType;
        return 0;
    }
    if (Source->Kind == AmlString && (!Source->Size || !Source->Bytes || Source->Bytes[Source->Size - 1]))
        return 0;
    Result->Kind = AmlBuffer;
    Result->Size = Source->Kind == AmlInteger ? sizeof(Source->Number) : Source->Size;
    Result->Bytes = AmlAllocate(Context, Result->Size);
    if (!Result->Bytes)
        return 0;
    if (Source->Kind == AmlInteger)
    {
        for (I = 0; I < sizeof(Source->Number); ++I)
            Result->Bytes[I] = (uint8_t)(Source->Number >> (8 * I));
    }
    else
    {
        ASSERT(Result->Size != 0);
        memcpy(Result->Bytes, Source->Bytes, Result->Size);
    }
    return 1;
}

static int
AmlToString(AML_CONTEXT *Context, const AML_VALUE *Source, uint64_t Length, AML_VALUE *Result)
{
    AML_VALUE Buffer;
    uint32_t Count;
    const uint8_t *End;

    if (!AmlToBuffer(Context, Source, &Buffer) || (Buffer.Size && !Buffer.Bytes))
        return 0;
    Source = &Buffer;
    Count = Length < Source->Size ? (uint32_t)Length : Source->Size;
    End = Count ? memchr(Source->Bytes, 0, Count) : NULL;
    if (End)
        Count = (uint32_t)(End - Source->Bytes);
    ASSERT(Count <= Source->Size);
    Result->Kind = AmlString;
    Result->Size = Count + 1;
    Result->Bytes = AmlAllocate(Context, Result->Size);
    if (!Result->Bytes)
        return 0;
    if (Count)
        memcpy(Result->Bytes, Source->Bytes, Count);
    ASSERT(!Result->Bytes[Count]);
    return 1;
}

static int
AmlToInteger(const AML_VALUE *Source, uint64_t *Number, int Prefix)
{
    uint64_t Result = 0;
    unsigned I = 0, Base = 10, Digit, End, Start;
    int Negative = 0;

    if (Source->Kind == AmlInteger)
    {
        *Number = Source->Number;
        return 1;
    }
    if (Source->Kind == AmlBuffer)
    {
        AML_STREAM Bytes;
        if (!Source->Size)
        {
            *Number = 0;
            return !Prefix;
        }
        Bytes.At = Source->Bytes;
        Bytes.End = Bytes.At + Source->Size;
        return AmlRead(&Bytes, Source->Size < 8 ? Source->Size : 8, Number);
    }
    if (Source->Kind != AmlString || !Source->Size || !Source->Bytes || Source->Bytes[Source->Size - 1])
        return 0;
    End = Source->Size - 1;
    if (!Prefix)
    {
        while (I < End && (Source->Bytes[I] == ' ' || (Source->Bytes[I] >= '\t' && Source->Bytes[I] <= '\r')))
            ++I;
        if (I < End && (Source->Bytes[I] == '-' || Source->Bytes[I] == '+'))
            Negative = Source->Bytes[I++] == '-';
    }
    if (I < End && Source->Bytes[I] == '0' && (Source->Bytes[I + 1] == 'x' || Source->Bytes[I + 1] == 'X'))
    {
        I += 2;
        Base = 16;
    }
    else if (!Prefix && I < End && Source->Bytes[I] == '0')
        Base = 8;
    Start = I;
    for (; I < End; ++I)
    {
        unsigned Ch = Source->Bytes[I];
        if (Ch >= '0' && Ch <= '9')
            Digit = Ch - '0';
        else if (Base == 16 && Ch >= 'a' && Ch <= 'f')
            Digit = Ch - 'a' + 10;
        else if (Base == 16 && Ch >= 'A' && Ch <= 'F')
            Digit = Ch - 'A' + 10;
        else
            break;
        if (Digit >= Base)
            break;
        if (Result > (UINT64_MAX - Digit) / Base)
        {
            *Number = UINT64_MAX;
            return !Prefix;
        }
        Result = Result * Base + Digit;
    }
    *Number = Negative ? 0 - Result : Result;
    return !Prefix || I != Start;
}

static int
AmlFormatNumber(AML_CONTEXT *Context, const AML_VALUE *Source, unsigned Base, AML_VALUE *Result)
{
    static const char Digits[] = "0123456789ABCDEF";
    unsigned Count, I, Capacity, Used = 0;
    uint8_t *Bytes;

    ASSERT(Base == 10 || Base == 16);
    if (Source->Kind == AmlString)
    {
        *Result = *Source;
        return 1;
    }
    if (Source->Kind == AmlInteger)
    {
        Count = 1;
        Capacity = 21;
    }
    else if (Source->Kind == AmlBuffer && Source->Size <= 0x100000)
    {
        Count = Source->Size;
        Capacity = Count * (Base == 16 ? 5 : 4) + 1;
    }
    else
        return 0;
    Bytes = AmlAllocate(Context, Capacity);
    if (!Bytes)
        return 0;
    for (I = 0; I < Count; ++I)
    {
        uint64_t Number = Source->Kind == AmlInteger ? Source->Number : Source->Bytes[I];
        uint8_t Reverse[20];
        unsigned Length = 0;

        if (I)
            Bytes[Used++] = ',';
        if (Base == 16)
        {
            Bytes[Used++] = '0';
            Bytes[Used++] = 'x';
            if (Source->Kind == AmlBuffer && Number < 16)
                Bytes[Used++] = '0';
        }
        do
        {
            ASSERT(Length < sizeof(Reverse));
            Reverse[Length++] = Digits[Number % Base];
            Number /= Base;
        } while (Number);
        ASSERT(Used + Length < Capacity);
        while (Length)
            Bytes[Used++] = Reverse[--Length];
    }
    Bytes[Used++] = 0;
    Result->Kind = AmlString;
    Result->Size = Used;
    Result->Bytes = Bytes;
    return 1;
}

static int
AmlConvert(AML_CONTEXT *Context, const AML_VALUE *Source, AML_KIND Kind, AML_VALUE *Result)
{
    static const char Hex[] = "0123456789ABCDEF";
    AML_VALUE Value = *Source;
    unsigned I, Count;
    uint8_t *Bytes;

    ASSERT(Kind == AmlInteger || Kind == AmlString || Kind == AmlBuffer);
    if (Kind == AmlBuffer)
        return AmlToBuffer(Context, &Value, Result);
    if (Kind == AmlInteger)
    {
        Value.Number = 0;
        if (Source->Kind == AmlBuffer)
        {
            for (I = 0; I < Source->Size && I < 8; ++I)
                Value.Number |= (uint64_t)Source->Bytes[I] << (8 * I);
        }
        else if (Source->Kind == AmlString)
        {
            for (I = 0; I + 1 < Source->Size; ++I)
            {
                unsigned Ch = Source->Bytes[I];
                if (Ch >= '0' && Ch <= '9')
                    Ch -= '0';
                else if ((Ch | 32) >= 'a' && (Ch | 32) <= 'f')
                    Ch = (Ch | 32) - 'a' + 10;
                else
                    break;
                if (Value.Number >> 60)
                    break;
                Value.Number = (Value.Number << 4) | Ch;
            }
        }
        else if (Source->Kind != AmlInteger)
            goto Invalid;
        else
            Value.Number = Source->Number;
        *Result = AmlInt(Value.Number);
        return 1;
    }
    if (Source->Kind == AmlString)
    {
        *Result = *Source;
        return 1;
    }
    if (Source->Kind == AmlInteger)
        Count = 8;
    else if (Source->Kind == AmlBuffer && Source->Size <= 0x100000)
        Count = Source->Size;
    else
        goto Invalid;
    Bytes = AmlAllocate(Context, (size_t)Count * 3 + 1);
    if (!Bytes)
        return 0;
    Result->Kind = AmlString;
    Result->Bytes = Bytes;
    for (I = 0; I < Count; ++I)
    {
        uint8_t Byte = Value.Kind == AmlInteger ? (uint8_t)(Value.Number >> (56 - 8 * I)) : Value.Bytes[I];
        if (I && Value.Kind == AmlBuffer)
            *Bytes++ = ' ';
        *Bytes++ = Hex[Byte >> 4];
        *Bytes++ = Hex[Byte & 15];
    }
    ASSERT(!*Bytes);
    Result->Size = (uint32_t)(Bytes - Result->Bytes) + 1;
    return 1;

Invalid:
    Context->Error = AmlInvalidArgType;
    return 0;
}

static int
AmlResourceLength(const AML_VALUE *Value, unsigned *Length)
{
    unsigned I = 0, Size;
    uint8_t Tag;

    if (Value->Kind != AmlBuffer)
        return 0;
    while (I < Value->Size)
    {
        Tag = Value->Bytes[I++];
        if (Tag == 0x79)
        {
            if (I == Value->Size)
                return 0;
            *Length = I - 1;
            return 1;
        }
        Size = Tag & 7;
        if (Tag & 0x80)
        {
            if (Value->Size - I < 2)
                return 0;
            Size = AmlWord(Value->Bytes + I);
            I += 2;
        }
        if (Size > Value->Size - I)
            return 0;
        I += Size;
    }
    return 0;
}

static int
AmlConcatenate(AML_CONTEXT *Context, AML_VALUE Left, AML_VALUE Right, int Resources, AML_VALUE *Value)
{
    static const char Hex[] = "0123456789abcdef";
    unsigned First, Second, End;
    uint8_t Digits[16];
    uint64_t Number;
    uint8_t *Bytes;

    if (Left.Size > 0x100000 || Right.Size > 0x100000)
        return 0;
    if (Resources)
    {
        if (!AmlResourceLength(&Left, &First) || !AmlResourceLength(&Right, &Second))
        {
            Context->Error = AmlFatal;
            return 0;
        }
        End = 2;
    }
    else if (Left.Kind == AmlString)
    {
        if (!Left.Size)
            return 0;
        First = Left.Size - 1;
        End = 1;
        if (Right.Kind == AmlInteger)
        {
            Number = Right.Number;
            Second = 0;
            do
            {
                Digits[15 - Second++] = Hex[Number & 15];
                Number >>= 4;
            } while (Number);
            Right.Bytes = Digits + 16 - Second;
        }
        else if (Right.Kind == AmlBuffer && !Right.Size)
            Second = 0;
        else
        {
            if ((Right.Kind != AmlString && Right.Kind != AmlBuffer) || !Right.Size)
                goto Invalid;
            Bytes = memchr(Right.Bytes, 0, Right.Size);
            if (!Bytes)
            {
                ASSERT(Right.Kind == AmlBuffer);
                if (!AmlConvert(Context, &Right, AmlString, &Right))
                    return 0;
                Bytes = Right.Bytes + Right.Size - 1;
            }
            Second = (unsigned)(Bytes - Right.Bytes);
        }
    }
    else
    {
        AML_VALUE Buffer;

        if (Left.Kind == AmlInteger)
        {
            if (!AmlToInteger(&Right, &Number, 1))
                goto Invalid;
            Right = AmlInt(Number);
        }
        if (Left.Kind != AmlBuffer && Left.Kind != AmlInteger)
            goto Invalid;
        if (!AmlToBuffer(Context, &Left, &Buffer))
            return 0;
        Left = Buffer;
        if (!AmlToBuffer(Context, &Right, &Buffer))
            return 0;
        Right = Buffer;
        First = Left.Size;
        Second = Right.Size;
        End = 0;
    }
    ASSERT(First <= 0x100000 && Second <= 0x100000);
    if (First + Second + End > 0x100000)
        return 0;
    Bytes = AmlAllocate(Context, First + Second + End + 1);
    if (!Bytes)
        return 0;
    if (First)
        memcpy(Bytes, Left.Bytes, First);
    if (Second)
        memcpy(Bytes + First, Right.Bytes, Second);
    if (Resources)
    {
        Bytes[First + Second] = 0x79;
        ASSERT(!Bytes[First + Second + 1]);
    }
    Value->Kind = End == 1 ? AmlString : AmlBuffer;
    Value->Size = First + Second + End;
    Value->Bytes = Bytes;
    return 1;

Invalid:
    Context->Error = AmlInvalidObjectType;
    return 0;
}

static int
AmlOrder(const AML_VALUE *Left, const AML_VALUE *Right)
{
    unsigned Count;
    int Order;

    ASSERT(Left->Kind == Right->Kind);
    if (Left->Kind == AmlInteger)
        return (Left->Number > Right->Number) - (Left->Number < Right->Number);
    ASSERT(Left->Kind == AmlString || Left->Kind == AmlBuffer);
    Count = Left->Size < Right->Size ? Left->Size : Right->Size;
    Order = Count ? memcmp(Left->Bytes, Right->Bytes, Count) : 0;
    return Order ? Order : (Left->Size > Right->Size) - (Left->Size < Right->Size);
}

static int
AmlMatches(AML_CONTEXT *Context, const AML_VALUE *Element, unsigned Op, const AML_VALUE *Operand)
{
    AML_VALUE Value;
    int Order;

    ASSERT(Op <= 5);
    if (!Op)
        return 1;
    if (Operand->Kind != AmlInteger && Operand->Kind != AmlString && Operand->Kind != AmlBuffer)
    {
        Context->Error = AmlInvalidArgType;
        return 0;
    }
    if (!AmlConvert(Context, Element, Operand->Kind, &Value))
        return 0;
    Order = AmlOrder(&Value, Operand);
    switch (Op)
    {
        case 1: return Order == 0;
        case 2: return Order <= 0;
        case 3: return Order < 0;
        case 4: return Order >= 0;
        case 5: return Order > 0;
        default: return 0;
    }
}

static int
AmlMatch(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_VALUE Package, Item, A, B;
    uint64_t Start;
    unsigned First, Second, I;

    if (!AmlTerm(Frame, Stream, &Package) || Package.Kind != AmlPackage || Stream->At == Stream->End)
        return 0;
    First = *Stream->At++;
    if (First > 5 || !AmlTerm(Frame, Stream, &A) || Stream->At == Stream->End)
        return 0;
    Second = *Stream->At++;
    if (Second > 5 || !AmlTerm(Frame, Stream, &B) || !AmlNumber(Frame, Stream, &Start))
        return 0;
    *Value = AmlInt(UINT64_MAX);
    for (I = (uint32_t)Start; I < Package.Size; ++I)
    {
        if (!Context->Budget)
            return 0;
        --Context->Budget;
        Item = Package.Items[I];
        if (Item.Kind != AmlInteger && Item.Kind != AmlString && Item.Kind != AmlBuffer)
            continue;
        if (!AmlMatches(Context, &Item, First, &A) || !AmlMatches(Context, &Item, Second, &B))
        {
            if (Context->Error != AmlNoError)
                return 0;
            continue;
        }
        {
            Value->Number = I;
            break;
        }
    }
    return 1;
}

static AML_WAIT_RESULT
AmlWait(AML_CONTEXT *Context, AML_NODE *Object, unsigned Timeout)
{
    ASSERT(!Object || Timeout <= UINT16_MAX);
    if (!Timeout)
        return AmlWaitTimedOut;
    if (!Context->Wait)
    {
        Context->Error = AmlUnsupported;
        return AmlWaitFailed;
    }
    return Context->Wait(Context, Object, Timeout);
}

static AML_WAIT_RESULT
AmlClaim(AML_CONTEXT *Context, AML_NODE *Object, unsigned Timeout)
{
    AML_WAIT_RESULT Result;

    ASSERT(Object->Owner != Context);
    if (Object->Owner)
    {
        if (Object->Pins == UINT32_MAX)
        {
            Context->Error = AmlBusy;
            return AmlWaitFailed;
        }
        ++Object->Pins;
        Result = AmlWait(Context, Object, Timeout);
        ASSERT(Object->Pins != 0);
        --Object->Pins;
        if (Result != AmlWaitGranted)
            return Result;
        ASSERT(Object->Owner == Context);
    }
    else
        Object->Owner = Context;
    if (Object != AmlGlobalLock(Context) || !Context->FirmwareLock)
        return AmlWaitGranted;
    Result = Context->FirmwareLock(Context, 1, Timeout);
    if (Result != AmlWaitGranted)
        Object->Owner = Context->Wake ? Context->Wake(Object) : NULL;
    return Result;
}

static void
AmlDrop(AML_CONTEXT *Context, AML_NODE *Object)
{
    ASSERT(Object->Owner == Context);
    if (Object == AmlGlobalLock(Context) && Context->FirmwareLock)
        (void)Context->FirmwareLock(Context, 0, 0);
    Object->Owner = Context->Wake ? Context->Wake(Object) : NULL;
    ASSERT(Object->Owner != Context);
}

static void
AmlUnlock(AML_CONTEXT *Context, const AML_LOCK *Last)
{
    while (Context->Locks && Context->Locks != Last)
    {
        AML_LOCK *Lock = Context->Locks;
        ASSERT(Lock->Count != 0);
        Context->Locks = Lock->Parent;
        AmlDrop(Context, Lock->Mutex);
    }
}

static int
AmlMutexOperation(AML_CONTEXT *Context, AML_NODE *Mutex, int Acquire, unsigned Timeout, AML_VALUE *Value)
{
    AML_LOCK **Link, *Lock = Context->Locks;
    AML_WAIT_RESULT Result;

    ASSERT(Mutex->Value.Kind == AmlMutex);
    if (!Acquire && Mutex->Owner != Context)
    {
        Context->Error = AmlMutexNotOwned;
        return 0;
    }
    if ((Lock && Lock->Mutex->Address > Mutex->Address) || Context->SerialLevel > Mutex->Address)
    {
        Context->Error = AmlInvalidMutexLevel;
        return 0;
    }
    if (Mutex->Owner == Context)
    {
        for (Link = &Context->Locks; (Lock = *Link) != NULL; Link = &Lock->Parent)
        {
            if (Lock->Mutex != Mutex)
                continue;
            ASSERT(Lock->Count != 0);
            if (Acquire)
            {
                ASSERT(Lock->Count < AML_METHOD_BUDGET);
                ++Lock->Count;
            }
            else if (!--Lock->Count)
            {
                *Link = Lock->Parent;
                AmlDrop(Context, Mutex);
            }
            return 1;
        }
        ASSERT(0);
        Context->Error = AmlFatal;
        return 0;
    }
    ASSERT(Acquire);
    Lock = AmlAllocate(Context, sizeof(*Lock));
    if (!Lock)
        return 0;
    Result = AmlClaim(Context, Mutex, Timeout);
    if (Result == AmlWaitFailed)
        return 0;
    if (Result == AmlWaitTimedOut)
    {
        *Value = AmlInt(UINT64_MAX);
        return 1;
    }
    Lock->Mutex = Mutex;
    Lock->Count = 1;
    Lock->Parent = Context->Locks;
    Context->Locks = Lock;
    return 1;
}

static int
AmlSynchronization(AML_FRAME *Frame, AML_STREAM *Stream, unsigned Op, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_KIND Kind = Op == 0x23 || Op == 0x27 ? AmlMutex : AmlEvent;
    AML_NODE *Node;
    uint64_t Timeout = 0;

    if (Stream->At != Stream->End && ((*Stream->At >= 0x60 && *Stream->At <= 0x6e) || *Stream->At == 0x83))
    {
        AML_VALUE Object;
        if (!AmlTerm(Frame, Stream, &Object) ||
            (Object.Kind == AmlIndirect && !AmlReadTarget(Context, Object.Target, &Object)))
            return 0;
        if (Object.Kind != AmlReference)
        {
            Context->Error = AmlInvalidObjectType;
            return 0;
        }
        Node = Object.Object;
    }
    else
        Node = AmlName(Frame, Stream);
    if (!Node)
        return 0;
    if (Node->Value.Kind != Kind)
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    *Value = AmlInt(0);
    if (Kind == AmlMutex)
    {
        if (Op == 0x23 && !AmlRead(Stream, 2, &Timeout))
            return 0;
        return AmlMutexOperation(Context, Node, Op == 0x23, (unsigned)Timeout, Value);
    }
    switch (Op)
    {
        case 0x24:
            if (Context->Wake && Context->Wake(Node))
            {
                ASSERT(!Node->Value.Number);
                return 1;
            }
            if (Node->Value.Number == UINT64_MAX)
                return 0;
            ++Node->Value.Number;
            return 1;
        case 0x25:
        {
            int Success;
            if (Node->Pins == UINT32_MAX)
                return 0;
            ++Node->Pins;
            Success = AmlNumber(Frame, Stream, &Timeout);
            if (Success && Node->Value.Kind == AmlEvent && Node->Value.Number)
                --Node->Value.Number;
            else if (Success)
            {
                AML_WAIT_RESULT Result = AmlWait(Context, Node, (uint16_t)Timeout);
                Success = Result != AmlWaitFailed;
                if (Result == AmlWaitTimedOut)
                    *Value = AmlInt(UINT64_MAX);
            }
            ASSERT(Node->Pins != 0);
            --Node->Pins;
            return Success;
        }
        case 0x26:
            Node->Value.Number = 0;
            return 1;
        default:
            return 0;
    }
}

static int
AmlInvoke(AML_FRAME *Frame, AML_STREAM *Stream, AML_NODE *Node, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_VALUE Args[7];
    AML_LOCK *Locks = Context->Locks;
    unsigned I, Count = Node->Flags & 7;
    uint32_t Budget;

    ASSERT(Node->Value.Kind == AmlMethod);
    for (I = 0; I < Count; ++I)
        if (!AmlTerm(Frame, Stream, Args + I))
            return 0;
    if (!Frame->Module)
        return AmlCall(Context, Node, Args, Count, Value);
    Budget = Context->Budget;
    if (!Context->Frame)
        Context->Budget = Context->Allowance ? Context->Allowance : AML_METHOD_BUDGET;
    I = AmlCall(Context, Node, Args, Count, Value);
    if (!Context->Frame || Context->Budget > Budget)
        Context->Budget = Budget;
    if (I)
        return 1;
    if (Context->Error == AmlNoMemory || Context->Error == AmlCancelled || Context->Error == AmlRemoving || !Context->Budget)
        return 0;
    AmlUnlock(Context, Locks);
    Context->Error = AmlNoError;
    Context->Fault = NULL;
    *Value = (AML_VALUE){0};
    return 1;
}

static AML_NODE *
AmlTablePath(AML_NODE *Scope, const AML_VALUE *Name, int Search)
{
    const char *Path = (const char *)Name->Bytes;
    size_t Length = Name->Size - 1;
    AML_NODE *Node;

    ASSERT(Name->Kind == AmlString);
    ASSERT(Name->Size != 0);
    if (*Path == '\\' || *Path == '^' || memchr(Path, '.', Length))
        Search = 0;
    while (Length && *Path == '^')
    {
        if (!Scope->Parent)
            return NULL;
        Scope = Scope->Parent;
        ++Path;
        --Length;
    }
    do
    {
        Node = AmlPath(Scope, Path, Length);
        Scope = Scope->Parent;
    } while (!Node && Scope && Search);
    return Node;
}

static int
AmlTableBusy(const AML_TABLE *Table)
{
    const AML_DYNAMIC_NODE *Item;

    if (Table->References)
        return 1;
    for (Item = Table->Nodes; Item; Item = Item->Next)
    {
        const AML_NODE *Node = &Item->Node;
        if (Node->Owner || Node->PowerUsers || Node->Pins || Node->Registered)
            return 1;
    }
    return 0;
}

static void
AmlRetireTable(AML_CONTEXT *Context, AML_TABLE *Table)
{
    AML_TABLES *Tables = Table->Tables;
    AML_TABLE **Link;
    AML_DYNAMIC_NODE *Item;

    for (Item = Table->Nodes; Context->Detach && Item; Item = Item->Next)
        if (Item->Node.Value.Kind == AmlRegion)
            Context->Detach(Context, &Item->Node);
    if (Tables->Changed)
        Tables->Changed(Table, 0);

    for (Link = &Tables->Active; *Link != Table; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    AmlUnlinkTable(Table);
    *Link = Table->Next;
    Table->Id = 0;
    Table->Next = Tables->Retired;
    Tables->Retired = Table;
}

static int
AmlRunTable(AML_CONTEXT *Context, AML_NODE *Root, AML_TABLE *Table, AML_STREAM Body)
{
    AML_TABLE *Previous = Context->Table;
    AML_LOCK *Locks = Context->Locks;
    AML_FRAME *Frame = AmlAllocate(Context, sizeof(*Frame));
    int Success;

    if (!Frame)
        return 0;
    Frame->Context = Context;
    Frame->Scope = Root;
    Frame->Module = 1;
    Frame->Active = 1;
    Frame->Caller = Context->Frame;
    Context->Frame = Frame;
    Context->Table = Table;
    ++Table->References;
    Success = AmlDepend(Context, Root) && AmlBlock(Frame, Body, 1);
    ASSERT(Context->Table == Table);
    ASSERT(Context->Frame == Frame);
    ASSERT(Table->References);
    --Table->References;
    Context->Table = Previous;
    Context->Frame = Frame->Caller;
    AmlEndFrame(Frame);
    AmlUnlock(Context, Locks);
    ++Context->Escapes;
    return Success;
}

static AML_NODE *
AmlParameterPath(AML_CONTEXT *Context, AML_NODE *Root, const AML_VALUE *Name)
{
    const char *Path = (const char *)Name->Bytes, *End = Path + Name->Size - 1;
    AML_NODE *Scope;
    char Segment[4];
    unsigned I;

    ASSERT(Name->Kind == AmlString);
    ASSERT(Name->Size > 1);
    if ((*Path != '^' && *Path != '\\') || !Context->Frame)
        return AmlTablePath(Root, Name, 1);
    Scope = *Path == '^' ? Context->Frame->Scope : Context->Root;
    if (*Path == '\\')
        ++Path;
    for (; Scope && Path < End && *Path == '^'; ++Path)
        Scope = Scope->Parent;
    while (Scope && Path < End)
    {
        memset(Segment, '_', sizeof(Segment));
        for (I = 0; I < 4 && Path < End && *Path != '.'; ++I)
            Segment[I] = *Path++;
        if (!I || (Path < End && *Path++ != '.'))
            return NULL;
        Scope = AmlScopedChild(Context, Scope, Segment);
    }
    return Scope;
}

static int
AmlInstall(AML_CONTEXT *Context, AML_NODE *Root, const uint8_t *Source, uint64_t Address,
           size_t Available, AML_VALUE *Parameter, AML_VALUE *Handle)
{
    AML_TABLES *Tables = Context->Tables;
    AML_TABLE *Table;
    AML_DYNAMIC_NODE *Node;
    AML_TARGET Target = {0};
    AML_STREAM Body;
    const uint8_t *Replacement;
    uint8_t Header[AML_HEADER_SIZE], *Copy, Sum = 0;
    uint32_t Size, I, Escapes;
    int Success, Unresolved = 0;

    ASSERT(Root != NULL);
    ASSERT(Tables != NULL);
    ASSERT(!Context->Loading);
    Context->Error = AmlInvalidTable;
    if (Available < sizeof(Header) || Tables->Sequence == UINT64_MAX)
        return 0;
    if (Source)
        memcpy(Header, Source, sizeof(Header));
    else if (!Tables->Read || !Tables->Read(Address, Header, sizeof(Header)))
        return 0;
    if (!Parameter && memcmp(Header, "SSDT", 4) && memcmp(Header, "PSDT", 4) && memcmp(Header, "OEM", 3))
        return 0;
    if (Tables->Replace)
    {
        Replacement = Tables->Replace(Header, &Available);
        if (!Replacement)
        {
            Context->Error = AmlNoError;
            return 0;
        }
        if (Replacement != Header)
        {
            ASSERT(Available >= sizeof(Header));
            Source = Replacement;
            memcpy(Header, Source, sizeof(Header));
        }
    }
    Size = AmlWord(Header + 4) | ((uint32_t)AmlWord(Header + 6) << 16);
    if (Size <= sizeof(Header) || Size > Available || Size > Context->Budget)
        return 0;
    Context->Budget -= Size;
    if (!Tables->Allocate || !Tables->Free || Tables->Bytes > AML_TABLE_LIMIT - sizeof(*Table) ||
        !(Table = Tables->Allocate(sizeof(*Table))))
    {
        Context->Error = AmlNoMemory;
        return 0;
    }
    memset(Table, 0, sizeof(*Table));
    Table->Tables = Tables;
    Table->Bytes = sizeof(*Table);
    Tables->Bytes += Table->Bytes;
    Copy = AmlTableAllocate(Table, Size);
    if (!Copy)
        goto Discard;
    if (Source)
        memcpy(Copy, Source, Size);
    else if (!Tables->Read(Address, Copy, Size) || memcmp(Copy, Header, sizeof(Header)))
        goto Discard;
    for (I = 0; I < Size; ++I)
        Sum += Copy[I];
    if (Sum)
        goto Discard;
    if (Parameter && Parameter->Size > 1)
        Target.Node = AmlParameterPath(Context, Root, Parameter);

    Table->Next = Tables->Active;
    Tables->Active = Table;
    Table->Id = ++Tables->Sequence;
    Context->Error = AmlNoError;
    Body.At = Copy + sizeof(Header);
    Body.End = Copy + Size;
    Escapes = Context->Escapes;
    Success = AmlRunTable(Context, Root, Table, Body);
    ASSERT(Context->Escapes != Escapes || !Success);
    if (Success && Parameter && Parameter->Size > 1)
    {
        if (!Target.Node)
            Target.Node = AmlParameterPath(Context, Root, Parameter);
        if (!Target.Node)
        {
            Unresolved = 1;
            Success = 0;
        }
        else
        {
            if (Target.Node->Value.Kind == AmlField)
                Target.Field = Target.Node;
            Target.Slot = &Target.Node->Value;
            Target.ReadOnly = Target.Node->Value.Kind > AmlPackage;
            Target.Fixed = 1;
            Target.Frame = Context->Frame ? AmlPrivateOwner(Context->Frame, Target.Node) : NULL;
            Target.Local = Target.Frame != NULL;
            Success = AmlWrite(Context, &Target, Parameter[1]);
        }
    }
    for (Node = Table->Nodes; Success && Node; Node = Node->Next)
        if (Node->Node.Value.Kind == AmlRegion && !Node->Node.Registered)
            Success = AmlConnectRegion(Context, &Node->Node);
    if (Success)
    {
        *Handle = (AML_VALUE){AmlDdb, 0, {.Number = Table->Id}};
        if (Tables->Changed)
            Tables->Changed(Table, 1);
        return 1;
    }
    if (Table->Failed)
        Context->Error = AmlNoMemory;
    else if (Unresolved)
        Context->Error = AmlMissing;
    else if (Context->Error != AmlNoMemory && Context->Error != AmlCancelled &&
             Context->Error != AmlRemoving && Context->Budget)
        Context->Error = AmlNoError;
    /* What was defined before a faulty statement stays */
    if (Context->Error != AmlNoError && !AmlTableBusy(Table) && (!Tables->CanUnload || Tables->CanUnload(Context)))
        AmlRetireTable(Context, Table);
    else if (Tables->Changed)
        Tables->Changed(Table, 1);
    return 0;

Discard:
    if (Table->Failed)
        Context->Error = AmlNoMemory;
    AmlFreeTable(Table);
    return 0;
}

static int
AmlFinishLoad(AML_CONTEXT *Context, int Success, AML_VALUE *Result)
{
    if (Success)
        return 1;
    if (Context->Error != AmlNoError)
        return 0;
    Context->Fault = NULL;
    *Result = AmlInt(0);
    return 1;
}

static int
AmlLoadRegion(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Result)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_STREAM Start = *Stream;
    AML_NODE *Region = NULL;
    AML_TARGET Target;
    AML_VALUE Data = {0};
    uint64_t Offset = 0, Length = 0;
    unsigned Op;

    if (Stream->At == Stream->End || !Context->Tables)
        return 0;
    Op = *Stream->At;
    if (AmlLead(Op) || Op == 0x5c || Op == '^' || Op == 0x2e || Op == 0x2f)
    {
        Region = AmlName(Frame, Stream);
        if (!Region)
            return 0;
        if (Region->Value.Kind == AmlField && !(Region->Address & 7) && !(Region->Value.Size & 7) &&
            Region->Value.Object->Value.Kind == AmlRegion && !Region->Value.Object->Space)
        {
            Offset = Region->Address / 8;
            Length = Region->Value.Size / 8;
            Region = Region->Value.Object;
        }
        else if (Region->Value.Kind == AmlRegion && !Region->Space)
            Length = Region->Value.Size;
        else
        {
            *Stream = Start;
            Region = NULL;
        }
    }
    if (!Region && !AmlTerm(Frame, Stream, &Data))
        return 0;
    if (Data.Kind == AmlIndirect && !AmlReadTarget(Context, Data.Target, &Data))
        return 0;
    if (Region ? Offset > Region->Value.Size || Length > Region->Value.Size - Offset : Data.Kind != AmlBuffer || !Data.Bytes)
    {
        Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (!AmlTarget(Frame, Stream, &Target) || !AmlFollowTarget(Context, &Target, 0) || Target.Field || Target.Byte || Target.ReadOnly)
        return 0;
    if (!AmlFinishLoad(Context, Region ?
            AmlInstall(Context, Context->Root, NULL, Region->Address + Offset, (size_t)Length, NULL, Result) :
            AmlInstall(Context, Context->Root, Data.Bytes, 0, Data.Size, NULL, Result), Result))
    {
        if (!Region && Context->Error == AmlInvalidTable)
            Context->Error = AmlInvalidObjectType;
        return 0;
    }
    if (Target.Slot && (Target.Slot->Kind == AmlInteger || Target.Slot->Kind == AmlDdb || Target.Slot->Kind == AmlEmpty))
        *Target.Slot = *Result;
    else if (Target.Slot && !AmlWrite(Context, &Target, *Result))
        return 0;
    if (Op >= 0x60 && Op <= 0x6e)
        Frame->Initialized |= 1u << (Op - 0x60);
    return 1;
}

static const uint8_t *
AmlFindTable(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Args, size_t *Size)
{
    static const uint8_t Limits[] = {4, 6, 8}, Offsets[] = {0, 10, 16};
    AML_CONTEXT *Context = Frame->Context;
    const uint8_t *Source;
    unsigned Index, I;
    int Oversized = 0;

    for (I = 0; I < 3; ++I)
    {
        if (!AmlTerm(Frame, Stream, &Args[I]))
            return NULL;
        if (!AmlConvert(Context, &Args[I], AmlString, &Args[I]) || !Args[I].Size)
            return NULL;
        ASSERT(!Args[I].Bytes[Args[I].Size - 1]);
        for (Index = 0; !I && Index + 1 < Args[0].Size; ++Index)
            if (!AmlLead(Args[0].Bytes[Index]) && (Args[0].Bytes[Index] < '0' || Args[0].Bytes[Index] > '9'))
                Oversized = 1;
        if (!I && (Args[0].Size - 1 > Limits[0] || Oversized))
        {
            Context->Error = AmlBadSignature;
            return NULL;
        }
        Oversized |= Args[I].Size - 1 > Limits[I];
    }
    if (!Oversized && Context->Tables && Context->Tables->Find)
    {
        for (Index = 0; Context->Budget && (Source = Context->Tables->Find(Index, Size)) != NULL; ++Index)
        {
            --Context->Budget;
            if (*Size < AML_HEADER_SIZE)
                continue;
            for (I = 0; I < 3; ++I)
            {
                unsigned Length = Args[I].Size - 1;
                const uint8_t *Field = Source + Offsets[I];
                if (Length && (memcmp(Field, Args[I].Bytes, Length) || (Length < Limits[I] && Field[Length])))
                    break;
            }
            if (I == 3)
                return Source;
        }
    }
    Context->Error = AmlMissing;
    return NULL;
}

static int
AmlPathText(const AML_VALUE *Name)
{
    const uint8_t *At = Name->Bytes, *End = At + Name->Size - 1;

    ASSERT(Name->Kind == AmlString);
    ASSERT(Name->Size);
    if (At < End && *At == '\\')
        ++At;
    else
        while (At < End && *At == '^')
            ++At;
    if (At == End)
        return 1;
    for (;;)
    {
        unsigned I;
        if (!AmlLead(*At))
            return 0;
        for (I = 0; I < 4 && At < End && *At != '.'; ++I, ++At)
            if (!AmlLead(*At) && (*At < '0' || *At > '9'))
                return 0;
        if (At == End)
            return 1;
        if (*At++ != '.' || At == End)
            return 0;
    }
}

static int
AmlLoadTable(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Result)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_VALUE Args[6];
    AML_NODE *Root = NULL;
    const uint8_t *Source;
    unsigned I;
    size_t Size;

    Source = AmlFindTable(Frame, Stream, Args, &Size);
    if (!Source && Context->Error != AmlMissing)
        return 0;
    for (I = 3; I < 6; ++I)
    {
        if (!AmlTerm(Frame, Stream, &Args[I]))
            return 0;
        if (I != 5 && (!AmlConvert(Context, &Args[I], AmlString, &Args[I]) || !Args[I].Size))
            return 0;
    }
    for (I = 3; I < 5; ++I)
    {
        if (!AmlPathText(&Args[I]))
        {
            Context->Error = AmlBadPath;
            return 0;
        }
    }
    if (!Source)
    {
        Context->Error = AmlNoError;
        *Result = AmlInt(0);
        return 1;
    }
    Root = Args[3].Size > 1 ? AmlTablePath(Frame->Scope, &Args[3], 1) : Context->Root;
    if (!Root)
        Context->Error = AmlMissing;
    return AmlFinishLoad(Context, Root && AmlInstall(Context, Root, Source, 0, Size, &Args[4], Result), Result);
}

static int
AmlUnload(AML_FRAME *Frame, AML_STREAM *Stream)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_TABLES *Tables = Context->Tables;
    AML_TABLE *Table;
    AML_DYNAMIC_NODE *Item;
    AML_VALUE Handle;

    if (Context->Loading || !AmlTerm(Frame, Stream, &Handle))
        return 0;
    if (Handle.Kind == AmlIndirect && !AmlReadTarget(Context, Handle.Target, &Handle))
        return 0;
    if ((Handle.Kind != AmlDdb && Handle.Kind != AmlInteger) || !Tables)
    {
        Context->Error = AmlInvalidArgType;
        return 0;
    }
    /* A method that keeps the handle for another one keeps the number ToInteger made of it */
    for (Table = Tables->Active; Table; Table = Table->Next)
    {
        if (Table->Id != Handle.Number)
            continue;
        ++Table->References;
        for (Item = Table->Nodes; Item; Item = Item->Next)
            if (Item->Node.Registered && !Item->Node.Owner && !AmlDetachRegion(Context, &Item->Node))
                break;
        ASSERT(Table->References);
        --Table->References;
        if (Item)
            return 0;
        if (AmlTableBusy(Table) || (Tables->CanUnload && !Tables->CanUnload(Context)))
        {
            Context->Error = AmlBusy;
            return 0;
        }
        AmlRetireTable(Context, Table);
        return 1;
    }
    Context->Error = Handle.Kind == AmlDdb ? AmlInvalidTable : AmlInvalidObjectType;
    return 0;
}

static int
AmlReadPackage(AML_FRAME *Frame, AML_STREAM *Stream, unsigned Op, AML_VALUE *Value)
{
    typedef struct _AML_PACKAGE_INPUT
    {
        struct _AML_PACKAGE_INPUT *Parent;
        AML_STREAM Body;
        AML_VALUE *Next;
        unsigned Remaining;
    } AML_PACKAGE_INPUT;
    AML_CONTEXT *Context = Frame->Context;
    AML_PACKAGE_INPUT Root = {0}, *Current = &Root, *Parent, *Free = NULL;
    uint64_t Count;

    for (;;)
    {
        ASSERT(Op == 0x12 || Op == 0x13);
        if (!AmlBody(Stream, &Current->Body) ||
            !(Op == 0x12 ? AmlRead(&Current->Body, 1, &Count) : AmlNumber(Frame, &Current->Body, &Count)) ||
            Count > 65535)
            return 0;
        Value->Kind = AmlPackage;
        Value->Size = (uint32_t)Count;
        Value->Items = AmlAllocate(Context, ((size_t)Count + 1) * sizeof(AML_VALUE));
        if (!Value->Items)
            return 0;
        Current->Next = Value->Items;
        Current->Remaining = Value->Size;
        for (;;)
        {
            ASSERT(Current->Body.At <= Current->Body.End);
            if (Current->Body.At == Current->Body.End)
            {
                if (!Current->Parent)
                    return 1;
                Parent = Current->Parent;
                Current->Parent = Free;
                Free = Current;
                Current = Parent;
                continue;
            }
            if (!Current->Remaining || !Context->Budget)
                return 0;
            --Current->Remaining;
            Value = Current->Next++;
            Stream = &Current->Body;
            Op = *Stream->At;
            if (Op != 0x12 && Op != 0x13)
            {
                if (!AmlPackageElement(Frame, Stream, Value))
                    return 0;
                continue;
            }
            --Context->Budget;
            ++Stream->At;
            Parent = Current;
            Current = Free;
            if (Free)
                Free = Free->Parent;
            else if (!(Current = AmlAllocate(Context, sizeof(*Current))))
                return 0;
            Current->Parent = Parent;
            break;
        }
    }
}

static int
AmlDereference(AML_FRAME *Frame, AML_STREAM *Stream, int Nested, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_VALUE Operand, Inner;

    if (Stream->At != Stream->End && *Stream->At == 0x83)
    {
        ++Stream->At;
        if (!AmlEnter(Context))
            return 0;
        Nested = AmlDereference(Frame, Stream, 1, &Operand) ? Nested : -1;
        --Context->Depth;
        if (Nested < 0)
            return 0;
    }
    else if (!AmlTerm(Frame, Stream, &Operand))
        return 0;
    if (Operand.Kind == AmlIndirect && Operand.Target->Slot && Operand.Target->Slot->Kind == AmlIndirect &&
        (Nested || AmlLocalTarget(Operand.Target)))
    {
        if (!AmlTargetAccessible(Context, Operand.Target))
            return 0;
        Inner = *Operand.Target->Slot;
        if (Nested || !AmlReadTarget(Context, Operand.Target, Value))
        {
            Context->Error = AmlNoError;
            *Value = Inner;
        }
        Frame->Inner = Inner.Target;
        return 1;
    }
    if (Operand.Kind == AmlIndirect)
        return AmlReadTarget(Context, Operand.Target, Value);
    if (Operand.Kind == AmlReference && Operand.Object)
        return AmlResolve(Context, &Operand.Object->Value, Value);
    Context->Error = AmlInvalidArgType;
    return 0;
}

static int
AmlOperand(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_STREAM Body;
    AML_NODE *Node;
    AML_VALUE Left, Right;
    uint64_t A, B, C = 0;
    unsigned Op, I, Count;
    int Nested;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At++;
    if (Op >= 0x60 && Op <= 0x6e)
    {
        *Value = Frame->Slots[Op - 0x60];
        return Value->Kind != AmlEmpty || (Frame->Initialized & (1u << (Op - 0x60))) ||
               (Op <= 0x67 && Value == &Frame->Return);
    }
    *Value = AmlInt(0);
    switch (Op)
    {
        case 0:
        case 1:
        case 0xff:
            Value->Number = Op == 0xff ? UINT64_MAX : Op;
            return 1;
        case 0x0a:
        case 0x0b:
        case 0x0c:
        case 0x0e:
            return AmlRead(Stream, Op == 14 ? 8 : 1u << (Op - 10), &Value->Number);
        case 0x0d:
        {
            const uint8_t *End = memchr(Stream->At, 0, Stream->End - Stream->At);
            if (!End)
                return 0;
            Value->Kind = AmlString;
            Value->Size = (uint32_t)(End - Stream->At + 1);
            Value->Bytes = (uint8_t *)Stream->At;
            Stream->At = End + 1;
            return AmlCopyLocal(Context, Value);
        }
        case 0x11:
            if (!AmlBody(Stream, &Body) || !AmlNumber(Frame, &Body, &A))
                return 0;
            B = Body.End - Body.At;
            if (B > A)
                A = B;
            if (A > 0x100000)
                return 0;
            Value->Bytes = AmlAllocate(Context, (size_t)A + 1);
            if (!Value->Bytes)
                return 0;
            Value->Kind = AmlBuffer;
            Value->Size = (uint32_t)A;
            memcpy(Value->Bytes, Body.At, (size_t)B);
            return 1;
        case 0x12:
        case 0x13:
            return AmlReadPackage(Frame, Stream, Op, Value);
        case 0x5b:
            if (Stream->At == Stream->End)
                return 0;
            Op = *Stream->At++;
            if (Context->Loading && Op != 0x28 && Op != 0x29 && Op != 0x30)
                return 0;
            if (Op == 0x12)
                return AmlRefOf(Frame, Stream, 1, Value);
            if (Op == 0x1f)
                return AmlLoadTable(Frame, Stream, Value);
            if (Op == 0x20)
                return AmlLoadRegion(Frame, Stream, Value);
            if (Op == 0x21 || Op == 0x22)
            {
                if (!AmlNumber(Frame, Stream, &A) || A > (Op == 0x21 ? 100u : UINT32_MAX))
                    return 0;
                if (!A)
                    return 1;
                if (Op == 0x22)
                    return AmlWait(Context, NULL, (unsigned)A) == AmlWaitTimedOut;
                if (!Context->Stall)
                {
                    Context->Error = AmlUnsupported;
                    return 0;
                }
                Context->Stall((unsigned)A);
                return 1;
            }
            if (Op >= 0x23 && Op <= 0x27)
                return AmlSynchronization(Frame, Stream, Op, Value);
            if (Op == 0x33)
            {
                if (!Context->Timer)
                {
                    Context->Error = AmlUnsupported;
                    return 0;
                }
                Value->Number = Context->Timer();
                return 1;
            }
            if (Op == 0x30)
            {
                Value->Number = AML_REVISION;
                return 1;
            }
            if ((Op != 0x28 && Op != 0x29) || !AmlNumber(Frame, Stream, &A))
                return 0;
            if (Op == 0x28)
            {
                for (I = 0; I < 16; ++I)
                {
                    B = A >> 60;
                    if (B > 9)
                        return 0;
                    C = C * 10 + B;
                    A <<= 4;
                }
            }
            else
            {
                for (I = 0; A && I < 64; I += 4)
                {
                    C |= (A % 10) << I;
                    A /= 10;
                }
                if (A)
                    return 0;
            }
            Value->Number = C;
            return AmlStore(Frame, Stream, *Value);
        case 0x70:
        case 0x9d:
            Frame->Inner = NULL;
            Nested = Stream->At != Stream->End && *Stream->At == 0x83;
            if (!AmlTerm(Frame, Stream, Value))
                return 0;
            if (Nested && Frame->Inner && Stream->At != Stream->End && *Stream->At >= 0x60 && *Stream->At <= 0x67)
                *Value = (AML_VALUE){AmlIndirect, 0, {.Target = Frame->Inner}};
            return AmlStoreValue(Frame, Stream, Value, Op == 0x9d);
        case 0x71:
            return AmlRefOf(Frame, Stream, 0, Value);
        case 0x73:
        case 0x84:
            return AmlTerm(Frame, Stream, &Left) && AmlTerm(Frame, Stream, &Right) &&
                   AmlConcatenate(Context, Left, Right, Op == 0x84, Value) && AmlStore(Frame, Stream, *Value);
        case 0x72:
        case 0x74:
        case 0x77:
        case 0x78:
        case 0x79:
        case 0x7a:
        case 0x7b:
        case 0x7c:
        case 0x7d:
        case 0x7e:
        case 0x7f:
        case 0x80:
        case 0x85:
            if (!AmlNumber(Frame, Stream, &A))
                return 0;
            B = 0;
            if (Op != 0x80 && !AmlNumber(Frame, Stream, &B))
                return 0;
            switch (Op)
            {
                case 0x72: C = A + B; break;
                case 0x74: C = A - B; break;
                case 0x77: C = A * B; break;
                case 0x78:
                    if (!B || !AmlStore(Frame, Stream, AmlInt(A % B)))
                        return 0;
                    C = A / B;
                    break;
                case 0x79: C = B < 64 ? A << B : 0; break;
                case 0x7a: C = B < 64 ? A >> B : 0; break;
                case 0x7b: C = A & B; break;
                case 0x7c: C = ~(A & B); break;
                case 0x7d: C = A | B; break;
                case 0x7e: C = ~(A | B); break;
                case 0x7f: C = A ^ B; break;
                case 0x80: C = ~A; break;
                case 0x85:
                    if (!B)
                        return 0;
                    C = A % B;
                    break;
                default: return 0;
            }
            Value->Number = C;
            return AmlStore(Frame, Stream, *Value);
        case 0x75:
        case 0x76:
        {
            AML_TARGET Target;
            if (!AmlTarget(Frame, Stream, &Target) || !AmlFollowTarget(Context, &Target, 0))
                return 0;
            if (!AmlReadTarget(Context, &Target, &Left))
                return 0;
            if (Left.Kind != AmlInteger)
                return 0;
            Value->Number = Op == 0x75 ? Left.Number + 1 : Left.Number - 1;
            return AmlWrite(Context, &Target, *Value);
        }
        case 0x81:
        case 0x82:
            if (!AmlNumber(Frame, Stream, &A))
                return 0;
            if (A)
            {
                if (Op == 0x82)
                    A &= 0 - A;
                while (A)
                {
                    ++Value->Number;
                    A >>= 1;
                }
            }
            return AmlStore(Frame, Stream, *Value);
        case 0x83:
            return AmlDereference(Frame, Stream, 0, Value);
        case 0x87:
            if (!AmlTerm(Frame, Stream, &Left) || (Left.Kind == AmlIndirect && !AmlReadTarget(Context, Left.Target, &Left)))
                return 0;
            if (Left.Kind == AmlInteger)
            {
                Value->Number = sizeof(Left.Number);
                return 1;
            }
            if (Left.Kind != AmlString && Left.Kind != AmlBuffer && Left.Kind != AmlPackage)
            {
                Context->Error = AmlInvalidArgType;
                return 0;
            }
            ASSERT(Left.Kind != AmlString || Left.Size != 0);
            Value->Number = Left.Size - (Left.Kind == AmlString);
            return 1;
        case 0x88:
            return AmlIndex(Frame, Stream, Value);
        case 0x89:
            return AmlMatch(Frame, Stream, Value);
        case 0x8e:
            return AmlObjectType(Frame, Stream, &Value->Number);
        case 0x90:
        case 0x91:
        case 0x92:
        case 0x93:
        case 0x94:
        case 0x95:
            if (!AmlTerm(Frame, Stream, &Left))
                return 0;
            Right = AmlInt(0);
            if (Op != 0x92 && !AmlTerm(Frame, Stream, &Right))
                return 0;
            if ((Left.Kind == AmlIndirect && !AmlReadTarget(Context, Left.Target, &Left)) ||
                (Right.Kind == AmlIndirect && !AmlReadTarget(Context, Right.Target, &Right)))
                return 0;
            if (Left.Kind == AmlDdb)
                Left = AmlInt(UINT64_MAX);
            if (Right.Kind == AmlDdb)
                Right = AmlInt(UINT64_MAX);
            if (Left.Kind == AmlInteger && Right.Kind == AmlInteger)
            {
                A = Left.Number;
                B = Right.Number;
                switch (Op)
                {
                    case 0x90: C = A && B; break;
                    case 0x91: C = A || B; break;
                    case 0x92: C = !A; break;
                    case 0x93: C = A == B; break;
                    case 0x94: C = A > B; break;
                    case 0x95: C = A < B; break;
                    default: return 0;
                }
                Value->Number = C ? UINT64_MAX : 0;
                return 1;
            }
            if ((Left.Kind != AmlInteger && Left.Kind != AmlBuffer && Left.Kind != AmlString) ||
                (Right.Kind != AmlInteger && Right.Kind != AmlBuffer && Right.Kind != AmlString))
            {
                Context->Error = Op >= 0x93 ? AmlInvalidObjectType : AmlInvalidArgType;
                return 0;
            }
            if (Op >= 0x93)
            {
                int Order;
                if (Right.Kind != Left.Kind && !AmlConvert(Context, &Right, Left.Kind, &Right))
                    return 0;
                Order = AmlOrder(&Left, &Right);
                C = Op == 0x93 ? Order == 0 : Op == 0x94 ? Order > 0 : Order < 0;
            }
            else
            {
                if (Op == 0x92 || !AmlToInteger(&Left, &A, 0) || !AmlToInteger(&Right, &B, 0))
                {
                    Context->Error = AmlInvalidArgType;
                    return 0;
                }
                ASSERT(Op == 0x90 || Op == 0x91);
                C = Op == 0x90 ? A && B : A || B;
            }
            Value->Number = C ? UINT64_MAX : 0;
            return 1;
        case 0x96:
            return AmlTerm(Frame, Stream, &Left) && AmlToBuffer(Context, &Left, Value) &&
                   AmlStore(Frame, Stream, *Value);
        case 0x97:
        case 0x98:
            return AmlTerm(Frame, Stream, &Left) &&
                   AmlFormatNumber(Context, &Left, Op == 0x97 ? 10 : 16, Value) &&
                   AmlStore(Frame, Stream, *Value);
        case 0x99:
            if (!AmlTerm(Frame, Stream, &Left))
                return 0;
            if (Left.Kind == AmlEmpty)
            {
                Context->Error = AmlInvalidObjectType;
                return 0;
            }
            if (Left.Kind == AmlDdb)
                Left = AmlInt(Left.Number);
            return AmlToInteger(&Left, &Value->Number, 0) && AmlStore(Frame, Stream, *Value);
        case 0x9c:
            if (!AmlTerm(Frame, Stream, &Left) || !AmlNumber(Frame, Stream, &A) ||
                !AmlToString(Context, &Left, A, Value))
                return 0;
            return AmlStore(Frame, Stream, *Value);
        case 0x9e:
            if (!AmlTerm(Frame, Stream, &Left) || (Left.Kind != AmlString && Left.Kind != AmlBuffer) ||
                !AmlNumber(Frame, Stream, &A) || !AmlNumber(Frame, Stream, &B))
                return 0;
            ASSERT(Left.Kind != AmlString || Left.Size != 0);
            Count = Left.Size - (Left.Kind == AmlString);
            Count = A < Count ? Count - (unsigned)A : 0;
            if (B < Count)
                Count = (unsigned)B;
            Value->Kind = Left.Kind;
            Value->Size = Count + (Left.Kind == AmlString);
            Value->Bytes = AmlAllocate(Context, (size_t)Count + 1);
            if (!Value->Bytes)
                return 0;
            if (Count)
                memcpy(Value->Bytes, Left.Bytes + (size_t)A, Count);
            return AmlStore(Frame, Stream, *Value);
        default:
            Stream->At--;
            Node = AmlName(Frame, Stream);
            if (!Node)
                return 0;
            if (Node->Value.Kind == AmlDevice || Node->Value.Kind == AmlPower || Node->Value.Kind == AmlProcessor ||
                Node->Value.Kind == AmlEvent || Node->Value.Kind == AmlMutex || Node->Value.Kind == AmlRegion)
            {
                Value->Kind = AmlReference;
                Value->Object = Node;
                return 1;
            }
            if (Node->Value.Kind == AmlMethod && ((Node->Flags & 7) || Frame->Module))
                return AmlInvoke(Frame, Stream, Node, Value);
            return AmlCall(Context, Node, NULL, 0, Value);
    }
}

typedef struct
{
    AML_FRAME *Frame;
    AML_STREAM *Stream;
    AML_VALUE *Value;
} AML_OPERAND;

static int
AmlRunOperand(void *Parameter)
{
    AML_OPERAND *Operand = Parameter;
    return AmlOperand(Operand->Frame, Operand->Stream, Operand->Value);
}

static int
AmlTerm(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    const uint8_t *Start = Stream->At;
    AML_OPERAND Operand = {Frame, Stream, Value};
    int Ok;

    if (!AmlEnter(Frame->Context))
        return 0;
    Ok = Frame->Context->RunBlock ? Frame->Context->RunBlock(AmlRunOperand, &Operand) : AmlOperand(Frame, Stream, Value);
    if (!Ok && !Frame->Context->Fault)
        Frame->Context->Fault = Start;
    --Frame->Context->Depth;
    return Ok;
}

static int
AmlPinBuffer(AML_CONTEXT *Context, AML_VALUE *Value)
{
    AML_SAVED *Item = NULL;
    AML_TABLE *Owner = NULL;

    ASSERT(Value->Kind == AmlBuffer);
    if (!Context->Tables || !Value->Size)
        return 1;
    if (Context->Temporary && Context->Temporary(Context->Heap, Value->Bytes))
        return !Context->Table || AmlPersist(Context, Context->Table, Value);
    if (!AmlLocateValue(Context, Value->Bytes, &Item, &Owner))
        return 0;
    if (Item)
        Item->Pinned = 1;
    return 1;
}

static int
AmlFields(AML_FRAME *Frame, AML_STREAM Body, unsigned Op, int Load)
{
    AML_NODE *Region = AmlName(Frame, &Body), *Node;
    AML_CONNECTION *Connection = NULL;
    AML_SELECTOR *Selector = NULL;
    uint32_t Bits, Offset = 0;
    uint8_t Attribute = 0, AccessLength = 0;
    unsigned Flags;

    if (!Region)
        return 0;
    if (Op != 0x5b81)
    {
        Selector = Load ? AmlNodeAllocate(Frame->Context, sizeof(*Selector)) : AmlAllocate(Frame->Context, sizeof(*Selector));
        if (!Selector)
            return 0;
        if (Op == 0x5b86)
        {
            Selector->Register = Region;
            Region = AmlName(Frame, &Body);
        }
        else
        {
            Selector->Register = AmlName(Frame, &Body);
            if (!AmlNumber(Frame, &Body, &Selector->Bank))
                return 0;
        }
        if (!Selector->Register || Selector->Register->Value.Kind != AmlField)
            return 0;
    }
    if (!Region || Region->Value.Kind != (Op == 0x5b86 ? AmlField : AmlRegion) || Body.At == Body.End)
        return 0;
    if (Selector && (Region->Space == 8 || Region->Space == 9))
        return 0;
    Flags = *Body.At++;
    if ((Flags & 0x80) || (Flags & 0x60) == 0x60 || (Flags & 15) > 5)
        return 0;
    while (Body.At < Body.End)
    {
        Node = NULL;
        if (*Body.At == 0)
            Body.At++;
        else if (*Body.At == 2)
        {
            Body.At++;
            if (Body.At == Body.End || (Region->Space != 8 && Region->Space != 9))
                return 0;
            Connection = Load ? AmlNodeAllocate(Frame->Context, sizeof(*Connection)) : AmlAllocate(Frame->Context, sizeof(*Connection));
            if (!Connection || !AmlPackageElement(Frame, &Body, &Connection->Resource))
                return 0;
            if (Connection->Resource.Kind != AmlBuffer && Connection->Resource.Kind != AmlPending)
                return 0;
            if (Load && Frame->Context->Table && !AmlPersist(Frame->Context, Frame->Context->Table, &Connection->Resource))
                return 0;
            Connection->Start = Offset;
            continue;
        }
        else if (*Body.At == 1 || *Body.At == 3)
        {
            unsigned Size = *Body.At == 1 ? 3 : 4;
            if ((unsigned)(Body.End - Body.At) < Size || (Body.At[1] & 15) > 5 || (Body.At[1] & 0x30))
                return 0;
            Flags = (Flags & 0xf0) | (Body.At[1] & 15);
            Attribute = Body.At[2];
            AccessLength = Size == 4 ? Body.At[3] : 0;
            if (Size == 3 && (Body.At[1] & 0xc0))
            {
                AccessLength = Attribute;
                Attribute = (Body.At[1] >> 6) == 1 ? 0x0b : (Body.At[1] >> 6) == 2 ? 0x0e : 0x0f;
            }
            Body.At += Size;
            continue;
        }
        else
        {
            if (Body.End - Body.At < 4 || !AmlValidName(Body.At))
                return 0;
            if (!AmlDeclare(Frame, &Body, Load, &Node))
                return 0;
        }
        if (!AmlLength(&Body, &Bits) || Bits > UINT32_MAX - Offset)
            return 0;
        if (Node)
        {
            Node->Value.Kind = AmlField;
            Node->Value.Size = Bits;
            Node->Value.Object = Region;
            Node->Address = Offset;
            Node->Flags = Flags | (Op == 0x5b86 ? 0 : AML_FIELD_REGION);
            Node->Connection = Connection;
            Node->Selector = Selector;
            Node->Attribute = Attribute;
            Node->AccessLength = AccessLength;
        }
        Offset += Bits;
    }
    return 1;
}

static int
AmlStatementTerm(AML_FRAME *Frame, AML_STREAM *Stream, uint64_t *Predicate)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_TARGET *Expiring = Frame->Expiring;
    AML_LOCK *Locks = Context->Locks;
    uint32_t Escapes = Context->Escapes;
    AML_VALUE Value;
    int Success;

    Frame->Mark = NULL;
    Frame->Retained = 0;
    Success = Predicate ? AmlNumber(Frame, Stream, Predicate) : AmlTerm(Frame, Stream, &Value);
    if (Success && Context->Rewind && Frame->Mark && !Frame->Retained &&
        Frame->Expiring == Expiring && Context->Locks == Locks && Context->Escapes == Escapes)
    {
        ASSERT(Frame == Context->Frame);
        ASSERT(Frame->Active);
        Context->Rewind(Context->Heap, Frame->Mark);
    }
    Frame->Mark = NULL;
    return Success;
}

static int
AmlStatements(AML_FRAME *Frame, AML_STREAM Code, int Load)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_CONTROL *Active = NULL, *Free = NULL, *Control;
    AML_STREAM Body, Alternative;
    AML_NODE *Node, *Parent;
    AML_VALUE Value;
    unsigned Op, Width;
    uint64_t A, B;

    while (Frame->Flow != 1)
    {
        const uint8_t *Start;

        ASSERT(Code.At <= Code.End);
        if (Code.At == Code.End || Frame->Flow)
        {
            if (!Active)
                break;
            Control = Active;
            Active = Control->Parent;
            Code = Control->Resume;
            if (Control->While)
            {
                if (Frame->Flow != 2)
                    Code.At = Control->While;
                Frame->Flow = 0;
            }
            Control->Parent = Free;
            Free = Control;
            continue;
        }
        Start = Code.At;
        if (!Context->Budget)
            return 0;
        --Context->Budget;
        Op = *Code.At++;
        if (Op == 0x5b)
        {
            if (Code.At == Code.End)
                return 0;
            Op = 0x5b00 | *Code.At++;
        }
        switch (Op)
        {
            case 0x06:
            {
                AML_PATH Source;
                if (!AmlParsePath(Frame, &Code, &Source, 0))
                    goto Fail;
                Parent = AmlLookup(Context, &Source);
                if (!Parent || !AmlDefinition(Frame, &Code, Load, &Node))
                    goto Fail;
                ASSERT(Parent != Node);
                Node->Value.Kind = AmlAlias;
                Node->Value.Object = Parent;
                break;
            }
            case 0x08:
                if (!AmlDefinition(Frame, &Code, Load, &Node) || !AmlTerm(Frame, &Code, &Value))
                    goto Fail;
                if (Frame->Module && Value.Kind == AmlIndirect)
                {
                    if (!AmlSaveValue(Context, &Node->Value, &Value))
                        goto Fail;
                }
                else if (Load && Context->Table && !AmlPersist(Context, Context->Table, &Value))
                    goto Fail;
                Node->Value = Value;
                break;
            case 0x10:
            case 0x14:
            case 0x5b82:
            case 0x5b83:
            case 0x5b84:
            case 0x5b85:
                if (!AmlBody(&Code, &Body))
                    goto Fail;
                if (Op == 0x10)
                {
                    AML_PATH Name;
                    if (!AmlParsePath(Frame, &Body, &Name, 0))
                        goto Fail;
                    Node = AmlLookup(Context, &Name);
                    if (!Node)
                        goto Fail;
                }
                else if (!AmlDefinition(Frame, &Body, Load, &Node))
                    goto Fail;
                if (Op == 0x14)
                {
                    if (Body.At == Body.End)
                        goto Fail;
                    Node->Flags = *Body.At++;
                    Node->Value.Kind = AmlMethod;
                    Node->Value.Bytes = (uint8_t *)Body.At;
                    Node->Value.Size = (uint32_t)(Body.End - Body.At);
                    break;
                }
                if (Op == 0x5b82)
                    Node->Value.Kind = AmlDevice;
                if (Op == 0x5b83 || Op == 0x5b84)
                {
                    if (!AmlRead(&Body, Op == 0x5b83 ? 6 : 3, &Node->Address))
                        goto Fail;
                    Node->Value.Kind = Op == 0x5b83 ? AmlProcessor : AmlPower;
                }
                if (Op == 0x5b85)
                    Node->Value.Kind = AmlThermal;
                Parent = Frame->Scope;
                Frame->Scope = Node;
                if (!AmlBlock(Frame, Body, Load))
                {
                    Frame->Scope = Parent;
                    goto Fail;
                }
                Frame->Scope = Parent;
                break;
            case 0x5b01:
            case 0x5b02:
                if (!AmlDefinition(Frame, &Code, Load, &Node) ||
                    (Op == 0x5b01 && (!AmlRead(&Code, 1, &A) || A > 15)))
                    goto Fail;
                Node->Value.Kind = Op == 0x5b01 ? AmlMutex : AmlEvent;
                Node->Address = Op == 0x5b01 ? A : 0;
                break;
            case 0x5b88:
            {
                AML_STREAM Name = Code;
                AML_VALUE Args[3];
                AML_PATH Path;
                const uint8_t *Table;
                size_t Size;

                if (!AmlParsePath(Frame, &Code, &Path, 1) || !(Table = AmlFindTable(Frame, &Code, Args, &Size)) ||
                    Size > UINT32_MAX || !AmlDefinition(Frame, &Name, Load, &Node))
                    goto Fail;
                Node->Space = AML_TABLE_SPACE;
                Node->Address = (uintptr_t)Table;
                Node->Value.Kind = AmlRegion;
                Node->Value.Size = (uint32_t)Size;
                if (!Load && !AmlConnectRegion(Context, Node))
                    goto Fail;
                break;
            }
            case 0x5b80:
                if (!AmlDefinition(Frame, &Code, Load, &Node) || Code.At == Code.End)
                    goto Fail;
                Width = *Code.At++;
                if (!AmlNumber(Frame, &Code, &B) || !AmlNumber(Frame, &Code, &A) || A > UINT32_MAX || A > UINT64_MAX - B)
                    goto Fail;
                if (Width == AML_TABLE_SPACE)
                {
                    Context->Error = AmlUnsupported;
                    goto Fail;
                }
                Node->Space = (uint8_t)Width;
                Node->Address = B;
                Node->Value.Kind = AmlRegion;
                Node->Value.Size = (uint32_t)A;
                if (!Load && !AmlConnectRegion(Context, Node))
                    goto Fail;
                break;
            case 0x5b81:
            case 0x5b86:
            case 0x5b87:
                if (!AmlBody(&Code, &Body) || !AmlFields(Frame, Body, Op, Load))
                    goto Fail;
                break;
            case 0x5b2a:
                if (!AmlUnload(Frame, &Code))
                    goto Fail;
                break;
            case 0xcc:
                if (!Context->Loading && Context->BreakPoint)
                    Context->BreakPoint();
                break;
            case 0x5b32:
            {
                uint64_t Argument;
                if (Context->Loading || !AmlRead(&Code, 1, &A) || !AmlRead(&Code, 4, &B) ||
                    !AmlNumber(Frame, &Code, &Argument))
                    goto Fail;
                if (!Context->Fatal || !Context->Fatal((uint8_t)A, (uint32_t)B, Argument))
                {
                    Context->Error = AmlFatal;
                    goto Fail;
                }
                break;
            }
            case 0x86:
                Node = AmlName(Frame, &Code);
                if (!Node || (Node->Value.Kind != AmlDevice && Node->Value.Kind != AmlProcessor &&
                    Node->Value.Kind != AmlThermal) || !AmlNumber(Frame, &Code, &A) ||
                    !Context->Notify || !Context->Notify(Context, Node, A))
                    goto Fail;
                break;
            case 0x8a:
            case 0x8b:
            case 0x8c:
            case 0x8d:
            case 0x8f:
            case 0x5b13:
                if (!AmlTerm(Frame, &Code, &Value) || Value.Kind != AmlBuffer || !AmlNumber(Frame, &Code, &A))
                    goto Fail;
                if (Op == 0x5b13)
                {
                    if (!AmlNumber(Frame, &Code, &B) || B > UINT32_MAX)
                        goto Fail;
                    Width = (unsigned)B;
                }
                else
                {
                    Width = Op == 0x8a ? 32 : Op == 0x8b ? 16 : Op == 0x8c ? 8 : Op == 0x8d ? 1 : 64;
                    if (Width != 1)
                    {
                        if (A >= Value.Size)
                            goto Fail;
                        A *= 8;
                    }
                }
                if (A > (uint64_t)Value.Size * 8 || Width > (uint64_t)Value.Size * 8 - A)
                    goto Fail;
                if (!AmlDeclare(Frame, &Code, Load, &Node))
                    goto Fail;
                if (!Node)
                    break;
                Parent = Load ? AmlNodeAllocate(Context, sizeof(*Parent)) : AmlAllocate(Context, sizeof(*Parent));
                if (!Parent || (Load && !AmlPinBuffer(Context, &Value)))
                    goto Fail;
                Parent->Value = Value;
                Node->Value.Kind = AmlField;
                Node->Value.Object = Parent;
                Node->Value.Size = Width;
                Node->Flags = Op == 0x5b13 ? AML_FIELD_BUFFER : 0;
                Node->Address = A;
                break;
            case 0x15:
            {
                AML_PATH Name;
                if (!Load || !AmlParsePath(Frame, &Code, &Name, 1) || !AmlRead(&Code, 2, &A))
                    goto Fail;
                break;
            }
            case 0xa0:
            case 0xa2:
                if (!AmlBody(&Code, &Body) || !AmlStatementTerm(Frame, &Body, &B))
                    goto Fail;
                if (Op == 0xa0 && Code.At < Code.End && *Code.At == 0xa1)
                {
                    Code.At++;
                    if (!AmlBody(&Code, &Alternative))
                        goto Fail;
                    if (!B)
                        Body = Alternative;
                }
                else if (!B)
                    break;
                if (Free)
                {
                    Control = Free;
                    Free = Control->Parent;
                }
                else
                {
                    Control = AmlAllocate(Context, sizeof(*Control));
                    if (!Control)
                        goto Fail;
                }
                Control->Parent = Active;
                Control->Resume = Code;
                Control->While = Op == 0xa2 ? Start : NULL;
                Active = Control;
                Code = Body;
                break;
            case 0xa3:
                break;
            case 0xa4:
                if (!AmlTerm(Frame, &Code, &Frame->Return))
                    goto Fail;
                Frame->Flow = 1;
                break;
            case 0xa5:
            case 0x9f:
                if (Load && !Active)
                    goto Fail;
                Frame->Flow = Op == 0xa5 ? 2 : 3;
                break;
            default:
                Code.At = Start;
                if (Context->Loading || (Load && Op < 0x2e) || !AmlStatementTerm(Frame, &Code, NULL))
                    goto Fail;
                break;
        }
        continue;
Fail:
        if (Context->Exception)
        {
            Code.At = Context->Exception(Frame, Start, Code.End);
            if (Code.At)
            {
                ASSERT(Code.At > Start && Code.At <= Code.End);
                ASSERT(Context->Error == AmlNoError);
                Frame->Flow = 0;
                continue;
            }
        }
        if (!Context->Fault)
            Context->Fault = Start;
        return 0;
    }
    return 1;
}

typedef struct
{
    AML_FRAME *Frame;
    AML_STREAM Code;
    int Load;
} AML_BLOCK;

static int
AmlRunBlock(void *Parameter)
{
    AML_BLOCK *Block = Parameter;
    return AmlStatements(Block->Frame, Block->Code, Block->Load);
}

static int
AmlBlock(AML_FRAME *Frame, AML_STREAM Code, int Load)
{
    AML_BLOCK Block = {Frame, Code, Load};
    int Ok;
    if (!AmlEnter(Frame->Context))
        return 0;
    Ok = Frame->Context->RunBlock ? Frame->Context->RunBlock(AmlRunBlock, &Block) : AmlRunBlock(&Block);
    --Frame->Context->Depth;
    return Ok;
}

static int
AmlCall(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    AML_FRAME *Frame;
    AML_STREAM Body;
    AML_TABLE *Table;
    AML_LOCK *Locks = Context->Locks;
    uint32_t Escapes = Context->Escapes;
    unsigned Level = Context->SerialLevel;
    int Serialized, Success;

    if (Context->Loading && (Node->Value.Kind == AmlField ||
        (Node->Value.Kind == AmlMethod && !(Node->Flags & AML_PREDEFINED))))
        return 0;
    if (Node->Value.Kind == AmlField)
        return !Count && AmlFieldAccess(Context, Node, 0, Result);
    if (Node->Value.Kind == AmlIndirect)
        return !Count && AmlReadTarget(Context, Node->Value.Target, Result);
    if (Node->Value.Kind != AmlMethod)
    {
        *Result = Node->Value;
        if (Result->Kind == AmlString && (Node->Flags & AML_PREDEFINED))
            return !Count && AmlCopyLocal(Context, Result);
        return !Count && Result->Kind != AmlEmpty;
    }
    if (Count != (Node->Flags & 7))
        return 0;
    if (Node->Flags & AML_PREDEFINED)
    {
        int Supported;
        ASSERT(Count == 1);
        ASSERT(Args != NULL);
        if (Args[0].Kind != AmlString || !Args[0].Bytes)
        {
            Context->Error = AmlInvalidArgType;
            return 0;
        }
        Supported = AmlOsi(Args);
        if (Context->Interface)
            Supported = Context->Interface(Args, Supported);
        *Result = AmlInt(Supported ? UINT64_MAX : 0);
        return 1;
    }
    if ((Node->Flags & 8) && Level > Node->Flags >> 4)
    {
        Context->Error = AmlInvalidMutexLevel;
        return 0;
    }
    Frame = AmlAllocate(Context, sizeof(*Frame));
    if (!Frame)
        return 0;
    Frame->Context = Context;
    Frame->Scope = Node;
    Frame->Initialized = ((1u << Count) - 1) << 8;
    if (Count)
        memcpy(Frame->Slots + 8, Args, Count * sizeof(*Args));
    Body.At = Node->Value.Bytes;
    Body.End = Body.At + Node->Value.Size;
    Serialized = (Node->Flags & 8) && Node->Owner != Context;
    if (Serialized)
    {
        if (AmlClaim(Context, Node, UINT16_MAX) != AmlWaitGranted)
            return 0;
        if ((Node->Flags >> 4) > Level)
            Context->SerialLevel = Node->Flags >> 4;
    }
    if (Node->Table)
        ++Node->Pins;
    Frame->Active = 1;
    Frame->Caller = Context->Frame;
    Context->Frame = Frame;
    Table = Context->Table;
    Context->Table = NULL;
    Success = AmlBlock(Frame, Body, 0) && Frame->Flow <= 1;
    ASSERT(!Context->Table);
    Context->Table = Table;
    ASSERT(Context->Frame == Frame);
    Context->Frame = Frame->Caller;
    AmlEndFrame(Frame);
    if (Node->Table)
    {
        ASSERT(Node->Pins);
        --Node->Pins;
    }
    if (Serialized)
    {
        Context->SerialLevel = Level;
        AmlDrop(Context, Node);
    }
    if (!Success)
        return 0;
    *Result = Frame->Return;
    if (Context->Rewind && Context->Depth && Context->Locks == Locks && Context->Escapes == Escapes &&
        (Result->Kind == AmlEmpty || Result->Kind == AmlInteger))
    {
        if (Context->Frame && Context->Frame->Mark == Frame)
            Context->Frame->Mark = NULL;
        Context->Rewind(Context->Heap, Frame);
    }
    return 1;
}

int
AmlLoad(AML_CONTEXT *Context, const uint8_t *Code, size_t Length)
{
    AML_FRAME Frame = {0};
    AML_STREAM Body;
    int Success;
    Context->Fault = NULL;
    Context->Error = AmlNoError;
    ASSERT(!Context->Table);
    if (!Code || !Length || Length > UINT32_MAX)
        return 0;
    if (!Context->Root && !AmlInitialize(Context))
        return 0;
    Context->Budget = AML_LOAD_BUDGET;
    Context->Escapes = 0;
    Frame.Context = Context;
    Frame.Scope = Context->Root;
    Frame.Active = 1;
    Frame.Module = 1;
    Body.At = Code;
    Body.End = Code + Length;
    ASSERT(!Context->Locks);
    ASSERT(!Context->Frame);
    Success = AmlBlock(&Frame, Body, 1);
    ASSERT(!Context->Frame);
    AmlEndFrame(&Frame);
    AmlUnlock(Context, NULL);
    ASSERT(!Context->SerialLevel);
    return Success;
}

static int
AmlRunMethod(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result, int Names)
{
    int Success;

    Context->Error = AmlNoError;
    if (!Node || Count > 7 || (Count && !Args) || !Result)
        return 0;
    Context->Budget = Context->Allowance ? Context->Allowance : AML_METHOD_BUDGET;
    Context->Escapes = 0;
    Context->Fault = NULL;
    ASSERT(!Context->Locks);
    ASSERT(!Context->Frame);
    Success = AmlCall(Context, Node, Args, Count, Result);
    ASSERT(!Context->Frame);
    if (Success && Result->Kind == AmlPackage)
        Success = AmlWalkPackage(Context, Result, Names ? AmlPackageNames : AmlPackageResolve, NULL);
    AmlUnlock(Context, NULL);
    ASSERT(!Context->SerialLevel);
    return Success;
}

int
AmlEvaluate(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    return AmlRunMethod(Context, Node, Args, Count, Result, 0);
}

int
AmlEvaluateRequest(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    return AmlRunMethod(Context, Node, Args, Count, Result, 1);
}

static uint64_t
AmlDeviceStatus(AML_CONTEXT *Context, AML_NODE *Device)
{
    AML_NODE *Method = AmlChild(Device, "_STA");
    AML_VALUE Value;

    if (!Method)
        return AML_STATUS_DEFAULT;
    if (!AmlEvaluate(Context, Method, NULL, 0, &Value) || Value.Kind != AmlInteger)
        return 0;
    return Value.Number;
}

int
AmlInitializeDevices(AML_CONTEXT *Context)
{
    AML_NODE *Root = Context->Root, *Node, *Method, *System;
    AML_VALUE Result;
    uint64_t Status;
    int Success = 1, Descend;

    ASSERT(Root != NULL);
    ASSERT(!Context->Depth);
    System = AmlChild(Root, "_SB_");
    Method = AmlChild(Root, "_INI");
    if (Method && !AmlEvaluate(Context, Method, NULL, 0, &Result))
        Success = 0;
    Method = System ? AmlChild(System, "_INI") : NULL;
    if (Method && !AmlEvaluate(Context, Method, NULL, 0, &Result))
        Success = 0;
    Node = Root->Child;
    while (Node)
    {
        Descend = Node->Value.Kind == AmlScope;
        if (Node->Value.Kind == AmlDevice || Node->Value.Kind == AmlProcessor || Node->Value.Kind == AmlThermal)
        {
            Status = Node == System || Node->Value.Kind == AmlThermal ? AML_STATUS_DEFAULT : AmlDeviceStatus(Context, Node);
            /* Windows 11 initializes nothing below a device that is functional but not present. */
            Descend = (Status & AML_STATUS_PRESENT) != 0;
            Method = Node != System && Descend ? AmlChild(Node, "_INI") : NULL;
            if (Method && !AmlEvaluate(Context, Method, NULL, 0, &Result))
                Success = 0;
        }
        if (Descend && Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node != Root && !Node->Next)
            Node = Node->Parent;
        Node = Node == Root ? NULL : Node->Next;
    }
    return Success;
}
