/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plain and Huffman coded XPRESS compression as described in [MS-XCA]
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "compression.h"

#define NDEBUG
#include <debug.h>

#define XPRESS_MIN_MATCH 3
#define XPRESS_PLAIN_WINDOW 0x2000
#define XPRESS_HUFFMAN_WINDOW 0xFFFF
#define XPRESS_HUFFMAN_BLOCK 0x10000
#define XPRESS_SYMBOLS 512
#define XPRESS_END_SYMBOL 256
#define XPRESS_TABLE_SIZE (XPRESS_SYMBOLS / 2)
#define XPRESS_MAX_CODE_BITS 15

#define XPRESS_FAST_HASH_BITS 13
#define XPRESS_BEST_HASH_BITS 15
#define XPRESS_CHAIN_SIZE 0x10000
#define XPRESS_CHAIN_DEPTH 96

typedef struct _XPRESS_MATCHER
{
    PUCHAR Input;
    ULONG InputSize;
    ULONG Window;
    ULONG HashBits;
    PULONG Heads;
    PULONG Chain;
} XPRESS_MATCHER, *PXPRESS_MATCHER;

/* Positions are stored plus one, so that zero means none. */
static
VOID
XpressStartMatcher(
    _Out_ PXPRESS_MATCHER Matcher,
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _In_ ULONG Window,
    _In_ BOOLEAN Best,
    _Out_ PULONG Tables)
{
    Matcher->Input = Input;
    Matcher->InputSize = InputSize;
    Matcher->Window = Window;
    Matcher->HashBits = Best ? XPRESS_BEST_HASH_BITS : XPRESS_FAST_HASH_BITS;
    Matcher->Heads = Tables;
    Matcher->Chain = Best ? Tables + (1UL << XPRESS_BEST_HASH_BITS) : NULL;
    RtlZeroMemory(Tables, (SIZE_T)sizeof(ULONG) << Matcher->HashBits);
}

static
ULONG
XpressAddPosition(
    _Inout_ PXPRESS_MATCHER Matcher,
    _In_ ULONG Position)
{
    PUCHAR Bytes = Matcher->Input + Position;
    ULONG Hash, Previous;

    if (Matcher->InputSize - Position < XPRESS_MIN_MATCH)
        return 0;

    Hash = ((Bytes[0] | (Bytes[1] << 8) | ((ULONG)Bytes[2] << 16)) * 0x9E3779B1UL) >> (32 - Matcher->HashBits);
    Previous = Matcher->Heads[Hash];
    Matcher->Heads[Hash] = Position + 1;
    if (Matcher->Chain != NULL)
        Matcher->Chain[Position % XPRESS_CHAIN_SIZE] = Previous;

    return Previous;
}

static
ULONG
XpressFindMatch(
    _Inout_ PXPRESS_MATCHER Matcher,
    _In_ ULONG Position,
    _In_ ULONG Limit,
    _Out_ PULONG Distance)
{
    ULONG Candidate = XpressAddPosition(Matcher, Position);
    ULONG Best = 0, Depth, Length, Next;
    PUCHAR Input = Matcher->Input;

    *Distance = 0;
    for (Depth = 0; Candidate != 0 && Depth < XPRESS_CHAIN_DEPTH; Depth++)
    {
        ASSERT(Candidate <= Position);
        if (Position - (Candidate - 1) > Matcher->Window)
            break;

        for (Length = 0;
             Length < Limit && Input[Candidate - 1 + Length] == Input[Position + Length];
             Length++)
        {
            ;
        }

        if (Length > Best)
        {
            Best = Length;
            *Distance = Position - (Candidate - 1);
        }

        if (Matcher->Chain == NULL || Best == Limit)
            break;

        Next = Matcher->Chain[(Candidate - 1) % XPRESS_CHAIN_SIZE];
        if (Next >= Candidate)
            break;
        Candidate = Next;
    }

    return (Best >= XPRESS_MIN_MATCH) ? Best : 0;
}

static
VOID
XpressSkipMatched(
    _Inout_ PXPRESS_MATCHER Matcher,
    _In_ ULONG Position,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 1; Index < Length; Index++)
        XpressAddPosition(Matcher, Position + Index);
}

ULONG
RtlpXpressWorkSpaceSize(
    _In_ BOOLEAN Best)
{
    return Best ? 0x60007 : 0xEF27;
}

