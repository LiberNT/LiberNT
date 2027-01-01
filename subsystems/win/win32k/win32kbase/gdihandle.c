/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session's GDI handle table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <pseh/pseh2.h>

typedef struct _W32K_GDI_ENTRY
{
    union
    {
        PW32K_GDI_OBJECT Object;
        ULONG_PTR NextFree;
    };
    HANDLE OwnerProcessId;
    UCHAR Type;
    UCHAR Unique;
    UCHAR Flags;
    UCHAR Reserved;
} W32K_GDI_ENTRY, *PW32K_GDI_ENTRY;

/* A live entry shows its own handle under a kernel address prefix, never the address of the object */
#define W32K_GDI_SHARED_OBJECT 0xFF00000000000000ULL

#define W32K_GDI_ENTRY_DELETED 0x01
#define W32K_GDI_ENTRY_STOCK 0x02
#define W32K_GDI_ENTRY_SYSTEM 0x04
#define W32K_GDI_ENTRY_UNDELETABLE 0x08
#define W32K_GDI_ENTRY_ENGINE 0x10

/* A program cannot change the owner of such an object */
#define W32K_GDI_ENTRY_FIXED (W32K_GDI_ENTRY_STOCK | W32K_GDI_ENTRY_SYSTEM | W32K_GDI_ENTRY_ENGINE)

#define W32K_GDI_TABLE_INITIAL 0x400UL
#define W32K_GDI_FREE_END ((ULONG_PTR)0)

typedef struct _W32K_GDI_HANDLE_SESSION
{
    ULONG_PTR W32kGdiLock;
    PW32K_GDI_ENTRY W32kGdiEntries;
    ULONG W32kGdiCapacity;
    ULONG W32kGdiUsed;
    ULONG_PTR W32kGdiFreeHead;
    ULONG W32kGdiLive;
    PVOID W32kGdiSharedSection;
    PW32K_GDI_SHARED_MEMORY W32kGdiShared;
} W32K_GDI_HANDLE_SESSION;

W32K_DEFINE_SESSION_PART(W32kGdiHandleSession, W32K_GDI_HANDLE_SESSION, NULL);

#define W32kGdiHandleSessionOf() W32K_BASE_SESSION(W32kGdiHandleSession, W32K_GDI_HANDLE_SESSION)
#define W32kGdiLock (W32kGdiHandleSessionOf()->W32kGdiLock)
#define W32kGdiEntries (W32kGdiHandleSessionOf()->W32kGdiEntries)
#define W32kGdiCapacity (W32kGdiHandleSessionOf()->W32kGdiCapacity)
#define W32kGdiUsed (W32kGdiHandleSessionOf()->W32kGdiUsed)
#define W32kGdiFreeHead (W32kGdiHandleSessionOf()->W32kGdiFreeHead)
#define W32kGdiLive (W32kGdiHandleSessionOf()->W32kGdiLive)
#define W32kGdiSharedSection (W32kGdiHandleSessionOf()->W32kGdiSharedSection)
#define W32kGdiShared (W32kGdiHandleSessionOf()->W32kGdiShared)

static PW32K_GDI_CLEANUP W32kGdiCleanup[W32kGdiTypeMax + 1];

C_ASSERT(W32K_GDI_HANDLE_LIMIT <= 0x10000UL);

static
VOID
W32kAcquireGdiExclusive(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&W32kGdiLock, 0);
}

static
VOID
W32kReleaseGdiExclusive(VOID)
{
    ExReleasePushLockExclusiveEx(&W32kGdiLock, 0);
    KeLeaveCriticalRegion();
}

static
VOID
W32kAcquireGdiShared(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockSharedEx(&W32kGdiLock, 0);
}

static
VOID
W32kReleaseGdiShared(VOID)
{
    ExReleasePushLockSharedEx(&W32kGdiLock, 0);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
W32kCreateGdiSharedMemory(VOID)
{
    LARGE_INTEGER Size;
    SIZE_T ViewSize = 0;
    PVOID View = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kGdiSharedSection == NULL);
    ASSERT(W32kGdiShared == NULL);

    Size.QuadPart = sizeof(W32K_GDI_SHARED_MEMORY);
    Status = MmCreateSection(&W32kGdiSharedSection, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT,
                             NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kGdiSharedSection = NULL;
        return Status;
    }

    Status = MmMapViewInSessionSpace(W32kGdiSharedSection, &View, &ViewSize);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(W32kGdiSharedSection);
        W32kGdiSharedSection = NULL;
        return Status;
    }

    ASSERT(ViewSize >= sizeof(W32K_GDI_SHARED_MEMORY));
    W32kGdiShared = View;
    return STATUS_SUCCESS;
}

