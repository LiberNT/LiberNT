#include "ksan.h"

KSAN_POOL KasanPools[2];

KSAN_BYTE
KasanFindInvalid(KSAN_ADDRESS Address, KSAN_SIZE Size, KSAN_ADDRESS *Invalid)
{
    if (!Size)
        return 0;

    KSAN_ADDRESS Last = Address + Size - 1;
    if (Last < Address)
    {
        *Invalid = Address;
        return KSAN_REDZONE;
    }

    for (unsigned Index = 0; Index < 2; ++Index)
    {
        KSAN_POOL *Pool = &KasanPools[Index];
        KSAN_SIZE Bytes = __atomic_load_n(&Pool->Bytes, __ATOMIC_ACQUIRE);
        if (!Bytes || Last < Pool->Base || Address >= Pool->Base + Bytes)
            continue;

        KSAN_SIZE Offset = Address > Pool->Base ? Address - Pool->Base : 0;
        KSAN_SIZE End = Last - Pool->Base < Bytes ? Last - Pool->Base : Bytes - 1;
        while (Offset <= End)
        {
            KSAN_BYTE *Bank = __atomic_load_n(&Pool->Banks[Offset >> KSAN_BANK_SHIFT], __ATOMIC_ACQUIRE);
            if (!Bank)
            {
                Offset = (Offset | (KSAN_BANK_BYTES - 1)) + 1;
                continue;
            }

            KSAN_SIZE Stop = Offset | (KSAN_BANK_BYTES - 1);
            if (Stop > End)
                Stop = End;
            do
            {
                KSAN_BYTE Value = __atomic_load_n(&Bank[(Offset & (KSAN_BANK_BYTES - 1)) >> 3], __ATOMIC_RELAXED);
                KSAN_SIZE GranuleEnd = Offset | 7;
                if (Value && (Value >= 8 || ((GranuleEnd < Stop ? GranuleEnd : Stop) & 7) >= Value))
                {
                    KSAN_SIZE FirstBad = Offset;
                    if (Value < 8 && (Offset & 7) < Value)
                        FirstBad = (Offset & ~(KSAN_SIZE)7) + Value;
                    *Invalid = Pool->Base + FirstBad;
                    return Value;
                }
                Offset = GranuleEnd + 1;
            } while (Offset <= Stop);
        }
    }
    return 0;
}

void
KasanSetShadow(KSAN_ADDRESS Address, KSAN_SIZE Valid, KSAN_SIZE Capacity, KSAN_BYTE Poison)
{
    for (unsigned Index = 0; Index < 2; ++Index)
    {
        KSAN_POOL *Pool = &KasanPools[Index];
        KSAN_SIZE Bytes = __atomic_load_n(&Pool->Bytes, __ATOMIC_ACQUIRE);
        KSAN_SIZE Offset = Address - Pool->Base;
        if (Offset >= Bytes || Capacity > Bytes - Offset)
            continue;

        for (KSAN_SIZE Position = 0; Position < Capacity; Position += 8)
        {
            KSAN_SIZE At = Offset + Position;
            KSAN_BYTE *Bank = __atomic_load_n(&Pool->Banks[At >> KSAN_BANK_SHIFT], __ATOMIC_ACQUIRE);
            KSAN_BYTE Value = Poison;
            if (Position < Valid)
                Value = Valid - Position >= 8 ? 0 : (KSAN_BYTE)(Valid - Position);
            __atomic_store_n(&Bank[(At & (KSAN_BANK_BYTES - 1)) >> 3], Value, __ATOMIC_RELAXED);
        }
        return;
    }
}