NTSTATUS
RtlpXpressCompress(
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG FinalSize,
    _In_ BOOLEAN Best,
    _Out_ PVOID WorkSpace)
{
    PUCHAR Out = Output, End = Output + OutputSize, Nibble = NULL, FlagsAt;
    ULONG Position = 0, Flags = 0, FlagCount = 0, Length, Distance, Rest;
    XPRESS_MATCHER Matcher;

    C_ASSERT((sizeof(ULONG) << XPRESS_FAST_HASH_BITS) + 7 <= 0xEF27);
    C_ASSERT((sizeof(ULONG) << XPRESS_BEST_HASH_BITS) + XPRESS_CHAIN_SIZE * sizeof(ULONG) + 7 <= 0x60007);

    if (InputSize < 8 || OutputSize < 64)
        return STATUS_BUFFER_TOO_SMALL;

    XpressStartMatcher(&Matcher, Input, InputSize, XPRESS_PLAIN_WINDOW, Best,
                       (PULONG)ALIGN_UP_POINTER_BY(WorkSpace, 8));
    FlagsAt = Out;
    Out += sizeof(ULONG);

    while (Position < InputSize)
    {
        /* The longest item has a token, a nibble, a byte, a word and a dword, and new flags may follow it. */
        if ((SIZE_T)(End - Out) < 14 && (SIZE_T)(End - Out) < InputSize - Position + 5)
            return STATUS_BUFFER_TOO_SMALL;

        Length = XpressFindMatch(&Matcher, Position, InputSize - Position, &Distance);
        if (Length == 0)
        {
            if (Out == End)
                return STATUS_BUFFER_TOO_SMALL;
            *Out++ = Input[Position++];
            Flags <<= 1;
        }
        else
        {
            if (End - Out < 14)
                return STATUS_BUFFER_TOO_SMALL;

            XpressSkipMatched(&Matcher, Position, Length);
            Position += Length;
            Rest = Length - XPRESS_MIN_MATCH;
            Flags = (Flags << 1) | 1;

            *(UNALIGNED USHORT *)Out = (USHORT)(((Distance - 1) << 3) | min(Rest, 7));
            Out += sizeof(USHORT);
            if (Rest >= 7)
            {
                if (Nibble == NULL)
                {
                    Nibble = Out;
                    *Out++ = (UCHAR)min(Rest - 7, 15);
                }
                else
                {
                    *Nibble |= (UCHAR)(min(Rest - 7, 15) << 4);
                    Nibble = NULL;
                }

                if (Rest - 7 >= 15)
                {
                    *Out++ = (UCHAR)min(Rest - 22, 255);
                    if (Rest - 22 >= 255)
                    {
                        *(UNALIGNED USHORT *)Out = (USHORT)((Rest <= MAXUSHORT) ? Rest : 0);
                        Out += sizeof(USHORT);
                        if (Rest > MAXUSHORT)
                        {
                            *(UNALIGNED ULONG *)Out = Rest;
                            Out += sizeof(ULONG);
                        }
                    }
                }
            }
        }

        if (++FlagCount == 32)
        {
            *(UNALIGNED ULONG *)FlagsAt = Flags;
            if (End - Out < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            FlagsAt = Out;
            Out += sizeof(ULONG);
            Flags = 0;
            FlagCount = 0;
        }
    }

    ASSERT(FlagCount < 32);
    Flags = (ULONG)(((ULONGLONG)Flags << (32 - FlagCount)) | ((1ULL << (32 - FlagCount)) - 1));
    *(UNALIGNED ULONG *)FlagsAt = Flags;

    ASSERT(Out <= End);
    if (Out == End)
        return STATUS_BUFFER_TOO_SMALL;

    *FinalSize = (ULONG)(Out - Output);
    return STATUS_SUCCESS;
}

NTSTATUS
RtlpXpressDecompress(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_ PULONG FinalSize)
{
    PUCHAR In = Input, InEnd = Input + InputSize, Nibble = NULL;
    PUCHAR Out = Output, OutEnd = Output + OutputSize;
    ULONG Flags = 0, FlagCount = 0, Length, Distance;
    USHORT Token;

    if (InputSize <= sizeof(ULONG))
        return STATUS_BAD_COMPRESSION_BUFFER;

    for (;;)
    {
        if (FlagCount == 0)
        {
            if (InEnd - In < sizeof(ULONG))
                return STATUS_BAD_COMPRESSION_BUFFER;
            Flags = *(UNALIGNED ULONG *)In;
            In += sizeof(ULONG);
            FlagCount = 32;
        }

        FlagCount--;
        if (!(Flags & (1UL << FlagCount)))
        {
            if (In == InEnd || Out == OutEnd)
                return STATUS_BAD_COMPRESSION_BUFFER;
            *Out++ = *In++;
            continue;
        }

        if (In == InEnd)
            break;
        if (InEnd - In < sizeof(USHORT))
        {
            if (Out == OutEnd)
                break;
            return STATUS_BAD_COMPRESSION_BUFFER;
        }

        Token = *(UNALIGNED USHORT *)In;
        In += sizeof(USHORT);
        Distance = (Token >> 3) + 1;
        Length = Token & 7;
        if (Length == 7)
        {
            if (Nibble == NULL)
            {
                if (In == InEnd)
                    return STATUS_BAD_COMPRESSION_BUFFER;
                Nibble = In++;
                Length = *Nibble & 15;
            }
            else
            {
                Length = *Nibble >> 4;
                Nibble = NULL;
            }

            if (Length == 15)
            {
                if (In == InEnd)
                    return STATUS_BAD_COMPRESSION_BUFFER;
                Length = *In++;
                if (Length == 255)
                {
                    if (InEnd - In < sizeof(USHORT))
                        return STATUS_BAD_COMPRESSION_BUFFER;
                    Length = *(UNALIGNED USHORT *)In;
                    In += sizeof(USHORT);
                    if (Length == 0)
                    {
                        if (InEnd - In < sizeof(ULONG))
                            return STATUS_BAD_COMPRESSION_BUFFER;
                        Length = *(UNALIGNED ULONG *)In;
                        In += sizeof(ULONG);
                    }
                    if (Length < 15 + 7)
                        return STATUS_BAD_COMPRESSION_BUFFER;
                    Length -= 15 + 7;
                }
                Length += 15;
            }
            Length += 7;
        }

        if (Distance > (ULONG)(Out - Output) || Length > MAXULONG - XPRESS_MIN_MATCH)
            return STATUS_BAD_COMPRESSION_BUFFER;

        Length += XPRESS_MIN_MATCH;
        if (Length > (ULONG)(OutEnd - Out))
            return STATUS_BAD_COMPRESSION_BUFFER;
        while (Length-- != 0)
        {
            *Out = *(Out - Distance);
            Out++;
        }
    }

    ASSERT(Out <= OutEnd);
    *FinalSize = (ULONG)(Out - Output);
    return STATUS_SUCCESS;
}

typedef struct _XPRESS_HUFFMAN_STATE
{
    ULONG Counts[XPRESS_SYMBOLS];
    USHORT Order[XPRESS_SYMBOLS];
    ULONG Weights[2 * XPRESS_SYMBOLS];
    USHORT Parents[2 * XPRESS_SYMBOLS];
    USHORT Codes[XPRESS_SYMBOLS];
    UCHAR Lengths[XPRESS_SYMBOLS];
    UCHAR MatchFlags[XPRESS_HUFFMAN_BLOCK / 8];
    /* A match of three bytes takes four, so the items of a block need 4 / 3 of its size. */
    UCHAR Items[XPRESS_HUFFMAN_BLOCK / 3 * 4 + 16];
} XPRESS_HUFFMAN_STATE, *PXPRESS_HUFFMAN_STATE;

typedef struct _XPRESS_BIT_WRITER
{
    PUCHAR Next;
    PUCHAR End;
    PUCHAR First;
    PUCHAR Second;
    ULONG Bits;
    ULONG Free;
} XPRESS_BIT_WRITER, *PXPRESS_BIT_WRITER;

static
VOID
XpressSortSymbols(
    _Inout_ PXPRESS_HUFFMAN_STATE State,
    _In_ ULONG Count)
{
    ULONG Gap, Index, Slot;
    USHORT Symbol;

    for (Gap = Count / 2; Gap != 0; Gap /= 2)
    {
        for (Index = Gap; Index < Count; Index++)
        {
            Symbol = State->Order[Index];
            for (Slot = Index;
                 Slot >= Gap && State->Counts[State->Order[Slot - Gap]] > State->Counts[Symbol];
                 Slot -= Gap)
            {
                State->Order[Slot] = State->Order[Slot - Gap];
            }
            State->Order[Slot] = Symbol;
        }
    }
}

static
VOID
XpressAssignCodes(
    _In_reads_(XPRESS_SYMBOLS) const UCHAR *Lengths,
    _Out_writes_(XPRESS_SYMBOLS) PUSHORT Codes)
{
    ULONG Bits, Symbol, Code = 0;

    for (Bits = 1; Bits <= XPRESS_MAX_CODE_BITS; Bits++)
    {
        Code <<= 1;
        for (Symbol = 0; Symbol < XPRESS_SYMBOLS; Symbol++)
        {
            if (Lengths[Symbol] == Bits)
                Codes[Symbol] = (USHORT)Code++;
        }
    }

    ASSERT(Code <= (1UL << XPRESS_MAX_CODE_BITS));
}

static
VOID
XpressBuildCodes(
    _Inout_ PXPRESS_HUFFMAN_STATE State)
{
    ULONG Count, Leaf, Inner, Node, Pick, Symbol, Deepest;

    for (;;)
    {
        Count = 0;
        for (Symbol = 0; Symbol < XPRESS_SYMBOLS; Symbol++)
        {
            State->Lengths[Symbol] = 0;
            if (State->Counts[Symbol] != 0)
                State->Order[Count++] = (USHORT)Symbol;
        }

        ASSERT(Count != 0);
        if (Count == 1)
        {
            State->Lengths[State->Order[0]] = 1;
            break;
        }

        XpressSortSymbols(State, Count);
        for (Leaf = 0; Leaf < Count; Leaf++)
            State->Weights[Leaf] = State->Counts[State->Order[Leaf]];

        Leaf = 0;
        Inner = Count;
        for (Node = Count; Node < 2 * Count - 1; Node++)
        {
            State->Weights[Node] = 0;
            for (Pick = 0; Pick < 2; Pick++)
            {
                ULONG Child;

                if (Leaf < Count && (Inner == Node || State->Weights[Leaf] <= State->Weights[Inner]))
                    Child = Leaf++;
                else
                    Child = Inner++;

                ASSERT(Child < Node);
                State->Weights[Node] += State->Weights[Child];
                State->Parents[Child] = (USHORT)Node;
            }
        }

        /* From here on the weight of a node is its depth. */
        Deepest = 0;
        State->Weights[2 * Count - 2] = 0;
        for (Node = 2 * Count - 2; Node-- != 0;)
        {
            State->Weights[Node] = State->Weights[State->Parents[Node]] + 1;
            Deepest = max(Deepest, State->Weights[Node]);
        }

        if (Deepest <= XPRESS_MAX_CODE_BITS)
        {
            for (Leaf = 0; Leaf < Count; Leaf++)
                State->Lengths[State->Order[Leaf]] = (UCHAR)State->Weights[Leaf];
            break;
        }

        /* Flatter counts give a flatter tree. */
        for (Symbol = 0; Symbol < XPRESS_SYMBOLS; Symbol++)
        {
            if (State->Counts[Symbol] != 0)
                State->Counts[Symbol] = (State->Counts[Symbol] + 1) / 2 + 1;
        }
    }

    XpressAssignCodes(State->Lengths, State->Codes);
}

static
BOOLEAN
XpressStartBits(
    _Out_ PXPRESS_BIT_WRITER Writer,
    _In_ PUCHAR Next,
    _In_ PUCHAR End)
{
    if (End - Next < 4)
        return FALSE;

    Writer->First = Next;
    Writer->Second = Next + sizeof(USHORT);
    Writer->Next = Next + 2 * sizeof(USHORT);
    Writer->End = End;
    Writer->Bits = 0;
    Writer->Free = 16;
    return TRUE;
}

static
BOOLEAN
XpressWriteBits(
    _Inout_ PXPRESS_BIT_WRITER Writer,
    _In_ ULONG Value,
    _In_ ULONG Count)
{
    ASSERT(Count < 16);
    ASSERT(Value < (1UL << Count));

    if (Writer->Free >= Count)
    {
        Writer->Bits = (Writer->Bits << Count) | Value;
        Writer->Free -= Count;
        return TRUE;
    }

    if (Writer->End - Writer->Next < sizeof(USHORT))
        return FALSE;

    Count -= Writer->Free;
    *(UNALIGNED USHORT *)Writer->First = (USHORT)((Writer->Bits << Writer->Free) | (Value >> Count));
    Writer->First = Writer->Second;
    Writer->Second = Writer->Next;
    Writer->Next += sizeof(USHORT);
    Writer->Bits = Value & ((1UL << Count) - 1);
    Writer->Free = 16 - Count;
    return TRUE;
}

static
VOID
XpressFinishBits(
    _Inout_ PXPRESS_BIT_WRITER Writer)
{
    *(UNALIGNED USHORT *)Writer->First = (USHORT)(Writer->Bits << Writer->Free);
    *(UNALIGNED USHORT *)Writer->Second = 0;
}

ULONG
RtlpXpressHuffmanWorkSpaceSize(
    _In_ BOOLEAN Best)
{
    return Best ? 0x159B3F : 0x28A5F;
}

static
ULONG
XpressHighBit(
    _In_ ULONG Value)
{
    ULONG Bit = 0;

    ASSERT(Value != 0);
    while (Value >>= 1)
        Bit++;

    return Bit;
}

/* Collects the literals and matches of one block and returns how many there are. */
static
ULONG
XpressCollectItems(
    _Inout_ PXPRESS_HUFFMAN_STATE State,
    _Inout_ PXPRESS_MATCHER Matcher,
    _In_ ULONG Position,
    _In_ ULONG BlockEnd)
{
    PUCHAR Item = State->Items;
    ULONG Count = 0, Length, Distance;

    RtlZeroMemory(State->Counts, sizeof(State->Counts));
    RtlZeroMemory(State->MatchFlags, sizeof(State->MatchFlags));

    while (Position < BlockEnd)
    {
        Length = XpressFindMatch(Matcher, Position, BlockEnd - Position, &Distance);
        if (Length == 0)
        {
            State->Counts[Matcher->Input[Position]]++;
            *Item++ = Matcher->Input[Position++];
        }
        else
        {
            XpressSkipMatched(Matcher, Position, Length);
            Position += Length;
            Length -= XPRESS_MIN_MATCH;
            State->Counts[256 + min(Length, 15) + 16 * XpressHighBit(Distance)]++;
            State->MatchFlags[Count / 8] |= (UCHAR)(1 << (Count % 8));
            *(UNALIGNED USHORT *)Item = (USHORT)Length;
            *(UNALIGNED USHORT *)(Item + sizeof(USHORT)) = (USHORT)Distance;
            Item += 2 * sizeof(USHORT);
        }

        ASSERT(Item <= State->Items + sizeof(State->Items));
        Count++;
    }

    return Count;
}

static
BOOLEAN
XpressWriteItems(
    _In_ PXPRESS_HUFFMAN_STATE State,
    _Inout_ PXPRESS_BIT_WRITER Writer,
    _In_ ULONG Count)
{
    ULONG Index, Length, Distance, High, Symbol;
    PUCHAR Item = State->Items;

    for (Index = 0; Index < Count; Index++)
    {
        if (!(State->MatchFlags[Index / 8] & (1 << (Index % 8))))
        {
            if (!XpressWriteBits(Writer, State->Codes[*Item], State->Lengths[*Item]))
                return FALSE;
            Item++;
            continue;
        }

        Length = *(UNALIGNED USHORT *)Item;
        Distance = *(UNALIGNED USHORT *)(Item + sizeof(USHORT));
        Item += 2 * sizeof(USHORT);
        High = XpressHighBit(Distance);
        Symbol = 256 + min(Length, 15) + 16 * High;
        ASSERT(State->Lengths[Symbol] != 0);
        if (!XpressWriteBits(Writer, State->Codes[Symbol], State->Lengths[Symbol]))
            return FALSE;

        if (Length >= 15)
        {
            if (Writer->End - Writer->Next < 3)
                return FALSE;
            *Writer->Next++ = (UCHAR)min(Length - 15, 255);
            if (Length - 15 >= 255)
            {
                *(UNALIGNED USHORT *)Writer->Next = (USHORT)Length;
                Writer->Next += sizeof(USHORT);
            }
        }

        if (!XpressWriteBits(Writer, Distance - (1UL << High), High))
            return FALSE;
    }

    return TRUE;
}

NTSTATUS
RtlpXpressHuffmanCompress(
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG FinalSize,
    _In_ BOOLEAN Best,
    _Out_ PVOID WorkSpace)
{
    PXPRESS_HUFFMAN_STATE State = (PXPRESS_HUFFMAN_STATE)ALIGN_UP_POINTER_BY(WorkSpace, 8);
    PUCHAR Out = Output, End = Output + OutputSize;
    ULONG Position = 0, BlockEnd, Count, Symbol;
    XPRESS_BIT_WRITER Writer;
    XPRESS_MATCHER Matcher;

    C_ASSERT(sizeof(XPRESS_HUFFMAN_STATE) + (sizeof(ULONG) << XPRESS_FAST_HASH_BITS) + 7 <= 0x28A5F);
    C_ASSERT(sizeof(XPRESS_HUFFMAN_STATE) + (sizeof(ULONG) << XPRESS_BEST_HASH_BITS) +
             XPRESS_CHAIN_SIZE * sizeof(ULONG) + 7 <= 0x159B3F);

    if (OutputSize < 300)
        return STATUS_BUFFER_TOO_SMALL;

    XpressStartMatcher(&Matcher, Input, InputSize, XPRESS_HUFFMAN_WINDOW, Best, (PULONG)(State + 1));

    do
    {
        BlockEnd = Position + min(InputSize - Position, XPRESS_HUFFMAN_BLOCK);
        Count = XpressCollectItems(State, &Matcher, Position, BlockEnd);
        Position = BlockEnd;
        if (Position == InputSize)
            State->Counts[XPRESS_END_SYMBOL]++;

        XpressBuildCodes(State);
        if (End - Out < XPRESS_TABLE_SIZE)
            return STATUS_BUFFER_TOO_SMALL;
        for (Symbol = 0; Symbol < XPRESS_SYMBOLS; Symbol += 2)
            *Out++ = State->Lengths[Symbol] | (UCHAR)(State->Lengths[Symbol + 1] << 4);

        if (!XpressStartBits(&Writer, Out, End) ||
            !XpressWriteItems(State, &Writer, Count))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        if (Position == InputSize &&
            !XpressWriteBits(&Writer, State->Codes[XPRESS_END_SYMBOL], State->Lengths[XPRESS_END_SYMBOL]))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }

        XpressFinishBits(&Writer);
        Out = Writer.Next;
        ASSERT(Out <= End);
    } while (Position < InputSize);

    if (Out == End)
        return STATUS_BUFFER_TOO_SMALL;

    *FinalSize = (ULONG)(Out - Output);
    return STATUS_SUCCESS;
}

