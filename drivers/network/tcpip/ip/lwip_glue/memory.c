#include <lwip/mem.h>

#ifndef LWIP_TAG
    #define LWIP_TAG 'PIwl'
#endif

#define LWIP_MEM_CLASSES 4
#define LWIP_MEM_POOL_CLASS LWIP_MEM_CLASSES

/* Keeps the block that follows 16-byte aligned, as a pool block is. */
typedef struct _LWIP_MEM_HEADER
{
    ULONG Class;
    ULONG Reserved[3];
} LWIP_MEM_HEADER, *PLWIP_MEM_HEADER;

C_ASSERT(sizeof(LWIP_MEM_HEADER) == 16);

static const SIZE_T LwipMemClassSize[LWIP_MEM_CLASSES] = { 64, 256, 512, 1600 };
static NPAGED_LOOKASIDE_LIST LwipMemLookaside[LWIP_MEM_CLASSES];
static volatile LONG LwipMemReady;

void
LibMemInitialize(void)
{
    ULONG Class;

    ASSERT(!LwipMemReady);
    for (Class = 0; Class < LWIP_MEM_CLASSES; Class++)
    {
        ExInitializeNPagedLookasideList(&LwipMemLookaside[Class],
                                        NULL,
                                        NULL,
                                        0,
                                        sizeof(LWIP_MEM_HEADER) + LwipMemClassSize[Class],
                                        LWIP_TAG,
                                        0);
    }
    InterlockedExchange(&LwipMemReady, 1);
}

void
LibMemShutdown(void)
{
    ULONG Class;

    if (InterlockedExchange(&LwipMemReady, 0) == 0)
        return;
    for (Class = 0; Class < LWIP_MEM_CLASSES; Class++)
        ExDeleteNPagedLookasideList(&LwipMemLookaside[Class]);
}

void *
malloc(mem_size_t size)
{
    PLWIP_MEM_HEADER Header = NULL;
    ULONG Class = LWIP_MEM_POOL_CLASS;

    if (ReadAcquire(&LwipMemReady))
    {
        for (Class = 0; Class < LWIP_MEM_CLASSES; Class++)
        {
            if (size <= LwipMemClassSize[Class])
                break;
        }
    }

    if (Class < LWIP_MEM_CLASSES)
        Header = ExAllocateFromNPagedLookasideList(&LwipMemLookaside[Class]);
    else
        Header = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Header) + size, LWIP_TAG);
    if (!Header)
        return NULL;

    Header->Class = Class;
    return Header + 1;
}

void *
calloc(mem_size_t count, mem_size_t size)
{
    void *mem = malloc(count * size);

    if (!mem) return NULL;

    RtlZeroMemory(mem, count * size);

    return mem;
}

void
free(void *mem)
{
    PLWIP_MEM_HEADER Header;

    if (!mem)
        return;

    Header = (PLWIP_MEM_HEADER)mem - 1;
    ASSERT(Header->Class <= LWIP_MEM_POOL_CLASS);
    if (Header->Class < LWIP_MEM_CLASSES && ReadAcquire(&LwipMemReady))
        ExFreeToNPagedLookasideList(&LwipMemLookaside[Header->Class], Header);
    else
        ExFreePoolWithTag(Header, LWIP_TAG);
}

/* This is only used to trim in lwIP */
void *
realloc(void *mem, size_t size)
{
    void* new_mem;

    /* realloc() with a NULL mem pointer acts like a call to malloc() */
    if (mem == NULL) {
        return malloc(size);
    }

    /* realloc() with a size 0 acts like a call to free() */
    if (size == 0) {
        free(mem);
        return NULL;
    }

    /* Allocate the new buffer first */
    new_mem = malloc(size);
    if (new_mem == NULL) {
        /* The old buffer is still intact */
        return NULL;
    }

    /* Copy the data over */
    RtlCopyMemory(new_mem, mem, size);

    /* Deallocate the old buffer */
    free(mem);

    /* Return the newly allocated block */
    return new_mem;
}