VOID
W32kCountDisplayChange(VOID)
{
    PAGED_CODE();
    ASSERT(W32kGdiShared != NULL);
    InterlockedIncrement((PLONG)&W32kGdiShared->DisplaySettingsUniqueness);
}

/* The counter of this session at an address that is valid in every context; it stays there until the machine stops */
PLONG
W32kMapAdapterCounter(VOID)
{
    PVOID Counter;
    PVOID Mapped;
    PMDL Mdl;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(W32kGdiShared != NULL);

    Counter = &W32kGdiShared->AdapterPopulationUniqueness;
    Mdl = IoAllocateMdl(Counter, sizeof(LONG), FALSE, FALSE, NULL);
    if (Mdl == NULL)
        return NULL;
    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, KernelMode, IoWriteAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return NULL;
    }
    Mapped = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
    if (Mapped == NULL)
    {
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
    return Mapped;
}

NTSTATUS
W32kInitializeGdiHandles(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kGdiEntries == NULL);

    ExInitializePushLock(&W32kGdiLock);
    Status = W32kCreateGdiSharedMemory();
    if (!NT_SUCCESS(Status))
        return Status;

    W32kGdiEntries = ExAllocatePoolZero(PagedPool, W32K_GDI_TABLE_INITIAL * sizeof(W32K_GDI_ENTRY),
                                        W32K_TAG_HANDLES);
    if (W32kGdiEntries == NULL)
        return STATUS_NO_MEMORY;

    C_ASSERT(W32K_GDI_FIRST_STOCK_HANDLE + W32K_GDI_STOCK_COUNT <= W32K_GDI_TABLE_INITIAL);
    W32kGdiCapacity = W32K_GDI_TABLE_INITIAL;
    W32kGdiUsed = W32K_GDI_FIRST_STOCK_HANDLE + W32K_GDI_STOCK_COUNT;
    W32kGdiFreeHead = W32K_GDI_FREE_END;
    W32kGdiLive = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kGrowGdiTable(VOID)
{
    PW32K_GDI_ENTRY Entries;
    ULONG Capacity;

    PAGED_CODE();
    ASSERT(W32kGdiUsed == W32kGdiCapacity);

    if (W32kGdiCapacity >= W32K_GDI_HANDLE_LIMIT)
        return STATUS_NO_MEMORY;

    Capacity = W32kGdiCapacity * 2;
    if (Capacity > W32K_GDI_HANDLE_LIMIT)
        Capacity = W32K_GDI_HANDLE_LIMIT;

    Entries = ExAllocatePoolZero(PagedPool, Capacity * sizeof(W32K_GDI_ENTRY), W32K_TAG_HANDLES);
    if (Entries == NULL)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(Entries, W32kGdiEntries, W32kGdiCapacity * sizeof(W32K_GDI_ENTRY));
    ExFreePoolWithTag(W32kGdiEntries, W32K_TAG_HANDLES);
    W32kGdiEntries = Entries;
    W32kGdiCapacity = Capacity;
    return STATUS_SUCCESS;
}

static
VOID
W32kPublishGdiEntry(
    _In_ ULONG Index,
    _In_ HANDLE Handle,
    _In_opt_ HANDLE OwnerProcessId,
    _In_ UCHAR Flags)
{
    PW32K_GDI_HANDLE_ENTRY Shared;

    ASSERT(Index != 0);
    ASSERT(Index < W32K_GDI_MAX_HANDLE_COUNT);
    ASSERT(W32kGdiShared != NULL);

    Shared = &W32kGdiShared->Handles[Index];
    ASSERT(Shared->Type == 0 || (Shared->Flags & W32K_GDI_SHARED_DELETED));
    WriteUCharRelease(&Shared->Type, 0);
    KeMemoryBarrier();
    Shared->Object = W32K_GDI_SHARED_OBJECT | ((ULONG)(HIWORD((ULONG_PTR)Handle) >> 8) << 16) | Index;
    Shared->Owner = (ULONG)(ULONG_PTR)OwnerProcessId;
    Shared->Unique = HIWORD((ULONG_PTR)Handle);
    Shared->Flags = Flags;
    Shared->UserPointer = 0;
    WriteUCharRelease(&Shared->Type, (UCHAR)(W32K_GDI_HANDLE_TYPE(Handle) & 0x1F));
}

static
VOID
W32kRetractGdiEntry(
    _In_ ULONG Index)
{
    PW32K_GDI_HANDLE_ENTRY Shared;

    ASSERT(Index != 0);
    ASSERT(Index < W32K_GDI_MAX_HANDLE_COUNT);
    ASSERT(W32kGdiShared != NULL);

    Shared = &W32kGdiShared->Handles[Index];
    ASSERT(Shared->Type != 0);
    ASSERT(!(Shared->Flags & W32K_GDI_SHARED_DELETED));
    if (Shared->Type == W32kGdiTypeRegion)
    {
        WriteUCharRelease(&Shared->Flags, Shared->Flags | W32K_GDI_SHARED_DELETED);
        return;
    }
    WriteUCharRelease(&Shared->Type, 0);
    Shared->Object = 0;
    Shared->Owner = 0;
}

