/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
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

typedef struct
{
    AML_CONTEXT *Context;
    AML_NODE *Scope;
    AML_NODE Private;
    AML_VALUE Slots[15];
    AML_VALUE Return;
    unsigned Flow;
} AML_FRAME;

typedef struct
{
    AML_VALUE *Slot;
    AML_NODE *Field;
    uint8_t *Byte;
    int Local;
} AML_TARGET;

static int AmlTerm(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value);
static int AmlBlock(AML_FRAME *Frame, AML_STREAM Code, int Load);
static int AmlCall(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result);

static void *
AmlAllocate(AML_CONTEXT *Context, size_t Size)
{
    void *Data = Context->Allocate(Context->Heap, Size);
    if (Data)
        memset(Data, 0, Size);
    return Data;
}

static int
AmlEnter(AML_CONTEXT *Context)
{
    if (!Context->Budget || Context->Depth >= 48 || (Context->StackAvailable && !Context->StackAvailable()))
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
            return Node;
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

static AML_NODE *
AmlNew(AML_CONTEXT *Context, AML_NODE *Scope, const char *Name)
{
    AML_NODE *Node = AmlAllocate(Context, sizeof(*Node));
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

typedef struct _AML_PATH
{
    AML_NODE *Scope;
    const char *Segments;
    unsigned Count, Search;
} AML_PATH;

typedef struct _AML_CONNECTION
{
    AML_VALUE Resource;
    uint32_t Start;
} AML_CONNECTION;

static int
AmlParsePath(AML_FRAME *Frame, AML_STREAM *Stream, AML_PATH *Path, int Create)
{
    unsigned I;
    Path->Scope = Frame->Scope;
    Path->Search = !Create;
    Path->Count = 1;

    if (Stream->At == Stream->End)
        return 0;
    if (*Stream->At == 0x5c)
    {
        Path->Scope = Frame->Context->Root;
        Stream->At++;
        Path->Search = 0;
    }
    else while (Stream->At < Stream->End && *Stream->At == '^')
    {
        if (!Path->Scope->Parent)
            return 0;
        Path->Scope = Path->Scope->Parent;
        Stream->At++;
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
    if (Path->Search && AmlChild(&Frame->Private, Path->Segments))
    {
        Path->Scope = &Frame->Private;
        Path->Search = 0;
    }
    return 1;
}

static AML_NODE *
AmlLookup(AML_CONTEXT *Context, const AML_PATH *Path, int Create)
{
    AML_NODE *Scope = Path->Scope, *Node;
    size_t I;

    ASSERT(!Path->Search || Path->Count == 1);
    for (I = 0; I < Path->Count; I++)
    {
        const char *Name = Path->Segments + I * 4;
        for (;;)
        {
            Node = AmlChild(Scope, Name);
            if (Node || !Path->Search || !Scope->Parent)
                break;
            Scope = Scope->Parent;
        }
        if (!Node && Create)
            Node = AmlNew(Context, Scope, Name);
        if (!Node)
            return NULL;
        Scope = Node;
    }
    return Scope;
}

static AML_NODE *
AmlName(AML_FRAME *Frame, AML_STREAM *Stream, int Create)
{
    AML_PATH Path;
    if (!AmlParsePath(Frame, Stream, &Path, Create))
        return NULL;
    return AmlLookup(Frame->Context, &Path, Create);
}

static AML_NODE *
AmlDeclare(AML_FRAME *Frame, AML_STREAM *Stream, int Load)
{
    AML_NODE *Scope = Load ? Frame->Scope : &Frame->Private;
    const char *Name = (const char *)Stream->At;

    if (Stream->End - Stream->At < 4 || !AmlValidName(Stream->At) || AmlChild(Scope, Name))
        return NULL;
    Stream->At += 4;
    return AmlNew(Frame->Context, Scope, Name);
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
    Node = AmlLookup(Context, Element->Path, 0);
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
AmlExportPackage(AML_CONTEXT *Context, AML_VALUE *Value)
{
    AML_VALUE *Items = Value->Items, *Copy = NULL, Item;
    unsigned I;

    ASSERT(Value->Kind == AmlPackage);
    if (!AmlEnter(Context))
        return 0;
    if ((Value->Size && !Items) || Value->Size > Context->Budget)
        goto Fail;
    Context->Budget -= Value->Size;
    for (I = 0; I < Value->Size; I++)
    {
        if (!AmlResolve(Context, Items + I, &Item))
            goto Fail;
        if (Item.Kind == AmlReference && Items[I].Kind == AmlPending && Items[I].Path->Search)
        {
            ASSERT(Items[I].Path->Count == 1);
            ASSERT(Item.Object != NULL);
            Item.Size = sizeof(Item.Object->Name);
        }
        if (Item.Kind == AmlPackage && !AmlExportPackage(Context, &Item))
            goto Fail;
        if (Items[I].Kind == AmlPending || (Item.Kind == AmlPackage && Items[I].Items != Item.Items))
        {
            if (!Copy)
            {
                Copy = AmlAllocate(Context, Value->Size * sizeof(*Copy));
                if (!Copy)
                    goto Fail;
                memcpy(Copy, Items, Value->Size * sizeof(*Copy));
            }
            Copy[I] = Item;
        }
    }
    if (Copy)
        Value->Items = Copy;
    --Context->Depth;
    return 1;

Fail:
    --Context->Depth;
    return 0;
}

static AML_VALUE
AmlInt(uint64_t Number)
{
    AML_VALUE Value = {AmlInteger, 0, {Number}};
    return Value;
}

static int
AmlNumber(AML_FRAME *Frame, AML_STREAM *Stream, uint64_t *Number)
{
    AML_VALUE Value;
    if (!AmlTerm(Frame, Stream, &Value) || Value.Kind != AmlInteger)
        return 0;
    *Number = Value.Number;
    return 1;
}

#define AML_FIELD_BUFFER 0x100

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
        Template = AmlLookup(Context, Resource->Path, 0);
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
    Controller = AmlPath(Region->Parent, (const char *)Data + Source, End - Source - 1);
    if (!Controller || Controller->Value.Kind != AmlDevice)
        return 0;
    Mask = Width == 64 ? UINT64_MAX : (UINT64_C(1) << Width) - 1;
    Bits = Write ? Value->Number & Mask : 0;
    if (!Context->Gpio(Controller, Data, Length, Index, Width, Write, &Bits))
        return 0;
    if (!Write)
        *Value = AmlInt(Bits & Mask);
    return 1;
}

static int
AmlFieldAccess(AML_CONTEXT *Context, AML_NODE *Field, int Write, AML_VALUE *Value)
{
    AML_NODE *Region = Field->Value.Object;
    unsigned Width = Field->Value.Size, Access = Field->Flags & 15, Update = Field->Flags & 0x60;
    unsigned Size, Unit, UnitBits, Shift, Count, Bits, Position, I;
    uint64_t Offset, Word;
    uint8_t Integer[8] = {0}, *Bytes;

    ASSERT(Field->Value.Kind == AmlField);
    if (!Region || !Width || Update == 0x60)
        return 0;
    if (Region->Value.Kind == AmlRegion && (Region->Space == 8 || Region->Space == 9))
        return AmlConnectedField(Context, Field, Write, Value);
    if (Access > 4)
        return 0;
    if (Region->Value.Kind == AmlRegion)
    {
        if (!Context->Access)
            return 0;
    }
    else if (Region->Value.Kind != AmlBuffer)
        return 0;
    Unit = Access ? 1u << (Access - 1) : 1;
    UnitBits = Unit * 8;
    Offset = (Field->Address / 8) & ~(uint64_t)(Unit - 1);
    Shift = (unsigned)(Field->Address % UnitBits);
    Count = (unsigned)(((uint64_t)Width + Shift + UnitBits - 1) / UnitBits);
    if (Offset > Region->Value.Size || Count > (Region->Value.Size - Offset) / Unit ||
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
    else if (Value->Kind == AmlBuffer)
    {
        Bytes = Value->Bytes;
        Size = Value->Size;
    }
    else
        return 0;

    Position = 0;
    while (Position < Width)
    {
        Bits = UnitBits - Shift;
        if (Bits > Width - Position)
            Bits = Width - Position;
        ASSERT(Bits > 0);
        ASSERT(Offset + Unit <= Region->Value.Size);
        Word = 0;
        if (Region->Value.Kind == AmlBuffer)
        {
            ASSERT(Unit == 1);
            Word = Region->Value.Bytes[Offset];
        }
        else if (!Write || (Bits != UnitBits && !Update))
        {
            if (!Context->Access(Region, Offset, Unit, 0, &Word))
                return 0;
        }
        else if (Update == 0x20)
            Word = UINT64_MAX >> (64 - UnitBits);
        AmlTransferBits(Bytes, Size, Position, Shift, Bits, Write, &Word);
        if (Write)
        {
            if (Region->Value.Kind == AmlBuffer)
                Region->Value.Bytes[Offset] = (uint8_t)Word;
            else if (!Context->Access(Region, Offset, Unit, 1, &Word))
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

static int
AmlTarget(AML_FRAME *Frame, AML_STREAM *Stream, AML_TARGET *Target)
{
    AML_NODE *Node;
    AML_VALUE Value;
    uint64_t Index;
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
    if (Op == 0x88)
    {
        Stream->At++;
        if (Stream->At == Stream->End)
            return 0;
        Op = *Stream->At;
        if (!AmlTerm(Frame, Stream, &Value) || !AmlNumber(Frame, Stream, &Index) ||
            Index >= Value.Size || Stream->At == Stream->End || *Stream->At != 0)
            return 0;
        Stream->At++;
        if (Value.Kind == AmlPackage)
        {
            Target->Local = Op >= 0x60 && Op <= 0x67;
            Target->Slot = &Value.Items[Index];
        }
        else if (Value.Kind == AmlBuffer)
            Target->Byte = &Value.Bytes[Index];
        else
            return 0;
        return 1;
    }
    Node = AmlName(Frame, Stream, 0);
    if (!Node)
        return 0;
    if (Node->Value.Kind == AmlField)
        Target->Field = Node;
    else if (Node->Value.Kind == AmlInteger)
        Target->Slot = &Node->Value;
    else
        return 0;
    return 1;
}

static int
AmlCopyLocal(AML_CONTEXT *Context, AML_VALUE *Value)
{
    AML_VALUE *Items;
    uint8_t *Bytes;
    unsigned I;

    if (Value->Kind == AmlBuffer && Value->Size)
    {
        Bytes = AmlAllocate(Context, Value->Size);
        if (!Bytes)
            return 0;
        memcpy(Bytes, Value->Bytes, Value->Size);
        Value->Bytes = Bytes;
    }
    if (Value->Kind != AmlPackage || !Value->Size)
        return 1;
    if (!Value->Items || !AmlEnter(Context))
        return 0;
    ASSERT(Context->Depth != 0);
    if (Value->Size > Context->Budget)
        goto Fail;
    Context->Budget -= Value->Size;
    Items = AmlAllocate(Context, Value->Size * sizeof(*Items));
    if (!Items)
        goto Fail;
    for (I = 0; I < Value->Size; ++I)
    {
        Items[I] = Value->Items[I];
        if (!AmlCopyLocal(Context, Items + I))
            goto Fail;
    }
    Value->Items = Items;
    --Context->Depth;
    return 1;

Fail:
    --Context->Depth;
    return 0;
}

static int
AmlWrite(AML_CONTEXT *Context, const AML_TARGET *Target, AML_VALUE Value)
{
    if (Target->Field)
        return AmlFieldAccess(Context, Target->Field, 1, &Value);
    if (!Target->Local && Value.Kind != AmlInteger)
        return 0;
    if (Target->Byte)
        *Target->Byte = (uint8_t)Value.Number;
    if (Target->Slot)
    {
        if (Target->Local && !AmlCopyLocal(Context, &Value))
            return 0;
        *Target->Slot = Value;
    }
    return 1;
}

static int
AmlStore(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE Value)
{
    AML_TARGET Target;
    if (Stream->End - Stream->At >= 2 && Stream->At[0] == 0x5b && Stream->At[1] == 0x31)
    {
        Stream->At += 2;
        return 1;
    }
    return AmlTarget(Frame, Stream, &Target) && AmlWrite(Frame->Context, &Target, Value);
}

static int
AmlObjectType(AML_FRAME *Frame, AML_STREAM *Stream, uint64_t *Type)
{
    const AML_VALUE *Value;
    AML_NODE *Node;
    unsigned Op;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (Op >= 0x60 && Op <= 0x6e)
    {
        Stream->At++;
        Value = &Frame->Slots[Op - 0x60];
        if (Value->Kind == AmlReference && Value->Object)
            Value = &Value->Object->Value;
    }
    else if (Stream->End - Stream->At >= 2 && Op == 0x5b && Stream->At[1] == 0x31)
    {
        Stream->At += 2;
        *Type = 16;
        return 1;
    }
    else
    {
        Node = AmlName(Frame, Stream, 0);
        if (!Node)
            return 0;
        Value = &Node->Value;
    }
    switch (Value->Kind)
    {
        case AmlEmpty:     *Type = 0; break;
        case AmlInteger:   *Type = 1; break;
        case AmlString:    *Type = 2; break;
        case AmlBuffer:    *Type = 3; break;
        case AmlPackage:   *Type = 4; break;
        case AmlField:
            ASSERT(Value->Object != NULL);
            *Type = Value->Object->Value.Kind == AmlBuffer ? 14 : 5;
            break;
        case AmlDevice:    *Type = 6; break;
        case AmlEvent:     *Type = 7; break;
        case AmlMethod:    *Type = 8; break;
        case AmlMutex:     *Type = 9; break;
        case AmlRegion:    *Type = 10; break;
        case AmlPower:     *Type = 11; break;
        case AmlThermal:   *Type = 13; break;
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
        Context->Error = AmlInvalidArgType;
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
    uint32_t Count = Length == UINT64_MAX ? 0 : (uint32_t)Length;
    const uint8_t *End;

    if (Source->Kind != AmlBuffer)
    {
        Context->Error = AmlInvalidArgType;
        return 0;
    }
    if (Source->Size && !Source->Bytes)
        return 0;
    if (!Count && Source->Size)
    {
        End = memchr(Source->Bytes, 0, Source->Size);
        if (!End)
        {
            Context->Error = AmlFatal;
            return 0;
        }
        Count = (uint32_t)(End - Source->Bytes);
    }
    if (Count > Source->Size || Count == UINT32_MAX)
    {
        Context->Error = AmlFatal;
        return 0;
    }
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
AmlToInteger(const AML_VALUE *Source, uint64_t *Number)
{
    uint64_t Result = 0;
    unsigned I = 0, Base = 10, Digit;

    if (Source->Kind == AmlInteger)
    {
        *Number = Source->Number;
        return 1;
    }
    if (Source->Kind == AmlBuffer)
    {
        AML_STREAM Bytes;
        if (!Source->Size)
            return 0;
        Bytes.At = Source->Bytes;
        Bytes.End = Bytes.At + Source->Size;
        return AmlRead(&Bytes, Source->Size < 8 ? Source->Size : 8, Number);
    }
    if (Source->Kind != AmlString || Source->Size < 2)
        return 0;
    if (Source->Bytes[0] == '0' && (Source->Bytes[1] == 'x' || Source->Bytes[1] == 'X'))
    {
        I = 2;
        Base = 16;
    }
    if (I >= Source->Size - 1)
        return 0;
    for (; I < Source->Size - 1; ++I)
    {
        unsigned Ch = Source->Bytes[I];
        if (Ch >= '0' && Ch <= '9')
            Digit = Ch - '0';
        else if (Base == 16 && Ch >= 'a' && Ch <= 'f')
            Digit = Ch - 'a' + 10;
        else if (Base == 16 && Ch >= 'A' && Ch <= 'F')
            Digit = Ch - 'A' + 10;
        else
            return 0;
        if (Result > (UINT64_MAX - Digit) / Base)
            return 0;
        Result = Result * Base + Digit;
    }
    *Number = Result;
    return 1;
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
AmlOperand(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_STREAM Body;
    AML_NODE *Node;
    AML_VALUE Left, Right, *Args;
    uint64_t A, B, C = 0;
    unsigned Op, I, Count;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At++;
    if (Op >= 0x60 && Op <= 0x6e)
    {
        *Value = Frame->Slots[Op - 0x60];
        return Value->Kind != AmlEmpty || (Op <= 0x67 && Value == &Frame->Return);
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
            return 1;
        }
        case 0x11:
        case 0x12:
        case 0x13:
            if (!AmlBody(Stream, &Body))
                return 0;
            if (Op == 0x12 ? !AmlRead(&Body, 1, &A) : !AmlNumber(Frame, &Body, &A))
                return 0;
            if (Op == 0x11)
            {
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
            }
            if (A > 65535)
                return 0;
            Value->Kind = AmlPackage;
            Value->Size = (uint32_t)A;
            Value->Items = AmlAllocate(Context, ((size_t)A + 1) * sizeof(AML_VALUE));
            if (!Value->Items)
                return 0;
            for (I = 0; I < A && Body.At < Body.End; I++)
            {
                if (!AmlPackageElement(Frame, &Body, &Value->Items[I]))
                    return 0;
            }
            return Body.At == Body.End;
        case 0x5b:
            if (Stream->At == Stream->End)
                return 0;
            Op = *Stream->At++;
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
            return AmlTerm(Frame, Stream, Value) && AmlStore(Frame, Stream, *Value);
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
            if (!AmlTarget(Frame, Stream, &Target))
                return 0;
            if (Target.Field)
            {
                if (!AmlFieldAccess(Context, Target.Field, 0, &Left))
                    return 0;
            }
            else if (!Target.Slot || !AmlResolve(Context, Target.Slot, &Left))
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
            return AmlTerm(Frame, Stream, Value);
        case 0x87:
            if (!AmlTerm(Frame, Stream, &Left))
                return 0;
            if (Left.Kind != AmlString && Left.Kind != AmlBuffer && Left.Kind != AmlPackage)
            {
                Context->Error = AmlInvalidArgType;
                return 0;
            }
            ASSERT(Left.Kind != AmlString || Left.Size != 0);
            Value->Number = Left.Size - (Left.Kind == AmlString);
            return 1;
        case 0x88:
            if (!AmlTerm(Frame, Stream, &Left) || !AmlNumber(Frame, Stream, &A) || A >= Left.Size)
                return 0;
            if (Left.Kind == AmlPackage)
            {
                if (!AmlResolve(Context, Left.Items + A, Value) || Value->Kind == AmlEmpty)
                    return 0;
            }
            else if (Left.Kind == AmlBuffer || Left.Kind == AmlString)
                Value->Number = Left.Bytes[A];
            else
                return 0;
            return AmlStore(Frame, Stream, *Value);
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
            if (Op >= 0x93 && (Left.Kind == AmlBuffer || Left.Kind == AmlString))
            {
                int Order;
                if (Right.Kind != Left.Kind)
                    return Op == 0x93;
                Count = Left.Size < Right.Size ? Left.Size : Right.Size;
                Order = Count ? memcmp(Left.Bytes, Right.Bytes, Count) : 0;
                if (!Order)
                    Order = (Left.Size > Right.Size) - (Left.Size < Right.Size);
                C = Op == 0x93 ? Order == 0 : Op == 0x94 ? Order > 0 : Order < 0;
            }
            else
            {
                if (Left.Kind != AmlInteger || Right.Kind != AmlInteger)
                    return 0;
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
            return AmlTerm(Frame, Stream, &Left) && AmlToInteger(&Left, &Value->Number) &&
                   AmlStore(Frame, Stream, *Value);
        case 0x9c:
            if (!AmlTerm(Frame, Stream, &Left) || !AmlNumber(Frame, Stream, &A) ||
                !AmlToString(Context, &Left, A, Value))
                return 0;
            /* Windows 11 clears an explicit Local target but returns the string to the enclosing expression. */
            if (Stream->At != Stream->End && *Stream->At >= 0x60 && *Stream->At <= 0x67)
                return AmlStore(Frame, Stream, (AML_VALUE){0});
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
            Node = AmlName(Frame, Stream, 0);
            if (!Node)
                return 0;
            if (Node->Value.Kind == AmlDevice || Node->Value.Kind == AmlPower || Node->Value.Kind == AmlProcessor)
            {
                Value->Kind = AmlReference;
                Value->Object = Node;
                return 1;
            }
            Count = Node->Value.Kind == AmlMethod ? Node->Flags & 7 : 0;
            Args = NULL;
            if (Count)
            {
                Args = AmlAllocate(Context, Count * sizeof(*Args));
                if (!Args)
                    return 0;
                for (I = 0; I < Count; ++I)
                    if (!AmlTerm(Frame, Stream, Args + I))
                        return 0;
            }
            return AmlCall(Context, Node, Args, Count, Value);
    }
}

static int
AmlTerm(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE *Value)
{
    const uint8_t *Start = Stream->At;
    int Ok;
    if (!AmlEnter(Frame->Context))
        return 0;
    Ok = AmlOperand(Frame, Stream, Value);
    if (!Ok && !Frame->Context->Fault)
        Frame->Context->Fault = Start;
    --Frame->Context->Depth;
    return Ok;
}

static int
AmlFields(AML_FRAME *Frame, AML_STREAM Body)
{
    AML_NODE *Region = AmlName(Frame, &Body, 0), *Node;
    AML_CONNECTION *Connection = NULL;
    uint32_t Bits, Offset = 0;
    unsigned Flags;

    if (!Region || Region->Value.Kind != AmlRegion || Body.At == Body.End)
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
            Connection = AmlAllocate(Frame->Context, sizeof(*Connection));
            if (!Connection || !AmlPackageElement(Frame, &Body, &Connection->Resource))
                return 0;
            if (Connection->Resource.Kind != AmlBuffer && Connection->Resource.Kind != AmlPending)
                return 0;
            Connection->Start = Offset;
            continue;
        }
        else if (*Body.At == 1 || *Body.At == 3)
        {
            unsigned Size = *Body.At == 1 ? 3 : 4;
            if ((unsigned)(Body.End - Body.At) < Size || (Body.At[1] & 15) > 5)
                return 0;
            Flags = (Flags & 0xf0) | (Body.At[1] & 15);
            Body.At += Size;
            continue;
        }
        else
        {
            Node = AmlDeclare(Frame, &Body, 1);
            if (!Node)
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
            Node->Flags = Flags;
            Node->Connection = Connection;
        }
        Offset += Bits;
    }
    return 1;
}

static int
AmlStatements(AML_FRAME *Frame, AML_STREAM Code, int Load)
{
    AML_CONTEXT *Context = Frame->Context;
    AML_STREAM Body, Loop;
    AML_NODE *Node, *Parent;
    AML_VALUE Value;
    unsigned Op, Width;
    uint64_t A, B;

    while (Code.At < Code.End && !Frame->Flow)
    {
        const uint8_t *Start = Code.At;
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
            case 0x08:
                Node = Load ? AmlName(Frame, &Code, 1) : AmlDeclare(Frame, &Code, 0);
                if (!Node || Node->Value.Kind != AmlEmpty ||
                    !AmlTerm(Frame, &Code, &Node->Value))
                    goto Fail;
                break;
            case 0x10:
            case 0x14:
            case 0x5b82:
            case 0x5b83:
            case 0x5b84:
            case 0x5b85:
                if (!Load || !AmlBody(&Code, &Body))
                    goto Fail;
                Node = AmlName(Frame, &Body, 1);
                if (!Node)
                    goto Fail;
                if (Op == 0x14)
                {
                    if (Body.At == Body.End || Node->Value.Kind != AmlEmpty)
                        goto Fail;
                    Node->Flags = *Body.At++;
                    Node->Value.Kind = AmlMethod;
                    Node->Value.Bytes = (uint8_t *)Body.At;
                    Node->Value.Size = (uint32_t)(Body.End - Body.At);
                    break;
                }
                if (Op != 0x10 && Node->Value.Kind != AmlEmpty && Node->Value.Kind != AmlScope)
                    goto Fail;
                if (Op == 0x10 && Node->Value.Kind == AmlEmpty)
                    Node->Value.Kind = AmlScope;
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
                    goto Fail;
                Frame->Scope = Parent;
                break;
            case 0x5b01:
            case 0x5b02:
                Node = Load ? AmlName(Frame, &Code, 1) : NULL;
                if (!Node || Node->Value.Kind != AmlEmpty)
                    goto Fail;
                Node->Value.Kind = Op == 0x5b01 ? AmlMutex : AmlEvent;
                if (Op == 0x5b01 && !AmlRead(&Code, 1, &Node->Address))
                    goto Fail;
                break;
            case 0x5b80:
                Node = Load ? AmlName(Frame, &Code, 1) : NULL;
                if (!Node || Code.At == Code.End || Node->Value.Kind != AmlEmpty)
                    goto Fail;
                Node->Space = *Code.At++;
                if (!AmlNumber(Frame, &Code, &Node->Address) || !AmlNumber(Frame, &Code, &A) ||
                    A > UINT32_MAX || A > UINT64_MAX - Node->Address)
                    goto Fail;
                Node->Value.Kind = AmlRegion;
                Node->Value.Size = (uint32_t)A;
                break;
            case 0x5b81:
                if (!Load || !AmlBody(&Code, &Body) || !AmlFields(Frame, Body))
                    goto Fail;
                break;
            case 0x86:
                Node = AmlName(Frame, &Code, 0);
                if (Load || !Node || (Node->Value.Kind != AmlDevice && Node->Value.Kind != AmlProcessor &&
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
                    if (!AmlNumber(Frame, &Code, &B) || !B || B > UINT32_MAX)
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
                if (A >= (uint64_t)Value.Size * 8 || Width > (uint64_t)Value.Size * 8 - A)
                    goto Fail;
                Node = AmlDeclare(Frame, &Code, Load);
                if (!Node)
                    goto Fail;
                Parent = AmlAllocate(Context, sizeof(*Parent));
                if (!Parent)
                    goto Fail;
                Parent->Value = Value;
                Node->Value.Kind = AmlField;
                Node->Value.Object = Parent;
                Node->Value.Size = Width;
                Node->Flags = Op == 0x5b13 ? AML_FIELD_BUFFER : 0;
                Node->Address = A;
                break;
            case 0x15:
                if (!Load || !AmlName(Frame, &Code, 1) || !AmlRead(&Code, 2, &A))
                    goto Fail;
                break;
            case 0xa0:
            case 0xa2:
                if (!AmlBody(&Code, &Loop))
                    goto Fail;
                do
                {
                    Body = Loop;
                    if (!AmlNumber(Frame, &Body, &B))
                        goto Fail;
                    if (!B)
                        break;
                    if (!AmlBlock(Frame, Body, Load))
                        goto Fail;
                    if (Frame->Flow == 3 && Op == 0xa2)
                        Frame->Flow = 0;
                } while (Op == 0xa2 && !Frame->Flow);
                if (Op == 0xa2 && Frame->Flow == 2)
                    Frame->Flow = 0;
                if (Op == 0xa0 && Code.At < Code.End && *Code.At == 0xa1)
                {
                    Code.At++;
                    if (!AmlBody(&Code, &Body) || (!B && !AmlBlock(Frame, Body, Load)))
                        goto Fail;
                }
                break;
            case 0xa3:
                break;
            case 0xa4:
                if (Load || !AmlTerm(Frame, &Code, &Frame->Return))
                    goto Fail;
                Frame->Flow = 1;
                break;
            case 0xa5:
            case 0x9f:
                if (Load)
                    goto Fail;
                Frame->Flow = Op == 0xa5 ? 2 : 3;
                break;
            default:
                Code.At = Start;
                if (Load || !AmlTerm(Frame, &Code, &Value))
                    goto Fail;
                break;
        }
        continue;
Fail:
        if (!Context->Fault)
            Context->Fault = Start;
        return 0;
    }
    return 1;
}

static int
AmlBlock(AML_FRAME *Frame, AML_STREAM Code, int Load)
{
    int Ok;
    if (!AmlEnter(Frame->Context))
        return 0;
    Ok = AmlStatements(Frame, Code, Load);
    --Frame->Context->Depth;
    return Ok;
}

static int
AmlCall(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    AML_FRAME *Frame;
    AML_STREAM Body;

    if (Node->Value.Kind == AmlField)
        return !Count && AmlFieldAccess(Context, Node, 0, Result);
    if (Node->Value.Kind != AmlMethod)
    {
        *Result = Node->Value;
        return !Count && Result->Kind != AmlEmpty;
    }
    if (Count != (Node->Flags & 7))
        return 0;
    Frame = AmlAllocate(Context, sizeof(*Frame));
    if (!Frame)
        return 0;
    Frame->Context = Context;
    Frame->Scope = Node->Parent;
    if (Count)
        memcpy(Frame->Slots + 8, Args, Count * sizeof(*Args));
    Body.At = Node->Value.Bytes;
    Body.End = Body.At + Node->Value.Size;
    if (!AmlBlock(Frame, Body, 0) || Frame->Flow > 1)
        return 0;
    *Result = Frame->Return;
    return 1;
}

int
AmlLoad(AML_CONTEXT *Context, const uint8_t *Code, size_t Length)
{
    AML_FRAME Frame = {0};
    AML_STREAM Body;
    if (!Code || !Length || Length > UINT32_MAX)
        return 0;
    if (!Context->Root)
        Context->Root = AmlAllocate(Context, sizeof(*Context->Root));
    if (!Context->Root)
        return 0;
    Context->Budget = 1000000;
    Context->Fault = NULL;
    Context->Error = AmlNoError;
    Frame.Context = Context;
    Frame.Scope = Context->Root;
    Body.At = Code;
    Body.End = Code + Length;
    return AmlBlock(&Frame, Body, 1);
}

int
AmlEvaluate(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    Context->Error = AmlNoError;
    if (!Node || Count > 7 || (Count && !Args) || !Result)
        return 0;
    Context->Budget = 100000;
    Context->Fault = NULL;
    if (!AmlCall(Context, Node, Args, Count, Result))
        return 0;
    return Result->Kind != AmlPackage || AmlExportPackage(Context, Result);
}
