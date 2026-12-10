/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Model allocation failures for production DMA vector callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef int NTSTATUS, BOOLEAN, MEMORY_CACHING_TYPE;
typedef struct { int64_t QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;
typedef struct { ULONGLONG CpuBase, DeviceBase, Length; } HAL_ACPI_DMA_WINDOW;
typedef struct {
    ULONG Signature, DmaWindowCount;
    HAL_ACPI_DMA_WINDOW DmaWindows[2];
    ULONGLONG Limit;
} ADAPTER_OBJECT, *PADAPTER_OBJECT;
typedef ADAPTER_OBJECT *PDMA_ADAPTER;
typedef struct _DMA_COMMON_BUFFER_VECTOR *PDMA_COMMON_BUFFER_VECTOR;
typedef NTSTATUS (*ALLOCATE_VECTOR)(PDMA_ADAPTER, PHYSICAL_ADDRESS,
    PHYSICAL_ADDRESS, MEMORY_CACHING_TYPE, ULONG, ULONG, ULONG, ULONGLONG,
    PDMA_COMMON_BUFFER_VECTOR *);
typedef void (*GET_VECTOR)(PDMA_ADAPTER, PDMA_COMMON_BUFFER_VECTOR, ULONG,
    PVOID *, PPHYSICAL_ADDRESS);
typedef void (*FREE_ELEMENT)(PDMA_ADAPTER, PDMA_COMMON_BUFFER_VECTOR, ULONG);
typedef void (*FREE_VECTOR)(PDMA_ADAPTER, PDMA_COMMON_BUFFER_VECTOR);

#define _In_
#define _In_opt_
#define _Out_
#define NTAPI
#define ASSERT assert
#define FIELD_OFFSET(type, field) offsetof(type, field)
#define ANYSIZE_ARRAY 1
#define MAXULONG UINT32_MAX
#define MAXULONG_PTR SIZE_MAX
#define MAXULONGLONG UINT64_MAX
#define NonPagedPool 0
#define TAG_DMA_CMN 0
#define MmCached 1
#define MmNonCached 0
#define MM_ANY_NODE_OK UINT32_MAX
#define DISPATCH_LEVEL 2
#define HAL_ARM64_DMA_ADAPTER_SIGNATURE 123
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES (-1)
#define STATUS_INVALID_PARAMETER (-2)
#define STATUS_NOT_SUPPORTED (-3)
#define NT_SUCCESS(value) ((value) >= 0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(value) ((void)(value))
#define RtlZeroMemory(pointer, bytes) memset(pointer, 0, bytes)
#define KeMemoryBarrier() ((void)0)
#define KeYieldProcessor() ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

static unsigned allocated, released, calls, fail_at;
static unsigned mm_calls;
static PHYSICAL_ADDRESS mm_low, mm_high;
static int fail_metadata;
static int KeGetCurrentIrql(void) { return 0; }
static void KeStallExecutionProcessor(unsigned delay) { (void)delay; }
static void Stub(void) {}
static long InterlockedCompareExchange(long *p, long value, long expected)
{ long old = *p; if (old == expected) *p = value; return old; }
static long InterlockedExchange(long *p, long value)
{ long old = *p; *p = value; return old; }
static void *ExAllocatePoolWithTag(int pool, size_t size, int tag)
{
    (void)pool; (void)tag;
    return fail_metadata || size > 1048576 ? NULL : malloc(size);
}
static void ExFreePoolWithTag(void *p, int tag) { (void)tag; free(p); }
static NTSTATUS RtlSIZETMult(size_t a, size_t b, size_t *out)
{
    if (b && a > SIZE_MAX / b) return -4;
    *out = a * b;
    return 0;
}
static NTSTATUS RtlSIZETAdd(size_t a, size_t b, size_t *out)
{
    if (a > SIZE_MAX - b) return -4;
    *out = a + b;
    return 0;
}
static PVOID HalpArm64AllocateCommonBufferBounded(PADAPTER_OBJECT adapter,
    ULONG length, PPHYSICAL_ADDRESS logical, BOOLEAN cached,
    ULONGLONG minimum, ULONGLONG maximum)
{
    (void)adapter; (void)cached;
    ++calls;
    if (calls == fail_at)
        return NULL;
    logical->QuadPart = minimum + calls * 4096;
    assert(logical->QuadPart + length - 1 <= maximum);
    ++allocated;
    return calloc(1, length);
}
static void HalFreeCommonBuffer(PADAPTER_OBJECT adapter, ULONG length,
    PHYSICAL_ADDRESS logical, PVOID address, BOOLEAN cached)
{
    (void)adapter; (void)length; (void)logical; (void)cached;
    assert(address);
    ++released;
    free(address);
}
static ULONGLONG HalpArm64GetDmaAddressLimit(PADAPTER_OBJECT adapter)
{ return adapter ? adapter->Limit : 0; }
static PVOID MmAllocateContiguousMemorySpecifyCache(ULONG length,
    PHYSICAL_ADDRESS low, PHYSICAL_ADDRESS high, PHYSICAL_ADDRESS boundary, int cache)
{
    (void)boundary; (void)cache;
    ++mm_calls;
    mm_low.QuadPart = ((ULONGLONG)low.QuadPart + 4095) & ~4095ULL;
    mm_high = high;
    if ((ULONGLONG)mm_low.QuadPart > (ULONGLONG)high.QuadPart ||
        length - 1 > (ULONGLONG)high.QuadPart - (ULONGLONG)mm_low.QuadPart)
        return NULL;
    return (PVOID)(uintptr_t)0x1000;
}
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID address)
{ assert(address == (PVOID)(uintptr_t)0x1000); return mm_low; }
static void MmFreeContiguousMemorySpecifyCache(PVOID address, ULONG length, int cache)
{ (void)address; (void)length; (void)cache; }
static BOOLEAN HalpArm64TranslateDmaAddress(PADAPTER_OBJECT adapter,
    PHYSICAL_ADDRESS cpu, ULONG length, PPHYSICAL_ADDRESS device)
{
    (void)length;
    *device = cpu;
    if (adapter && adapter->DmaWindowCount)
        device->QuadPart += adapter->DmaWindows[0].DeviceBase - adapter->DmaWindows[0].CpuBase;
    return 1;
}

