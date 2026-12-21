/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bounded ACPI 6.6 AML namespace loader and interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <string.h>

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

static AML_NODE *
AmlName(AML_FRAME *Frame, AML_STREAM *Stream, int Create)
{
    AML_NODE *Scope = Frame->Scope, *Node = NULL;
    const char *Name;
    unsigned Count = 1, Search = !Create;

    if (Stream->At == Stream->End)
        return NULL;
    if (*Stream->At == 0x5c)
    {
        Scope = Frame->Context->Root;
        Stream->At++;
        Search = 0;
    }
    else while (Stream->At < Stream->End && *Stream->At == '^')
    {
        if (!Scope->Parent)
            return NULL;
        Scope = Scope->Parent;
        Stream->At++;
        Search = 0;
    }
    if (Stream->At == Stream->End)
        return NULL;
    if (*Stream->At == 0)
    {
        Stream->At++;
        return Scope;
    }
    if (*Stream->At == 0x2e)
    {
        Count = 2;
        Stream->At++;
    }
    else if (*Stream->At == 0x2f)
    {
        ++Stream->At;
        if (Stream->At == Stream->End)
            return NULL;
        Count = *Stream->At++;
        if (!Count)
            return NULL;
    }
    if ((size_t)(Stream->End - Stream->At) < (size_t)Count * 4)
        return NULL;
    if (Count > 1)
        Search = 0;
    while (Count--)
    {
        if (!AmlValidName(Stream->At))
            return NULL;
        Name = (const char *)Stream->At;
        Stream->At += 4;
        Node = Search ? AmlChild(&Frame->Private, Name) : NULL;
        while (!Node)
        {
            Node = AmlChild(Scope, Name);
            if (Node || !Search || !Scope->Parent)
                break;
            Scope = Scope->Parent;
        }
        if (!Node && Create)
            Node = AmlNew(Frame->Context, Scope, Name);
        if (!Node)
            return NULL;
        Scope = Node;
        Node = NULL;
    }
    return Scope;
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

static int
AmlFieldAccess(AML_CONTEXT *Context, AML_NODE *Field, int Write, uint64_t *Data)
{
    AML_NODE *Region = Field->Value.Object;
    unsigned Width = Field->Value.Size, Shift = Field->Address & 7;
    uint64_t Offset = Field->Address / 8, Word = 0, Mask;
    unsigned Bytes = 1, Index;

    if (!Width || Width > 64 - Shift || !Region)
        return 0;
    while (Bytes * 8 < Width + Shift)
        Bytes *= 2;
    if (Region->Value.Kind == AmlRegion && (Field->Flags & 15))
    {
        unsigned Access = Field->Flags & 15;
        if (Access > 4)
            return 0;
        Bytes = 1u << (Access - 1);
        Shift += (unsigned)(Offset % Bytes) * 8;
        Offset &= ~(uint64_t)(Bytes - 1);
        if (Width + Shift > Bytes * 8)
            return 0;
    }
    if (Bytes > Region->Value.Size || Offset > Region->Value.Size - Bytes)
        return 0;
    Mask = (Width == 64 ? UINT64_MAX : ((uint64_t)1 << Width) - 1) << Shift;
    if (Region->Value.Kind == AmlBuffer)
    {
        for (Index = 0; Index < Bytes; Index++)
            Word |= (uint64_t)Region->Value.Bytes[Offset + Index] << (8 * Index);
    }
    else if (Region->Value.Kind == AmlRegion && Context->Access)
    {
        if (Write && (Field->Flags & 0x60))
            Word = (Field->Flags & 0x60) == 0x20 ? UINT64_MAX : 0;
        else if ((!Write || Width != Bytes * 8) && !Context->Access(Region, Offset, Bytes, 0, &Word))
            return 0;
    }
    else
        return 0;
    if (!Write)
    {
        *Data = (Word & Mask) >> Shift;
        return 1;
    }
    Word = (Word & ~Mask) | ((*Data << Shift) & Mask);
    if (Region->Value.Kind == AmlRegion)
        return Context->Access(Region, Offset, Bytes, 1, &Word);
    for (Index = 0; Index < Bytes; Index++)
        Region->Value.Bytes[Offset + Index] = (uint8_t)(Word >> (8 * Index));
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
        if (!AmlTerm(Frame, Stream, &Value) || !AmlNumber(Frame, Stream, &Index) ||
            Index >= Value.Size || Stream->At == Stream->End || *Stream->At != 0)
            return 0;
        Stream->At++;
        if (Value.Kind == AmlPackage)
            Target->Slot = &Value.Items[Index];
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
AmlStore(AML_FRAME *Frame, AML_STREAM *Stream, AML_VALUE Value)
{
    AML_TARGET Target;
    if (!AmlTarget(Frame, Stream, &Target))
        return 0;
    if (Target.Field)
        return Value.Kind == AmlInteger && AmlFieldAccess(Frame->Context, Target.Field, 1, &Value.Number);
    if (Target.Byte)
    {
        if (Value.Kind != AmlInteger)
            return 0;
        *Target.Byte = (uint8_t)Value.Number;
    }
    if (Target.Slot)
    {
        if (!Target.Local && Value.Kind != AmlInteger)
            return 0;
        *Target.Slot = Value;
    }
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
        return Value->Kind != AmlEmpty;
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
                if (!AmlTerm(Frame, &Body, &Value->Items[I]))
                    return 0;
            }
            return Body.At == Body.End;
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
            AML_STREAM Dest = *Stream;
            if (!AmlNumber(Frame, Stream, &A))
                return 0;
            Value->Number = Op == 0x75 ? A + 1 : A - 1;
            return AmlStore(Frame, &Dest, *Value) && Dest.At == Stream->At;
        }
        case 0x83:
            return AmlTerm(Frame, Stream, Value);
        case 0x87:
            if (!AmlTerm(Frame, Stream, &Left))
                return 0;
            Value->Number = Left.Size - (Left.Kind == AmlString);
            return 1;
        case 0x88:
            if (!AmlTerm(Frame, Stream, &Left) || !AmlNumber(Frame, Stream, &A) || A >= Left.Size)
                return 0;
            if (Left.Kind == AmlPackage)
                *Value = Left.Items[A];
            else if (Left.Kind == AmlBuffer || Left.Kind == AmlString)
                Value->Number = Left.Bytes[A];
            else
                return 0;
            return AmlStore(Frame, Stream, *Value);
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
            if (Op == 0x93 && (Left.Kind == AmlBuffer || Left.Kind == AmlString))
                C = Right.Kind == Left.Kind && Left.Size == Right.Size && !memcmp(Left.Bytes, Right.Bytes, Left.Size);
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
    uint32_t Bits, Offset = 0;
    unsigned Flags;

    if (!Region || Body.At == Body.End)
        return 0;
    Flags = *Body.At++;
    while (Body.At < Body.End)
    {
        Node = NULL;
        if (*Body.At == 0)
            Body.At++;
        else if (*Body.At == 1 || *Body.At == 3)
        {
            unsigned Size = *Body.At == 1 ? 3 : 4;
            if ((unsigned)(Body.End - Body.At) < Size)
                return 0;
            Flags = (Flags & 0xf0) | (Body.At[1] & 15);
            Body.At += Size;
            continue;
        }
        else
        {
            Node = AmlName(Frame, &Body, 1);
            if (!Node || Node->Value.Kind != AmlEmpty)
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
                Node = Load ? AmlName(Frame, &Code, 1) : NULL;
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
            case 0x8a:
            case 0x8b:
            case 0x8c:
            case 0x8d:
            case 0x8f:
                Width = Op == 0x8a ? 32 : Op == 0x8b ? 16 : Op == 0x8c ? 8 : Op == 0x8d ? 1 : 64;
                if (!AmlTerm(Frame, &Code, &Value) || Value.Kind != AmlBuffer || !AmlNumber(Frame, &Code, &A) ||
                    A > UINT32_MAX || Code.End - Code.At < 4 || !AmlValidName(Code.At))
                    goto Fail;
                if (Width != 1)
                    A *= 8;
                if (A + Width > (uint64_t)Value.Size * 8)
                    goto Fail;
                Node = AmlNew(Context, Load ? Frame->Scope : &Frame->Private, (const char *)Code.At);
                Parent = AmlAllocate(Context, sizeof(*Parent));
                if (!Node || !Parent)
                    goto Fail;
                Code.At += 4;
                Parent->Value = Value;
                Node->Value.Kind = AmlField;
                Node->Value.Object = Parent;
                Node->Value.Size = Width;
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
    {
        *Result = AmlInt(0);
        return !Count && AmlFieldAccess(Context, Node, 0, &Result->Number);
    }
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
    Frame.Context = Context;
    Frame.Scope = Context->Root;
    Body.At = Code;
    Body.End = Code + Length;
    return AmlBlock(&Frame, Body, 1);
}

int
AmlEvaluate(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result)
{
    if (!Node || Count > 7 || (Count && !Args) || !Result)
        return 0;
    Context->Budget = 100000;
    Context->Fault = NULL;
    return AmlCall(Context, Node, Args, Count, Result);
}
