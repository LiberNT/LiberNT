#include <string.h>
#include "ksan.h"

#define KSAN_EXPORT __declspec(dllexport)
#define KSAN_CALLER ((KSAN_ADDRESS)__builtin_return_address(0))

#define KSAN_CALLBACK(Name, Check, Size, Write) \
    KSAN_EXPORT void Name(void *Address) \
    { \
        Check((KSAN_ADDRESS)Address, Size, Write, KSAN_CALLER); \
    }

#define KSAN_WIDTH(Size) \
    KSAN_CALLBACK(__ksan_load##Size, KsanAddressAccess, Size, 0) \
    KSAN_CALLBACK(__ksan_store##Size, KsanAddressAccess, Size, 1) \
    KSAN_CALLBACK(__tsan_read##Size, KsanRaceAccess, Size, 0) \
    KSAN_CALLBACK(__tsan_write##Size, KsanRaceAccess, Size, 1) \
    KSAN_CALLBACK(__tsan_unaligned_read##Size, KsanRaceAccess, Size, 0) \
    KSAN_CALLBACK(__tsan_unaligned_write##Size, KsanRaceAccess, Size, 1) \
    KSAN_CALLBACK(__tsan_volatile_read##Size, KsanMarkedAccess, Size, 0) \
    KSAN_CALLBACK(__tsan_volatile_write##Size, KsanMarkedAccess, Size, 1) \
    KSAN_CALLBACK(__tsan_unaligned_volatile_read##Size, KsanMarkedAccess, Size, 0) \
    KSAN_CALLBACK(__tsan_unaligned_volatile_write##Size, KsanMarkedAccess, Size, 1)

static inline void
KsanMarkedAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
    KsanRaceAccess(Address, Size, Write | 2, Caller);
}

KSAN_WIDTH(1)
KSAN_WIDTH(2)
KSAN_WIDTH(4)
KSAN_WIDTH(8)
KSAN_WIDTH(16)

KSAN_EXPORT void __ksan_loadN(void *Address, KSAN_SIZE Size)
{
    KsanAddressAccess((KSAN_ADDRESS)Address, Size, 0, KSAN_CALLER);
}

KSAN_EXPORT void __ksan_storeN(void *Address, KSAN_SIZE Size)
{
    KsanAddressAccess((KSAN_ADDRESS)Address, Size, 1, KSAN_CALLER);
}

KSAN_EXPORT void __tsan_vptr_read(void *Address)
{
    KsanRaceAccess((KSAN_ADDRESS)Address, sizeof(void *), 0, KSAN_CALLER);
}

KSAN_EXPORT void __tsan_vptr_update(void *Address, void *Value)
{
    (void)Value;
    KsanRaceAccess((KSAN_ADDRESS)Address, sizeof(void *), 1, KSAN_CALLER);
}

KSAN_EXPORT void __asan_handle_no_return(void)
{
}

KSAN_EXPORT void __tsan_init(void)
{
}

static inline void
KsanBulkAccess(const void *Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
    KsanAddressAccess((KSAN_ADDRESS)Address, Size, Write, Caller);
    KsanRaceAccess((KSAN_ADDRESS)Address, Size, Write, Caller);
}

#define KSAN_BULK(Prefix) \
    KSAN_EXPORT void *Prefix##memcpy(void *Target, const void *Source, KSAN_SIZE Size) \
    { \
        KsanBulkAccess(Source, Size, 0, KSAN_CALLER); \
        KsanBulkAccess(Target, Size, 1, KSAN_CALLER); \
        return memcpy(Target, Source, Size); \
    } \
    KSAN_EXPORT void *Prefix##memmove(void *Target, const void *Source, KSAN_SIZE Size) \
    { \
        KsanBulkAccess(Source, Size, 0, KSAN_CALLER); \
        KsanBulkAccess(Target, Size, 1, KSAN_CALLER); \
        return memmove(Target, Source, Size); \
    } \
    KSAN_EXPORT void *Prefix##memset(void *Target, int Value, KSAN_SIZE Size) \
    { \
        KsanBulkAccess(Target, Size, 1, KSAN_CALLER); \
        return memset(Target, Value, Size); \
    }

KSAN_BULK(__ksan_)
KSAN_BULK(__tsan_)