typedef struct _XPRESS_DECODER
{
    ULONG FirstCode[XPRESS_MAX_CODE_BITS + 2];
    USHORT FirstIndex[XPRESS_MAX_CODE_BITS + 2];
    USHORT Symbols[XPRESS_SYMBOLS];
} XPRESS_DECODER, *PXPRESS_DECODER;

C_ASSERT(sizeof(XPRESS_DECODER) <= RTLP_XPRESS_HUFFMAN_DECODER_SIZE);

static
BOOLEAN
XpressReadCodes(
    _Out_ PXPRESS_DECODER Decoder,
    _In_reads_bytes_(XPRESS_TABLE_SIZE) const UCHAR *Table)
{
    ULONG Bits, Symbol, Length, Index = 0, Code = 0;

    for (Bits = 1; Bits <= XPRESS_MAX_CODE_BITS; Bits++)
    {
        Code <<= 1;
        Decoder->FirstCode[Bits] = Code;
        Decoder->FirstIndex[Bits] = (USHORT)Index;
        for (Symbol = 0; Symbol < XPRESS_SYMBOLS; Symbol++)
        {
            Length = (Symbol & 1) ? Table[Symbol / 2] >> 4 : Table[Symbol / 2] & 15;
            if (Length == Bits)
            {
                Decoder->Symbols[Index++] = (USHORT)Symbol;
                Code++;
            }
        }
        if (Code > (1UL << Bits))
            return FALSE;
    }

    Decoder->FirstIndex[XPRESS_MAX_CODE_BITS + 1] = (USHORT)Index;
    return Code == (1UL << XPRESS_MAX_CODE_BITS) || Index == 1;
}

