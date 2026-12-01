#include <kmt_test.h>

unsigned __cdecl __ksan_query_pool(const void *Address, SIZE_T Size);

START_TEST(KernelPoolShadow)
{
    static const SIZE_T Sizes[] = {1, 7, 8, 9, 127, 4096, 32769};
    static const POOL_TYPE Pools[] = {NonPagedPoolNx, PagedPool};
    for (ULONG Type = 0; Type < RTL_NUMBER_OF(Pools); ++Type)
    {
        for (ULONG Index = 0; Index < RTL_NUMBER_OF(Sizes); ++Index)
        {
            SIZE_T Bytes = Sizes[Index];
            PUCHAR Block = ExAllocatePoolWithTag(Pools[Type], Bytes, 'tSaK');
            ok(Block != NULL, "Pool allocation failed for %Iu bytes\n", Bytes);
            if (!Block)
                continue;
            ok_eq_uint(__ksan_query_pool(Block, Bytes), 0);
            ok_eq_uint(__ksan_query_pool(Block + Bytes - 1, 1), 0);
            ok(__ksan_query_pool(Block + Bytes, 1) != 0, "Missing redzone after %Iu bytes\n", Bytes);
            ok(__ksan_query_pool(Block + Bytes - 1, 2) != 0, "Missed access crossing %Iu bytes\n", Bytes);
            ExFreePoolWithTag(Block, 'tSaK');
        }
    }
}
