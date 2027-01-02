/*
 * PROJECT:     LiberNT Cabinet API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plain LZ77 and LZ77+Huffman XPRESS codecs, as documented in [MS-XCA]
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "compression.h"

#include <wimlib/compress_common.h>

#define MIN_MATCH           3
#define PLAIN_MAX_OFFSET    8192
#define HUFF_MAX_OFFSET     65535
#define HUFF_CHUNK          65536
#define HUFF_SYMBOLS        512
#define HUFF_TABLE_SIZE     (HUFF_SYMBOLS / 2)
#define HUFF_MAX_CODE       15
#define HUFF_END_OF_DATA    256

#define HASH_BITS           15
#define WINDOW_SIZE         65536
#define NICE_MATCH          128

typedef struct _XPRESS_MATCHER
{
    ULONG Head[1 << HASH_BITS];
    ULONG Previous[WINDOW_SIZE];
    const BYTE *In;
    SIZE_T Size;
    SIZE_T Position;
    ULONG MaxOffset;
    ULONG Depth;
    BOOL Lazy;
} XPRESS_MATCHER;

typedef struct _XPRESS_ITEM
{
    USHORT Value;
    USHORT Offset;
} XPRESS_ITEM;

struct _XPRESS_COMPRESSOR
{
    XPRESS_MATCHER Matcher;

    /* Only allocated for the Huffman variant */
    u32 Frequencies[HUFF_SYMBOLS];
    u32 Codewords[HUFF_SYMBOLS];
    BYTE Lengths[HUFF_SYMBOLS];
    XPRESS_ITEM Items[HUFF_CHUNK];
};

struct _XPRESS_HUFF_DECODER
{
    USHORT Table[1 << HUFF_MAX_CODE];
};

typedef struct _XPRESS_BIT_WRITER
{
    BYTE *Out;
    SIZE_T Size;
    SIZE_T Next;
    SIZE_T Slots[2];
    ULONG Bits;
    ULONG Count;
    BOOL Overflow;
} XPRESS_BIT_WRITER;

static inline ULONG
ReadLe16(const BYTE *Data)
{
    return Data[0] | (Data[1] << 8);
}

static inline ULONG
ReadLe32(const BYTE *Data)
{
    return ReadLe16(Data) | (ReadLe16(Data + 2) << 16);
}

static inline VOID
WriteLe16(BYTE *Data, ULONG Value)
{
    Data[0] = (BYTE)Value;
    Data[1] = (BYTE)(Value >> 8);
}

static inline VOID
WriteLe32(BYTE *Data, ULONG Value)
{
    WriteLe16(Data, Value);
    WriteLe16(Data + 2, Value >> 16);
}

SIZE_T
XpressCompressorSize(BOOL Huffman)
{
    return Huffman ? sizeof(XPRESS_COMPRESSOR) : FIELD_OFFSET(XPRESS_COMPRESSOR, Frequencies);
}

SIZE_T
XpressHuffDecoderSize(VOID)
{
    return sizeof(XPRESS_HUFF_DECODER);
}

static VOID
MatcherInit(XPRESS_MATCHER *Matcher, const BYTE *In, SIZE_T Size, ULONG MaxOffset, DWORD Level)
{
    memset(Matcher->Head, 0, sizeof(Matcher->Head));
    Matcher->In = In;
    Matcher->Size = Size;
    Matcher->Position = 0;
    Matcher->MaxOffset = MaxOffset;
    Matcher->Depth = Level ? 96 : 12;
    Matcher->Lazy = Level != 0;
}

static inline ULONG
MatcherHash(const BYTE *Data)
{
    return ((Data[0] | (Data[1] << 8) | ((ULONG)Data[2] << 16)) * 0x9E3779B1U) >> (32 - HASH_BITS);
}

static inline VOID
MatcherInsert(XPRESS_MATCHER *Matcher, SIZE_T Position)
{
    ULONG Hash;

    if (Matcher->Size - Position < MIN_MATCH)
        return;
    Hash = MatcherHash(Matcher->In + Position);
    Matcher->Previous[Position % WINDOW_SIZE] = Matcher->Head[Hash];
    Matcher->Head[Hash] = (ULONG)Position + 1;
}

