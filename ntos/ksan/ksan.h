#pragma once

typedef __UINTPTR_TYPE__ KSAN_ADDRESS;
typedef __SIZE_TYPE__ KSAN_SIZE;
typedef unsigned char KSAN_BYTE;

#define KSAN_REDZONE 0x86
#define KSAN_FREED 0x87
#define KSAN_SHADOW_SHIFT 3
#define KSAN_BANK_SHIFT 15
#define KSAN_BANK_BYTES (1UL << KSAN_BANK_SHIFT)

typedef struct
{
    KSAN_ADDRESS Base;
    KSAN_SIZE Bytes;
    KSAN_BYTE **Banks;
} KSAN_POOL;

extern KSAN_POOL KasanPools[2];

KSAN_BYTE KasanFindInvalid(KSAN_ADDRESS Address, KSAN_SIZE Size, KSAN_ADDRESS *Invalid);
void KasanSetShadow(KSAN_ADDRESS Address, KSAN_SIZE Valid, KSAN_SIZE Capacity, KSAN_BYTE Poison);
void KsanAddressAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller);
void KsanRaceAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller);
void KcsanStart(void);