static
PW32K_GDI_ENTRY
W32kAllocateGdiEntry(
    _Out_ PULONG Index)
{
    PW32K_GDI_ENTRY Entry;
    ULONG Slot;

    PAGED_CODE();

    if (W32kGdiFreeHead != W32K_GDI_FREE_END)
    {
        Slot = (ULONG)W32kGdiFreeHead;
        ASSERT(Slot != 0);
        ASSERT(Slot < W32kGdiUsed);
        Entry = &W32kGdiEntries[Slot];
        ASSERT(Entry->Type == W32kGdiTypeNone);
        W32kGdiFreeHead = Entry->NextFree;
        Entry->NextFree = 0;
        *Index = Slot;
        return Entry;
    }

    if (W32kGdiUsed == W32kGdiCapacity && !NT_SUCCESS(W32kGrowGdiTable()))
        return NULL;

    Slot = W32kGdiUsed++;
    ASSERT(Slot != 0);
    ASSERT(Slot < W32kGdiCapacity);
    Entry = &W32kGdiEntries[Slot];
    ASSERT(Entry->Type == W32kGdiTypeNone);
    *Index = Slot;
    return Entry;
}

PVOID
NTAPI
W32kCreateGdiObject(
    _In_ W32K_GDI_TYPE Type,
    _In_ SIZE_T Size,
    _In_ ULONG Flags,
    _Out_ PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object;
    PW32K_GDI_ENTRY Entry;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));
    ASSERT(Size >= sizeof(W32K_GDI_OBJECT));
    ASSERT((Flags & ~(W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_SYSTEM | W32K_GDI_CREATE_ENGINE |
                       W32K_GDI_CREATE_MEMORY_DC)) == 0);
    ASSERT(!(Flags & W32K_GDI_CREATE_MEMORY_DC) || Type == W32kGdiTypeDc);
    ASSERT(!(Flags & (W32K_GDI_CREATE_SYSTEM | W32K_GDI_CREATE_ENGINE)) || (Flags & W32K_GDI_CREATE_PUBLIC));
    ASSERT(!(Flags & W32K_GDI_CREATE_ENGINE) || Type == W32kGdiTypeSurface || Type == W32kGdiTypePalette);
    ASSERT(Handle != NULL);

    *Handle = NULL;

    Object = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_GDI);
    if (Object == NULL)
        return NULL;

    W32kAcquireGdiExclusive();
    Entry = W32kAllocateGdiEntry(&Index);
    if (Entry == NULL)
    {
        W32kReleaseGdiExclusive();
        ExFreePoolWithTag(Object, W32K_TAG_GDI);
        return NULL;
    }

    Entry->Unique++;
    Entry->Type = (UCHAR)Type;
    Entry->Flags = (Flags & W32K_GDI_CREATE_SYSTEM) ? W32K_GDI_ENTRY_SYSTEM : 0;
    if (Flags & W32K_GDI_CREATE_ENGINE)
        Entry->Flags |= W32K_GDI_ENTRY_ENGINE;
    Entry->OwnerProcessId = (Flags & W32K_GDI_CREATE_PUBLIC) ? NULL : PsGetCurrentProcessId();
    Object->Handle = W32K_MAKE_GDI_HANDLE(Index, Type, Entry->Unique);
    Object->References = 2;
    Object->Flags = 0;
    Object->OwnerProcessId = Entry->OwnerProcessId;
    WritePointerRelease((PVOID volatile *)&Entry->Object, Object);
    W32kPublishGdiEntry(Index, Object->Handle, Entry->OwnerProcessId,
                        (Flags & W32K_GDI_CREATE_MEMORY_DC) ? W32K_GDI_SHARED_MEMORY_DC : 0);
    W32kGdiLive++;
    W32kReleaseGdiExclusive();

    ASSERT(W32K_GDI_HANDLE_INDEX(Object->Handle) == Index);
    ASSERT(W32K_GDI_HANDLE_TYPE(Object->Handle) == (ULONG)Type);

    *Handle = Object->Handle;
    return Object;
}