static SIZE_T
MatcherFind(const XPRESS_MATCHER *Matcher, SIZE_T Position, SIZE_T End, ULONG *Offset)
{
    const BYTE *Current = Matcher->In + Position;
    SIZE_T MaxLength = End - Position, Best = MIN_MATCH - 1, Length;
    ULONG Candidate, Depth;

    if (MaxLength < MIN_MATCH)
        return 0;

    Candidate = Matcher->Head[MatcherHash(Current)];
    for (Depth = Matcher->Depth; Candidate && Depth; Depth--)
    {
        const BYTE *Match = Matcher->In + Candidate - 1;

        if (Current - Match > Matcher->MaxOffset)
            break;
        if (Match[Best] == Current[Best])
        {
            for (Length = 0; Length < MaxLength && Match[Length] == Current[Length]; Length++);
            if (Length > Best)
            {
                Best = Length;
                *Offset = (ULONG)(Current - Match);
                if (Length == MaxLength || Length >= NICE_MATCH)
                    break;
            }
        }
        Candidate = Matcher->Previous[(Candidate - 1) % WINDOW_SIZE];
    }
    return Best >= MIN_MATCH ? Best : 0;
}

/* Returns the length of the next match, or 0 for a literal */
static SIZE_T
MatcherNext(XPRESS_MATCHER *Matcher, SIZE_T End, ULONG *Offset)
{
    SIZE_T Length, i;
    ULONG NextOffset;

    Length = MatcherFind(Matcher, Matcher->Position, End, Offset);
    MatcherInsert(Matcher, Matcher->Position);
    if (Length && Matcher->Lazy && Length < NICE_MATCH &&
        MatcherFind(Matcher, Matcher->Position + 1, End, &NextOffset) > Length)
    {
        Length = 0;
    }

    for (i = 1; i < Length; i++)
        MatcherInsert(Matcher, Matcher->Position + i);
    Matcher->Position += Length ? Length : 1;
    return Length;
}

SIZE_T
XpressCompress(XPRESS_COMPRESSOR *Compressor, DWORD Level, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    XPRESS_MATCHER *Matcher = &Compressor->Matcher;
    SIZE_T Next = 4, FlagPosition = 0, NibblePosition = 0, Length;
    ULONG Flags = 0, FlagCount = 0, Offset;

    if (OutSize < 4)
        return 0;

    MatcherInit(Matcher, In, InSize, PLAIN_MAX_OFFSET, Level);
    while (Matcher->Position < InSize)
    {
        BYTE Literal = In[Matcher->Position];

        /* The longest item is a match with every length extension */
        if (OutSize - Next < 2 + 1 + 1 + 2 + 4)
            return 0;

        Length = MatcherNext(Matcher, InSize, &Offset);
        Flags <<= 1;
        if (!Length)
        {
            Out[Next++] = Literal;
        }
        else
        {
            ULONG Adjusted = (ULONG)(Length - MIN_MATCH);

            Flags |= 1;
            WriteLe16(Out + Next, ((Offset - 1) << 3) | min(Adjusted, 7));
            Next += 2;
            if (Adjusted >= 7)
            {
                ULONG Extra = Adjusted - 7, Nibble = min(Extra, 15);

                if (!NibblePosition)
                {
                    NibblePosition = Next;
                    Out[Next++] = (BYTE)Nibble;
                }
                else
                {
                    Out[NibblePosition] |= Nibble << 4;
                    NibblePosition = 0;
                }
                if (Nibble == 15)
                {
                    Extra -= 15;
                    Out[Next++] = (BYTE)min(Extra, 255);
                    if (Extra >= 255)
                    {
                        if (Adjusted <= 0xFFFF)
                        {
                            WriteLe16(Out + Next, Adjusted);
                            Next += 2;
                        }
                        else
                        {
                            WriteLe16(Out + Next, 0);
                            WriteLe32(Out + Next + 2, Adjusted);
                            Next += 6;
                        }
                    }
                }
            }
        }

        if (++FlagCount == 32)
        {
            if (OutSize - Next < 4)
                return 0;
            WriteLe32(Out + FlagPosition, Flags);
            FlagPosition = Next;
            Next += 4;
            Flags = FlagCount = 0;
        }
    }

    WriteLe32(Out + FlagPosition, FlagCount ? (Flags << (32 - FlagCount)) | (0xFFFFFFFF >> FlagCount) : 0xFFFFFFFF);
    return Next;
}