static
ULONG
XpressReadSymbol(
    _In_ const XPRESS_DECODER *Decoder,
    _In_ ULONG NextBits,
    _Out_ PULONG Length)
{
    ULONG Bits, Offset;

    for (Bits = 1; Bits <= XPRESS_MAX_CODE_BITS; Bits++)
    {
        Offset = (NextBits >> (32 - Bits)) - Decoder->FirstCode[Bits];
        if (Offset < (ULONG)(Decoder->FirstIndex[Bits + 1] - Decoder->FirstIndex[Bits]))
        {
            *Length = Bits;
            return Decoder->Symbols[Decoder->FirstIndex[Bits] + Offset];
        }
    }

    *Length = 0;
    return XPRESS_SYMBOLS;
}

NTSTATUS
RtlpXpressHuffmanDecompress(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_ PULONG FinalSize,
    _Out_ PVOID WorkSpace)
{
    PXPRESS_DECODER Decoder = (PXPRESS_DECODER)ALIGN_UP_POINTER_BY(WorkSpace, 8);
    PUCHAR In = Input, InEnd = Input + InputSize;
    PUCHAR Out = Output, OutEnd = Output + OutputSize, BlockEnd;
    ULONG NextBits, Symbol, Count, Length, Distance, High;
    LONG ExtraBits;

#define XPRESS_CONSUME(Used)                                                    \
    do                                                                          \
    {                                                                           \
        NextBits <<= (Used);                                                    \
        ExtraBits -= (Used);                                                    \
        if (ExtraBits < 0)                                                      \
        {                                                                       \
            if (InEnd - In < sizeof(USHORT))                                    \
                return STATUS_BAD_COMPRESSION_BUFFER;                           \
            NextBits |= (ULONG)*(UNALIGNED USHORT *)In << -ExtraBits;           \
            In += sizeof(USHORT);                                               \
            ExtraBits += 16;                                                    \
        }                                                                       \
    } while (0)

    while (InEnd - In >= XPRESS_TABLE_SIZE + 2 * sizeof(USHORT))
    {
        if (!XpressReadCodes(Decoder, In))
            return STATUS_BAD_COMPRESSION_BUFFER;

        In += XPRESS_TABLE_SIZE;
        NextBits = ((ULONG)*(UNALIGNED USHORT *)In << 16) | *(UNALIGNED USHORT *)(In + sizeof(USHORT));
        In += 2 * sizeof(USHORT);
        ExtraBits = 16;
        BlockEnd = Out + min((ULONG)(OutEnd - Out), XPRESS_HUFFMAN_BLOCK);

        while (Out < BlockEnd)
        {
            Symbol = XpressReadSymbol(Decoder, NextBits, &Count);
            if (Symbol == XPRESS_SYMBOLS)
                return STATUS_BAD_COMPRESSION_BUFFER;

            XPRESS_CONSUME((LONG)Count);
            if (Symbol < 256)
            {
                *Out++ = (UCHAR)Symbol;
                continue;
            }

            Length = Symbol & 15;
            High = (Symbol - 256) >> 4;
            if (Length == 15)
            {
                if (In == InEnd)
                    return STATUS_BAD_COMPRESSION_BUFFER;
                Length = *In++;
                if (Length == 255)
                {
                    if (InEnd - In < sizeof(USHORT))
                        return STATUS_BAD_COMPRESSION_BUFFER;
                    Length = *(UNALIGNED USHORT *)In;
                    In += sizeof(USHORT);
                    if (Length == 0)
                    {
                        if (InEnd - In < sizeof(ULONG))
                            return STATUS_BAD_COMPRESSION_BUFFER;
                        Length = *(UNALIGNED ULONG *)In;
                        In += sizeof(ULONG);
                    }
                    if (Length < 15)
                        return STATUS_BAD_COMPRESSION_BUFFER;
                    Length -= 15;
                }
                Length += 15;
            }

            Distance = (1UL << High) + ((High != 0) ? NextBits >> (32 - High) : 0);
            XPRESS_CONSUME((LONG)High);
            if (Distance > (ULONG)(Out - Output))
                return STATUS_BAD_COMPRESSION_BUFFER;

            if (Length >= (ULONG)(OutEnd - Out) || Length + XPRESS_MIN_MATCH > (ULONG)(OutEnd - Out))
                return STATUS_BAD_COMPRESSION_BUFFER;

            Length += XPRESS_MIN_MATCH;
            while (Length-- != 0)
            {
                *Out = *(Out - Distance);
                Out++;
            }
        }
    }

#undef XPRESS_CONSUME

    if (Out != OutEnd)
        return STATUS_BAD_COMPRESSION_BUFFER;

    *FinalSize = OutputSize;
    return STATUS_SUCCESS;
}