PVOID
NTAPI
W32kCreateStockGdiObject(
    _In_ W32K_GDI_TYPE Type,
    _In_ SIZE_T Size,
    _In_ ULONG StockIndex,
    _Out_ PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object;
    PW32K_GDI_ENTRY Entry;
    ULONG Index = W32K_GDI_FIRST_STOCK_HANDLE + StockIndex;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));
    ASSERT(Size >= sizeof(W32K_GDI_OBJECT));
    ASSERT(StockIndex < W32K_GDI_STOCK_COUNT);
    ASSERT(Handle != NULL);

    *Handle = NULL;
    if (StockIndex >= W32K_GDI_STOCK_COUNT)
        return NULL;

    Object = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_GDI);
    if (Object == NULL)
        return NULL;

    W32kAcquireGdiExclusive();
    ASSERT(Index < W32kGdiUsed);
    Entry = &W32kGdiEntries[Index];
    if (Entry->Type != W32kGdiTypeNone)
    {
        W32kReleaseGdiExclusive();
        ExFreePoolWithTag(Object, W32K_TAG_GDI);
        return NULL;
    }

    Entry->Unique++;
    Entry->Type = (UCHAR)Type;
    Entry->Flags = W32K_GDI_ENTRY_STOCK;
    Entry->OwnerProcessId = NULL;
    Object->Handle = W32K_MAKE_GDI_HANDLE(Index, Type, Entry->Unique);
    Object->References = 2;
    Object->Flags = 0;
    Object->OwnerProcessId = NULL;
    WritePointerRelease((PVOID volatile *)&Entry->Object, Object);
    W32kPublishGdiEntry(Index, (HANDLE)((ULONG_PTR)Object->Handle | W32K_GDI_HANDLE_STOCK), NULL, 0);
    W32kGdiLive++;
    W32kReleaseGdiExclusive();

    *Handle = (HANDLE)((ULONG_PTR)Object->Handle | W32K_GDI_HANDLE_STOCK);
    return Object;
}

VOID
NTAPI
W32kSetGdiUserPointer(
    _In_ PVOID Object,
    _In_opt_ PVOID UserPointer)
{
    PW32K_GDI_OBJECT Header = Object;
    ULONG Index = W32K_GDI_HANDLE_INDEX(Header->Handle);

    PAGED_CODE();
    ASSERT(Index != 0);

    W32kAcquireGdiExclusive();
    ASSERT(Index < W32kGdiUsed);
    ASSERT(W32kGdiEntries[Index].Object == Header);
    if (!(W32kGdiEntries[Index].Flags & W32K_GDI_ENTRY_DELETED))
        WriteULong64Release(&W32kGdiShared->Handles[Index].UserPointer, (ULONG64)(ULONG_PTR)UserPointer);
    W32kReleaseGdiExclusive();
}

VOID
NTAPI
W32kSetGdiOwner(
    _In_ PVOID Object,
    _In_opt_ HANDLE ProcessId)
{
    PW32K_GDI_OBJECT Header = Object;
    ULONG Index = W32K_GDI_HANDLE_INDEX(Header->Handle);
    PW32K_GDI_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Index != 0);

    W32kAcquireGdiExclusive();
    ASSERT(Index < W32kGdiUsed);
    Entry = &W32kGdiEntries[Index];
    ASSERT(Entry->Object == Header);
    ASSERT(!(Entry->Flags & (W32K_GDI_ENTRY_STOCK | W32K_GDI_ENTRY_SYSTEM)));
    if (Entry->Flags & W32K_GDI_ENTRY_ENGINE)
    {
        ASSERT(Entry->Type == W32kGdiTypePalette);
        ASSERT(ProcessId != NULL);
        Entry->Flags &= ~W32K_GDI_ENTRY_ENGINE;
    }
    Entry->OwnerProcessId = ProcessId;
    Header->OwnerProcessId = ProcessId;
    if (!(Entry->Flags & W32K_GDI_ENTRY_DELETED))
        W32kGdiShared->Handles[Index].Owner = (ULONG)(ULONG_PTR)ProcessId;
    W32kReleaseGdiExclusive();
}

PVOID
NTAPI
W32kGetStockGdiObject(
    _In_ ULONG StockIndex)
{
    PW32K_GDI_OBJECT Object = NULL;
    PW32K_GDI_ENTRY Entry;
    LONG References;

    PAGED_CODE();
    ASSERT(StockIndex < W32K_GDI_STOCK_COUNT);

    if (StockIndex >= W32K_GDI_STOCK_COUNT)
        return NULL;

    W32kAcquireGdiShared();
    Entry = &W32kGdiEntries[W32K_GDI_FIRST_STOCK_HANDLE + StockIndex];
    if (Entry->Type != W32kGdiTypeNone)
    {
        ASSERT(Entry->Flags & W32K_GDI_ENTRY_STOCK);
        Object = Entry->Object;
        References = InterlockedIncrement(&Object->References);
        ASSERT(References > 1);
    }
    W32kReleaseGdiShared();
    return Object;
}