BOOL
XpressDecompress(const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize, SIZE_T *Written)
{
    SIZE_T Next = 0, Done = 0, NibblePosition = 0, Length;
    ULONG Flags = 0, FlagCount = 0, Token, Offset;

    *Written = 0;
    for (;;)
    {
        if (!FlagCount)
        {
            if (InSize - Next < 4)
                return FALSE;
            Flags = ReadLe32(In + Next);
            Next += 4;
            FlagCount = 32;
        }
        FlagCount--;

        if (!((Flags >> FlagCount) & 1))
        {
            if (Next == InSize || Done == OutSize)
                return FALSE;
            Out[Done++] = In[Next++];
            continue;
        }

        /* A match flag without a match marks the end of the data */
        if (InSize - Next < 2)
            break;
        Token = ReadLe16(In + Next);
        Next += 2;
        Offset = (Token >> 3) + 1;
        Length = Token & 7;
        if (Length == 7)
        {
            if (!NibblePosition)
            {
                if (Next == InSize)
                    return FALSE;
                NibblePosition = Next;
                Length = In[Next++] & 15;
            }
            else
            {
                Length = In[NibblePosition] >> 4;
                NibblePosition = 0;
            }
            if (Length == 15)
            {
                if (Next == InSize)
                    return FALSE;
                Length = In[Next++];
                if (Length == 255)
                {
                    if (InSize - Next < 2)
                        return FALSE;
                    Length = ReadLe16(In + Next);
                    Next += 2;
                    if (!Length)
                    {
                        if (InSize - Next < 4)
                            return FALSE;
                        Length = ReadLe32(In + Next);
                        Next += 4;
                    }
                    if (Length < 15 + 7)
                        return FALSE;
                    Length -= 15 + 7;
                }
                Length += 15;
            }
            Length += 7;
        }

        if (OutSize - Done < MIN_MATCH || Length > OutSize - Done - MIN_MATCH || Offset > Done)
            return FALSE;
        for (Length += MIN_MATCH; Length; Length--, Done++)
            Out[Done] = Out[Done - Offset];
    }

    *Written = Done;
    return Done == OutSize;
}

static VOID
WriteBits(XPRESS_BIT_WRITER *Writer, ULONG Bits, ULONG Count)
{
    Writer->Bits = (Writer->Bits << Count) | Bits;
    Writer->Count += Count;
    if (Writer->Count <= 16)
        return;

    if (Writer->Size - Writer->Next < 2)
    {
        Writer->Overflow = TRUE;
        Writer->Count = 0;
        return;
    }
    Writer->Count -= 16;
    WriteLe16(Writer->Out + Writer->Slots[0], Writer->Bits >> Writer->Count);
    Writer->Slots[0] = Writer->Slots[1];
    Writer->Slots[1] = Writer->Next;
    Writer->Next += 2;
}

static VOID
WriteLength(XPRESS_BIT_WRITER *Writer, ULONG Adjusted)
{
    if (Adjusted < 15)
        return;
    if (Writer->Size - Writer->Next < 3)
    {
        Writer->Overflow = TRUE;
        return;
    }
    Writer->Out[Writer->Next++] = (BYTE)min(Adjusted - 15, 255);
    if (Adjusted - 15 >= 255)
    {
        WriteLe16(Writer->Out + Writer->Next, Adjusted);
        Writer->Next += 2;
    }
}

static inline ULONG
OffsetBits(ULONG Offset)
{
    ULONG Bits = 0;

    while (Offset >>= 1)
        Bits++;
    return Bits;
}

static inline ULONG
MatchSymbol(const XPRESS_ITEM *Item)
{
    return 256 + (OffsetBits(Item->Offset) << 4) + min(Item->Value, 15);
}

SIZE_T
XpressHuffCompress(XPRESS_COMPRESSOR *Compressor, DWORD Level, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    XPRESS_MATCHER *Matcher = &Compressor->Matcher;
    XPRESS_BIT_WRITER Writer = { Out, OutSize };
    SIZE_T Length;
    ULONG Offset, i;

    MatcherInit(Matcher, In, InSize, HUFF_MAX_OFFSET, Level);
    while (Matcher->Position < InSize)
    {
        SIZE_T End = Matcher->Position + min(InSize - Matcher->Position, HUFF_CHUNK);
        ULONG Count = 0;

        if (OutSize - Writer.Next < HUFF_TABLE_SIZE + 4)
            return 0;

        memset(Compressor->Frequencies, 0, sizeof(Compressor->Frequencies));
        while (Matcher->Position < End)
        {
            XPRESS_ITEM *Item = &Compressor->Items[Count++];

            Item->Value = In[Matcher->Position];
            Item->Offset = 0;
            Length = MatcherNext(Matcher, End, &Offset);
            if (Length)
            {
                Item->Value = (USHORT)(Length - MIN_MATCH);
                Item->Offset = (USHORT)Offset;
                Compressor->Frequencies[MatchSymbol(Item)]++;
            }
            else
            {
                Compressor->Frequencies[Item->Value]++;
            }
        }
        if (End == InSize)
            Compressor->Frequencies[HUFF_END_OF_DATA]++;

        make_canonical_huffman_code(HUFF_SYMBOLS, HUFF_MAX_CODE, Compressor->Frequencies,
                                    Compressor->Lengths, Compressor->Codewords);
        for (i = 0; i < HUFF_TABLE_SIZE; i++)
            Out[Writer.Next++] = Compressor->Lengths[2 * i] | (Compressor->Lengths[2 * i + 1] << 4);

        Writer.Slots[0] = Writer.Next;
        Writer.Slots[1] = Writer.Next + 2;
        Writer.Next += 4;
        Writer.Bits = Writer.Count = 0;

        for (i = 0; i < Count && !Writer.Overflow; i++)
        {
            const XPRESS_ITEM *Item = &Compressor->Items[i];
            ULONG Symbol = Item->Offset ? MatchSymbol(Item) : Item->Value;

            WriteBits(&Writer, Compressor->Codewords[Symbol], Compressor->Lengths[Symbol]);
            if (Item->Offset)
            {
                ULONG Bits = OffsetBits(Item->Offset);

                WriteLength(&Writer, Item->Value);
                WriteBits(&Writer, Item->Offset - (1 << Bits), Bits);
            }
        }
        if (End == InSize)
            WriteBits(&Writer, Compressor->Codewords[HUFF_END_OF_DATA], Compressor->Lengths[HUFF_END_OF_DATA]);
        if (Writer.Overflow)
            return 0;

        WriteLe16(Out + Writer.Slots[0], Writer.Bits << (16 - Writer.Count));
        WriteLe16(Out + Writer.Slots[1], 0);
    }
    return Writer.Next;
}