#define PRODUCTION_UNDER_TEST 1

int main(void)
{
    HalpArm64InitializeDmaOperations();
    if (!HalpArm64DmaOperations.AllocateCommonBufferVector ||
        !HalpArm64DmaOperations.GetCommonBufferFromVectorByIndex ||
        !HalpArm64DmaOperations.FreeCommonBufferFromVector ||
        !HalpArm64DmaOperations.FreeCommonBufferVector)
    {
        fputs("DMA vector callbacks are advertised but NULL\n", stderr);
        return 1;
    }

    ALLOCATE_VECTOR allocate = (ALLOCATE_VECTOR)
        HalpArm64DmaOperations.AllocateCommonBufferVector;
    GET_VECTOR get = (GET_VECTOR)
        HalpArm64DmaOperations.GetCommonBufferFromVectorByIndex;
    FREE_ELEMENT free_element = (FREE_ELEMENT)
        HalpArm64DmaOperations.FreeCommonBufferFromVector;
    FREE_VECTOR destroy = (FREE_VECTOR)
        HalpArm64DmaOperations.FreeCommonBufferVector;
    ADAPTER_OBJECT adapter = {HAL_ARM64_DMA_ADAPTER_SIGNATURE};
    PHYSICAL_ADDRESS low = {0x100000}, high = {0x200000};
    PHYSICAL_ADDRESS cpu, device;
    adapter.DmaWindowCount = 1;
    adapter.DmaWindows[0] = (HAL_ACPI_DMA_WINDOW){0x80000000, 0x10000000, 0x10000};
    assert(HalpArm64AllocateDmaMemory(&adapter, 4096, MmNonCached,
        0x10003001, 0x10004fff, &cpu, &device));
    assert(cpu.QuadPart == 0x80004000 && device.QuadPart == 0x10004000);
    assert(mm_high.QuadPart == 0x80004fff);
    adapter.Limit = 0x10003000;
    mm_calls = 0;
    assert(!HalpArm64AllocateDmaMemory(&adapter, 4096, MmNonCached,
        0x10003000, 0x10004fff, &cpu, &device) && mm_calls == 0);
    adapter.DmaWindowCount = 0;
    adapter.Limit = 0;
    assert(HalpArm64AllocateDmaMemory(&adapter, 4096, MmNonCached,
        0, MAXULONGLONG, &cpu, &device));
    mm_calls = 0;
    assert(!HalpArm64AllocateDmaMemory(&adapter, 4096, MmNonCached,
        0x2000, 0x2ffe, &cpu, &device) && mm_calls == 0);
    PDMA_COMMON_BUFFER_VECTOR vector;
    for (unsigned failure = 0; failure <= 4; ++failure)
    {
        allocated = released = calls = 0;
        fail_at = failure;
        vector = (void *)1;
        NTSTATUS status = allocate(&adapter, low, high, MmNonCached,
                                  0, 0, 4, 1536, &vector);
        if (failure)
        {
            assert(status == STATUS_INSUFFICIENT_RESOURCES && !vector);
            assert(allocated == failure - 1 && released == allocated);
            continue;
        }
        assert(status == STATUS_SUCCESS && vector && allocated == 4);
        for (unsigned index = 0; index != 4; ++index)
        {
            PVOID address;
            PHYSICAL_ADDRESS logical;
            get(&adapter, vector, index, &address, &logical);
            assert(address && logical.QuadPart == low.QuadPart + (index + 1) * 4096);
            memset(address, (int)index, 1536);
        }
        free_element(&adapter, vector, 1);
        assert(released == 1);
        free_element(&adapter, vector, 1);
        assert(released == 1);
        destroy(&adapter, vector);
        assert(released == allocated);
    }
    fail_at = 0;
    allocated = released = calls = 0;
    fail_metadata = 1;
    vector = (void *)1;
    assert(allocate(&adapter, low, high, MmCached, 0, 0, 4, 1536, &vector)
           == STATUS_INSUFFICIENT_RESOURCES && !vector && calls == 0);
    fail_metadata = 0;
    assert(allocate(&adapter, high, low, MmCached, 0, 0, 4, 1536, &vector)
           == STATUS_INVALID_PARAMETER && !vector);
    assert(allocate(&adapter, low, high, MmCached, 0, 0, 0, 1536, &vector)
           == STATUS_INVALID_PARAMETER && !vector);
    assert(allocate(&adapter, low, high, MmCached, 0, 0, 4, MAXULONGLONG, &vector)
           == STATUS_INVALID_PARAMETER && !vector);
    assert(allocate(&adapter, low, high, MmCached, 0, 1, 4, 1536, &vector)
           == STATUS_NOT_SUPPORTED && !vector);
}