static
PW32K_GDI_ENTRY
W32kLookupGdiEntry(
    _In_opt_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type)
{
    PW32K_GDI_ENTRY Entry;
    ULONG Index;

    if (!W32kIsHandleValue(Handle))
        return NULL;

    Index = W32K_GDI_HANDLE_INDEX(Handle);
    if (Index == 0 || Index >= W32kGdiUsed)
        return NULL;

    if (W32K_GDI_HANDLE_TYPE(Handle) != (ULONG)Type)
        return NULL;

    Entry = &W32kGdiEntries[Index];
    if (Entry->Type != (UCHAR)Type || Entry->Unique != W32K_GDI_HANDLE_UNIQUE(Handle))
        return NULL;

    if (Entry->Flags & W32K_GDI_ENTRY_DELETED)
        return NULL;

    if (Entry->OwnerProcessId != NULL && Entry->OwnerProcessId != PsGetCurrentProcessId())
        return NULL;

    ASSERT(Entry->Object != NULL);
    ASSERT((ULONG)(ULONG_PTR)Entry->Object->Handle == ((ULONG)(ULONG_PTR)Handle & ~W32K_GDI_HANDLE_STOCK));
    return Entry;
}

PVOID
NTAPI
W32kReferenceGdiHandle(
    _In_opt_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type)
{
    PW32K_GDI_ENTRY Entry;
    PW32K_GDI_OBJECT Object = NULL;
    LONG References;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));

    W32kAcquireGdiShared();
    Entry = W32kLookupGdiEntry(Handle, Type);
    if (Entry != NULL)
    {
        Object = Entry->Object;
        References = InterlockedIncrement(&Object->References);
        ASSERT(References > 1);
    }
    W32kReleaseGdiShared();

    return Object;
}

VOID
NTAPI
W32kDereferenceGdiObject(
    _In_ PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;
    PW32K_GDI_CLEANUP Cleanup;
    PW32K_GDI_ENTRY Entry;
    LONG References;
    ULONG Index, Type;

    PAGED_CODE();
    ASSERT(Header != NULL);

    References = InterlockedDecrement(&Header->References);
    ASSERT(References >= 0);
    if (References != 0)
        return;

    Index = W32K_GDI_HANDLE_INDEX(Header->Handle);
    Type = W32K_GDI_HANDLE_TYPE(Header->Handle);
    ASSERT(Type <= W32kGdiTypeMax);

    W32kAcquireGdiExclusive();
    ASSERT(Index != 0);
    ASSERT(Index < W32kGdiUsed);
    Entry = &W32kGdiEntries[Index];
    ASSERT(Entry->Object == Header);
    ASSERT(Entry->Flags & W32K_GDI_ENTRY_DELETED);
    ASSERT(W32kGdiLive != 0);
    Entry->Type = W32kGdiTypeNone;
    Entry->Flags = 0;
    Entry->OwnerProcessId = NULL;
    Entry->NextFree = W32kGdiFreeHead;
    W32kGdiFreeHead = Index;
    W32kGdiLive--;
    W32kReleaseGdiExclusive();

    Cleanup = ReadPointerAcquire((PVOID volatile *)&W32kGdiCleanup[Type]);
    if (Cleanup != NULL)
        Cleanup(Header);
    ExFreePoolWithTag(Header, W32K_TAG_GDI);
}

VOID
NTAPI
W32kSelectGdiObject(
    _In_ PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;
    LONG Selections;

    ASSERT(Header != NULL);
    ASSERT(Header->References > 0);
    Selections = InterlockedIncrement(&Header->Selections);
    ASSERT(Selections > 0);
}

/* Gives back the selection and its reference; an object deleted while selected goes with its last selection */
VOID
NTAPI
W32kUnselectGdiObject(
    _In_ PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;
    ULONG Index = W32K_GDI_HANDLE_INDEX(Header->Handle);
    BOOLEAN Delete = FALSE;
    PW32K_GDI_ENTRY Entry;
    LONG Selections;

    PAGED_CODE();
    ASSERT(Index != 0);

    Selections = InterlockedDecrement(&Header->Selections);
    ASSERT(Selections >= 0);
    if (Selections == 0 && (ReadAcquire(&Header->Flags) & W32K_GDI_OBJECT_DELETE_PENDING))
    {
        W32kAcquireGdiExclusive();
        ASSERT(Index < W32kGdiUsed);
        Entry = &W32kGdiEntries[Index];
        ASSERT(Entry->Object == Header);
        if (!(Entry->Flags & W32K_GDI_ENTRY_DELETED) && ReadAcquire(&Header->Selections) == 0)
        {
            Entry->Flags |= W32K_GDI_ENTRY_DELETED;
            W32kRetractGdiEntry(Index);
            Delete = TRUE;
        }
        W32kReleaseGdiExclusive();
    }
    if (Delete)
        W32kDereferenceGdiObject(Header);
    W32kDereferenceGdiObject(Header);
}