static BOOL
BuildHuffTable(XPRESS_HUFF_DECODER *Decoder, const BYTE *Lengths)
{
    ULONG Length, Symbol, Next = 0, Count;

    for (Length = 1; Length <= HUFF_MAX_CODE; Length++)
    {
        for (Symbol = 0; Symbol < HUFF_SYMBOLS; Symbol++)
        {
            if (((Lengths[Symbol / 2] >> (Symbol % 2 * 4)) & 15) != Length)
                continue;
            Count = 1 << (HUFF_MAX_CODE - Length);
            if (Count > RTL_NUMBER_OF(Decoder->Table) - Next)
                return FALSE;
            while (Count--)
                Decoder->Table[Next++] = (USHORT)(Symbol | (Length << 9));
        }
    }
    return Next == RTL_NUMBER_OF(Decoder->Table);
}

BOOL
XpressHuffDecompress(XPRESS_HUFF_DECODER *Decoder, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    SIZE_T Next = 0, Done = 0;

    while (Done < OutSize)
    {
        SIZE_T End = Done + min(OutSize - Done, HUFF_CHUNK);
        ULONG Bits;
        LONG Available = 16;

        if (InSize - Next < HUFF_TABLE_SIZE + 4 || !BuildHuffTable(Decoder, In + Next))
            return FALSE;
        Next += HUFF_TABLE_SIZE;
        Bits = (ReadLe16(In + Next) << 16) | ReadLe16(In + Next + 2);
        Next += 4;

#define CONSUME(Count) \
        do \
        { \
            Bits <<= (Count); \
            Available -= (Count); \
            if (Available < 0) \
            { \
                if (InSize - Next < 2) \
                    return FALSE; \
                Bits |= ReadLe16(In + Next) << -Available; \
                Next += 2; \
                Available += 16; \
            } \
        } while (0)

        while (Done < End)
        {
            ULONG Entry = Decoder->Table[Bits >> (32 - HUFF_MAX_CODE)];
            ULONG Symbol = Entry & (HUFF_SYMBOLS - 1), Offset, OffsetSize;
            SIZE_T Length;

            CONSUME(Entry >> 9);
            if (Symbol < 256)
            {
                Out[Done++] = (BYTE)Symbol;
                continue;
            }

            Length = Symbol & 15;
            OffsetSize = (Symbol >> 4) & 15;
            if (Length == 15)
            {
                if (Next == InSize)
                    return FALSE;
                Length = In[Next++];
                if (Length == 255)
                {
                    if (InSize - Next < 2)
                        return FALSE;
                    Length = ReadLe16(In + Next);
                    Next += 2;
                    if (!Length)
                    {
                        if (InSize - Next < 4)
                            return FALSE;
                        Length = ReadLe32(In + Next);
                        Next += 4;
                    }
                    if (Length < 15)
                        return FALSE;
                    Length -= 15;
                }
                Length += 15;
            }
            Offset = (1 << OffsetSize) + ((Bits >> 1) >> (31 - OffsetSize));
            CONSUME(OffsetSize);

            if (OutSize - Done < MIN_MATCH || Length > OutSize - Done - MIN_MATCH || Offset > Done)
                return FALSE;
            for (Length += MIN_MATCH; Length; Length--, Done++)
                Out[Done] = Out[Done - Offset];
        }
#undef CONSUME
    }
    return TRUE;
}