VOID
NTAPI
W32kRegisterGdiCleanup(
    _In_ W32K_GDI_TYPE Type,
    _In_ PW32K_GDI_CLEANUP Cleanup)
{
    PVOID Previous;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));
    ASSERT(Cleanup != NULL);

    /* Every session registers the same routine of the one image */
    Previous = InterlockedCompareExchangePointer((PVOID volatile *)&W32kGdiCleanup[Type], (PVOID)Cleanup, NULL);
    ASSERT(Previous == NULL || Previous == (PVOID)Cleanup);
}

static
BOOLEAN
W32kDeleteGdiEntry(
    _In_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type,
    _In_ BOOLEAN Engine,
    _In_ BOOLEAN OwnedOnly)
{
    PW32K_GDI_ENTRY Entry;
    PW32K_GDI_OBJECT Object;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));

    if ((ULONG_PTR)Handle & W32K_GDI_HANDLE_STOCK)
        return FALSE;

    W32kAcquireGdiExclusive();
    Entry = W32kLookupGdiEntry(Handle, Type);
    if (Entry == NULL || (Entry->Flags & W32K_GDI_ENTRY_STOCK) ||
        (OwnedOnly && Entry->OwnerProcessId != PsGetCurrentProcessId()))
    {
        W32kReleaseGdiExclusive();
        return FALSE;
    }
    if (Entry->Flags & W32K_GDI_ENTRY_SYSTEM)
    {
        ASSERT(Entry->OwnerProcessId == NULL);
        W32kReleaseGdiExclusive();
        return TRUE;
    }
    if ((Entry->Flags & W32K_GDI_ENTRY_UNDELETABLE) || ((Entry->Flags & W32K_GDI_ENTRY_ENGINE) && !Engine))
    {
        W32kReleaseGdiExclusive();
        return TRUE;
    }

    Object = Entry->Object;
    if (Type == W32kGdiTypePalette)
    {
        if (ReadAcquire(&Object->Selections) != 0)
        {
            W32kReleaseGdiExclusive();
            return FALSE;
        }
    }
    else
    {
        InterlockedOr(&Object->Flags, W32K_GDI_OBJECT_DELETE_PENDING);
        if (ReadAcquire(&Object->Selections) != 0)
        {
            W32kReleaseGdiExclusive();
            return TRUE;
        }
    }
    Entry->Flags |= W32K_GDI_ENTRY_DELETED;
    W32kRetractGdiEntry(W32K_GDI_HANDLE_INDEX(Handle));
    W32kReleaseGdiExclusive();

    W32kDereferenceGdiObject(Object);
    return TRUE;
}

/* An object of the engine, such as the picture of a window, outlives DeleteObject, which still reports success */
BOOLEAN
NTAPI
W32kDeleteGdiHandle(
    _In_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type)
{
    PAGED_CODE();
    return W32kDeleteGdiEntry(Handle, Type, FALSE, FALSE);
}

BOOLEAN
W32kDeleteEngineObject(
    _In_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type)
{
    PAGED_CODE();
    ASSERT(Type == W32kGdiTypeSurface || Type == W32kGdiTypePalette);
    return W32kDeleteGdiEntry(Handle, Type, TRUE, FALSE);
}

BOOLEAN
NTAPI
W32kDeleteOwnedGdiHandle(
    _In_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type)
{
    return W32kDeleteGdiEntry(Handle, Type, TRUE, TRUE);
}

/* An undeletable object outlives DeleteObject, which still reports success, until its holder marks it deletable */
BOOLEAN
NTAPI
W32kMarkGdiUndeletable(
    _In_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type,
    _In_ BOOLEAN Undeletable)
{
    PW32K_GDI_ENTRY Entry;
    BOOLEAN Done = FALSE;

    PAGED_CODE();
    ASSERT(W32kIsGdiType(Type));

    if ((ULONG_PTR)Handle & W32K_GDI_HANDLE_STOCK)
        return FALSE;
    W32kAcquireGdiExclusive();
    Entry = W32kLookupGdiEntry(Handle, Type);
    if (Entry != NULL && !(Entry->Flags & W32K_GDI_ENTRY_FIXED))
    {
        if (Undeletable)
            Entry->Flags |= W32K_GDI_ENTRY_UNDELETABLE;
        else
            Entry->Flags &= ~W32K_GDI_ENTRY_UNDELETABLE;
        Done = TRUE;
    }
    W32kReleaseGdiExclusive();
    return Done;
}

ULONG
NTAPI
W32kCountGdiObjects(
    _In_opt_ HANDLE ProcessId)
{
    PW32K_GDI_ENTRY Entry;
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();

    W32kAcquireGdiShared();
    for (Index = 1; Index < W32kGdiUsed; Index++)
    {
        Entry = &W32kGdiEntries[Index];
        if (Entry->Type == W32kGdiTypeNone || (Entry->Flags & (W32K_GDI_ENTRY_DELETED | W32K_GDI_ENTRY_STOCK)))
            continue;
        if (ProcessId == NULL || Entry->OwnerProcessId == ProcessId)
            Count++;
    }
    ASSERT(Count <= W32kGdiLive);
    W32kReleaseGdiShared();
    return Count;
}

VOID
W32kDestroyProcessGdiObjects(
    _In_ HANDLE ProcessId)
{
    PW32K_GDI_ENTRY Entry;
    PW32K_GDI_OBJECT Object;
    ULONG Index;

    PAGED_CODE();
    ASSERT(ProcessId != NULL);

    for (Index = 1;; Index++)
    {
        Object = NULL;

        W32kAcquireGdiExclusive();
        if (Index >= W32kGdiUsed)
        {
            W32kReleaseGdiExclusive();
            return;
        }

        Entry = &W32kGdiEntries[Index];
        if (Entry->Type != W32kGdiTypeNone && !(Entry->Flags & W32K_GDI_ENTRY_DELETED) &&
            Entry->OwnerProcessId == ProcessId)
        {
            Entry->Flags |= W32K_GDI_ENTRY_DELETED;
            W32kRetractGdiEntry(Index);
            Object = Entry->Object;
        }
        W32kReleaseGdiExclusive();

        if (Object != NULL)
            W32kDereferenceGdiObject(Object);
    }
}

NTSTATUS
W32kMapGdiSharedMemory(
    _In_ PEPROCESS Process)
{
    PVOID Base = NULL;
    SIZE_T ViewSize = 0;
    PPEB Peb;
    struct _PEB32 *Peb32;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Process == PsGetCurrentProcess());
    ASSERT(W32kGdiSharedSection != NULL);

    Peb32 = PsGetProcessWow64Process(Process);
    ASSERT(Peb32 == NULL || (ULONG_PTR)Peb32 < (ULONG_PTR)MM_USER_PROBE_ADDRESS);
    Status = MmMapViewOfSection(W32kGdiSharedSection, Process, &Base, Peb32 != NULL ? 1 : 0, 0, NULL, &ViewSize,
                                ViewUnmap, 0, PAGE_READONLY);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Peb32 == NULL || (ULONG_PTR)Base + ViewSize <= MAXULONG);

    Peb = PsGetProcessPeb(Process);
    _SEH2_TRY
    {
        if (Peb != NULL)
            Peb->GdiSharedHandleTable = Base;
        if (Peb32 != NULL)
            Peb32->GdiSharedHandleTable = PtrToUlong(Base);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        MmUnmapViewOfSection(Process, Base);
    return Status;
}

C_ASSERT(sizeof(W32K_GDI_HANDLE_ENTRY) == 24);

NTSTATUS
APIENTRY
NtGdiGetEntry(
    _In_ INT Index,
    _Out_writes_bytes_(sizeof(W32K_GDI_HANDLE_ENTRY)) PVOID Entry)
{
    W32K_GDI_HANDLE_ENTRY Copy;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    /* FIXME: a 32-bit caller expects the 20-byte entry of its own handle table layout */
    if (Index < 0 || (ULONG)Index >= W32K_GDI_MAX_HANDLE_COUNT || W32kGdiShared == NULL)
        return STATUS_INVALID_PARAMETER;
    W32kAcquireGdiShared();
    Copy = W32kGdiShared->Handles[Index];
    W32kReleaseGdiShared();
    _SEH2_TRY
    {
        ProbeForWrite(Entry, sizeof(Copy), sizeof(ULONG));
        RtlCopyMemory(Entry, &Copy, sizeof(Copy));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* FIXME: the attribute bits and the transfer rules below stand in until measured; bit 0 makes the object a stock object */
#define W32K_GDI_ATTRIBUTE_STOCK 0x00000001UL

static
HANDLE
W32kChangeGdiAttributes(
    _In_opt_ HANDLE Handle,
    _In_ W32K_GDI_TYPE Type,
    _In_ DWORD Flags,
    _In_ BOOLEAN Set)
{
    PW32K_GDI_ENTRY Entry;
    ULONG Index;
    HANDLE Result = NULL;

    PAGED_CODE();

    if (Flags != W32K_GDI_ATTRIBUTE_STOCK)
        return NULL;
    W32kAcquireGdiExclusive();
    Entry = W32kLookupGdiEntry((HANDLE)((ULONG_PTR)Handle & ~(ULONG_PTR)W32K_GDI_HANDLE_STOCK), Type);
    Index = W32K_GDI_HANDLE_INDEX(Handle);
    if (Entry != NULL && !(Entry->Flags & (W32K_GDI_ENTRY_SYSTEM | W32K_GDI_ENTRY_ENGINE)) &&
        (Index < W32K_GDI_FIRST_STOCK_HANDLE || Index >= W32K_GDI_FIRST_STOCK_HANDLE + W32K_GDI_STOCK_COUNT))
    {
        if (Set)
        {
            Entry->Flags |= W32K_GDI_ENTRY_STOCK;
            Entry->OwnerProcessId = NULL;
            Entry->Object->OwnerProcessId = NULL;
            W32kGdiShared->Handles[Index].Owner = 0;
            Result = (HANDLE)((ULONG_PTR)Entry->Object->Handle | W32K_GDI_HANDLE_STOCK);
        }
        else if (Entry->Flags & W32K_GDI_ENTRY_STOCK)
        {
            Entry->Flags &= ~W32K_GDI_ENTRY_STOCK;
            Entry->OwnerProcessId = PsGetCurrentProcessId();
            Entry->Object->OwnerProcessId = Entry->OwnerProcessId;
            W32kGdiShared->Handles[Index].Owner = HandleToULong(Entry->OwnerProcessId);
            Result = Entry->Object->Handle;
        }
    }
    W32kReleaseGdiExclusive();
    return Result;
}

HBITMAP
APIENTRY
NtGdiSetBitmapAttributes(
    _In_ HBITMAP Bitmap,
    _In_ DWORD Flags)
{
    return (HBITMAP)W32kChangeGdiAttributes(Bitmap, W32kGdiTypeBitmap, Flags, TRUE);
}

HBITMAP
APIENTRY
NtGdiClearBitmapAttributes(
    _In_ HBITMAP Bitmap,
    _In_ DWORD Flags)
{
    return (HBITMAP)W32kChangeGdiAttributes(Bitmap, W32kGdiTypeBitmap, Flags, FALSE);
}

HBRUSH
APIENTRY
NtGdiSetBrushAttributes(
    _In_ HBRUSH Brush,
    _In_ DWORD Flags)
{
    return (HBRUSH)W32kChangeGdiAttributes(Brush, W32kGdiTypeBrush, Flags, TRUE);
}

HBRUSH
APIENTRY
NtGdiClearBrushAttributes(
    _In_ HBRUSH Brush,
    _In_ DWORD Flags)
{
    return (HBRUSH)W32kChangeGdiAttributes(Brush, W32kGdiTypeBrush, Flags, FALSE);
}

static
BOOL
W32kTransferGdiObject(
    _In_opt_ HANDLE Handle,
    _In_opt_ HANDLE ProcessId)
{
    PW32K_GDI_ENTRY Entry = NULL;
    ULONG Index;
    BOOL Done = FALSE;

    PAGED_CODE();

    if (!W32kIsHandleValue(Handle))
        return FALSE;
    Index = W32K_GDI_HANDLE_INDEX(Handle);
    W32kAcquireGdiExclusive();
    if (Index != 0 && Index < W32kGdiUsed)
        Entry = W32kLookupGdiEntry(Handle, (W32K_GDI_TYPE)W32K_GDI_HANDLE_TYPE(Handle));
    if (Entry != NULL && !(Entry->Flags & W32K_GDI_ENTRY_FIXED) &&
        Entry->OwnerProcessId == PsGetCurrentProcessId())
    {
        Entry->OwnerProcessId = ProcessId;
        Entry->Object->OwnerProcessId = ProcessId;
        W32kGdiShared->Handles[Index].Owner = HandleToULong(ProcessId);
        Done = TRUE;
    }
    W32kReleaseGdiExclusive();
    return Done;
}

BOOL
APIENTRY
NtGdiMakeObjectXferable(
    _In_ HANDLE Handle,
    _In_ DWORD ProcessId)
{
    /* FIXME: the object becomes usable by every process instead of only the one named */
    UNREFERENCED_PARAMETER(ProcessId);
    return W32kTransferGdiObject(Handle, NULL);
}

BOOL
APIENTRY
NtGdiMakeObjectUnXferable(
    _In_ HANDLE Handle)
{
    PW32K_GDI_ENTRY Entry;
    ULONG Index;
    BOOL Done = FALSE;

    PAGED_CODE();

    if (!W32kIsHandleValue(Handle))
        return FALSE;
    Index = W32K_GDI_HANDLE_INDEX(Handle);
    W32kAcquireGdiExclusive();
    Entry = (Index != 0 && Index < W32kGdiUsed) ? W32kLookupGdiEntry(Handle, (W32K_GDI_TYPE)W32K_GDI_HANDLE_TYPE(Handle)) : NULL;
    if (Entry != NULL && !(Entry->Flags & W32K_GDI_ENTRY_FIXED) && Entry->OwnerProcessId == NULL)
    {
        Entry->OwnerProcessId = PsGetCurrentProcessId();
        Entry->Object->OwnerProcessId = Entry->OwnerProcessId;
        W32kGdiShared->Handles[Index].Owner = HandleToULong(Entry->OwnerProcessId);
        Done = TRUE;
    }
    W32kReleaseGdiExclusive();
    return Done;
}
