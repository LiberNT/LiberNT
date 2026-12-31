/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session's USER handle table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

typedef struct _W32K_USER_ENTRY
{
    union
    {
        PW32K_USER_OBJECT Object;
        ULONG_PTR NextFree;
    };
    UCHAR Type;
    UCHAR Flags;
    USHORT Unique;
} W32K_USER_ENTRY, *PW32K_USER_ENTRY;

#define W32K_USER_ENTRY_DESTROYED 0x01

#define W32K_USER_TABLE_INITIAL 0x400UL
#define W32K_USER_FREE_END ((ULONG_PTR)0)
#define W32K_USER_QUOTA_DEFAULT 10000UL
#define W32K_USER_QUOTA_MIN 200UL
#define W32K_USER_QUOTA_MAX 18000UL

typedef struct _W32K_USER_HANDLE_SESSION
{
    PW32K_USER_ENTRY W32kUserEntries;
    ULONG W32kUserCapacity;
    ULONG W32kUserUsed;
    ULONG_PTR W32kUserFreeHead;
    ULONG W32kUserLive;
    ULONG W32kUserQuota;
    PVOID W32kUserSharedSection;
    PW32K_USER_SHARED_MEMORY W32kUserShared;
} W32K_USER_HANDLE_SESSION;

W32K_DEFINE_SESSION_PART(W32kUserHandleSession, W32K_USER_HANDLE_SESSION, NULL);

#define W32kUserHandleSessionOf() W32K_BASE_SESSION(W32kUserHandleSession, W32K_USER_HANDLE_SESSION)
#define W32kUserEntries (W32kUserHandleSessionOf()->W32kUserEntries)
#define W32kUserCapacity (W32kUserHandleSessionOf()->W32kUserCapacity)
#define W32kUserUsed (W32kUserHandleSessionOf()->W32kUserUsed)
#define W32kUserFreeHead (W32kUserHandleSessionOf()->W32kUserFreeHead)
#define W32kUserLive (W32kUserHandleSessionOf()->W32kUserLive)
#define W32kUserQuota (W32kUserHandleSessionOf()->W32kUserQuota)
#define W32kUserSharedSection (W32kUserHandleSessionOf()->W32kUserSharedSection)
#define W32kUserShared (W32kUserHandleSessionOf()->W32kUserShared)

static PW32K_USER_CLEANUP W32kUserCleanups[W32kUserTypeCount];

C_ASSERT(W32K_USER_HANDLE_LIMIT <= W32K_USER_MAX_HANDLE_COUNT);
C_ASSERT(W32kUserTypeCount <= 0x100);

static
BOOLEAN
W32kIsThreadOwnedType(
    _In_ W32K_USER_TYPE Type)
{
    return Type == W32kUserWindow || Type == W32kUserHook || Type == W32kUserWindowPos || Type == W32kUserRawInput ||
           Type == W32kUserWinEventHook || Type == W32kUserInputContext || Type == W32kUserTimer;
}

static
PW32K_PROCESS
W32kUserOwnerProcess(
    _In_ W32K_USER_TYPE Type,
    _In_opt_ PVOID Owner)
{
    if (Owner == NULL)
        return NULL;
    return W32kIsThreadOwnedType(Type) ? ((PW32K_THREAD)Owner)->Process : (PW32K_PROCESS)Owner;
}

static
VOID
W32kUncountUserObject(
    _In_ W32K_USER_TYPE Type,
    _In_opt_ PVOID Owner)
{
    PW32K_PROCESS W32Process = W32kUserOwnerProcess(Type, Owner);

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Process == NULL)
        return;
    ASSERT(W32Process->UserObjects > 0);
    W32Process->UserObjects--;
}

/* Input and the clipboard go on at the limit: their objects are the system's, not the program's */
static
BOOLEAN
W32kUserQuotaReached(
    _In_ W32K_USER_TYPE Type,
    _In_opt_ PW32K_PROCESS W32Process)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kUserQuota >= W32K_USER_QUOTA_MIN);
    ASSERT(W32kUserQuota <= W32K_USER_QUOTA_MAX);

    return W32Process != NULL && Type != W32kUserRawInput && Type != W32kUserClipData &&
           W32Process->UserObjects >= W32kUserQuota;
}

static
VOID
W32kPublishUserEntry(
    _In_ ULONG Index)
{
    PW32K_USER_ENTRY Entry = &W32kUserEntries[Index];
    PW32K_USER_HANDLE_ENTRY Shared = &W32kUserShared->Handles[Index];

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < W32K_USER_MAX_HANDLE_COUNT);

    Shared->Type = Entry->Type;
    Shared->Flags = (Entry->Flags & W32K_USER_ENTRY_DESTROYED) ? W32K_USER_HANDLE_DESTROYED : 0;
    Shared->Unique = Entry->Unique;
    if (Entry->Type == W32kUserFree)
    {
        Shared->HeapOffset = 0;
        Shared->DesktopId = 0;
        Shared->OwnerThreadId = 0;
        Shared->OwnerProcessId = 0;
    }
}

static
BOOLEAN
W32kUserUniqueMatches(
    _In_ USHORT HandleUnique,
    _In_ USHORT EntryUnique)
{
    if (HandleUnique == EntryUnique || HandleUnique == 0xFFFF)
        return TRUE;
    /* Only a 32-bit program may leave the reuse count out */
    return HandleUnique == 0 && (sizeof(PVOID) == sizeof(ULONG) || PsGetCurrentProcessWow64Process() != NULL);
}

static
USHORT
W32kNextUserUnique(
    _In_ USHORT Unique)
{
    Unique++;
    if (Unique == 0 || Unique == 0xFFFF)
        Unique = 1;

    ASSERT(Unique != 0);
    ASSERT(Unique != 0xFFFF);
    return Unique;
}

static
NTSTATUS
W32kGrowUserTable(VOID)
{
    PW32K_USER_ENTRY Entries;
    ULONG Capacity;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kUserUsed == W32kUserCapacity);

    if (W32kUserCapacity >= W32K_USER_HANDLE_LIMIT)
        return STATUS_NO_MEMORY;

    Capacity = W32kUserCapacity * 2;
    if (Capacity > W32K_USER_HANDLE_LIMIT)
        Capacity = W32K_USER_HANDLE_LIMIT;

    Entries = ExAllocatePoolZero(PagedPool, Capacity * sizeof(W32K_USER_ENTRY), W32K_TAG_HANDLES);
    if (Entries == NULL)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(Entries, W32kUserEntries, W32kUserCapacity * sizeof(W32K_USER_ENTRY));
    ExFreePoolWithTag(W32kUserEntries, W32K_TAG_HANDLES);
    W32kUserEntries = Entries;
    W32kUserCapacity = Capacity;
    return STATUS_SUCCESS;
}

NTSTATUS
W32kInitializeUserHandles(VOID)
{
    LARGE_INTEGER SectionSize;
    SIZE_T ViewSize = 0;
    PVOID View = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kUserEntries == NULL);
    ASSERT(W32kUserSharedSection == NULL);

    SectionSize.QuadPart = sizeof(W32K_USER_SHARED_MEMORY);
    Status = MmCreateSection(&W32kUserSharedSection, SECTION_ALL_ACCESS, NULL, &SectionSize, PAGE_READWRITE,
                             SEC_COMMIT, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = MmMapViewInSessionSpace(W32kUserSharedSection, &View, &ViewSize);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(W32kUserSharedSection);
        W32kUserSharedSection = NULL;
        return Status;
    }
    ASSERT(ViewSize >= sizeof(W32K_USER_SHARED_MEMORY));
    W32kUserShared = View;
    RtlZeroMemory(W32kUserShared, sizeof(*W32kUserShared));

    W32kUserEntries = ExAllocatePoolZero(PagedPool, W32K_USER_TABLE_INITIAL * sizeof(W32K_USER_ENTRY),
                                         W32K_TAG_HANDLES);
    if (W32kUserEntries == NULL)
        return STATUS_NO_MEMORY;

    W32kUserCapacity = W32K_USER_TABLE_INITIAL;
    W32kUserUsed = 1;
    W32kUserFreeHead = W32K_USER_FREE_END;
    W32kUserLive = 0;
    W32kUserQuota = W32kReadUserObjectQuota(W32K_USER_QUOTA_DEFAULT, W32K_USER_QUOTA_MIN, W32K_USER_QUOTA_MAX);
    return STATUS_SUCCESS;
}

static
PW32K_USER_ENTRY
W32kAllocateUserEntry(
    _Out_ PULONG Index)
{
    PW32K_USER_ENTRY Entry;
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kUserFreeHead != W32K_USER_FREE_END)
    {
        Slot = (ULONG)W32kUserFreeHead;
        ASSERT(Slot != 0);
        ASSERT(Slot < W32kUserUsed);
        Entry = &W32kUserEntries[Slot];
        ASSERT(Entry->Type == W32kUserFree);
        W32kUserFreeHead = Entry->NextFree;
        Entry->NextFree = 0;
        *Index = Slot;
        return Entry;
    }

    if (W32kUserUsed == W32kUserCapacity && !NT_SUCCESS(W32kGrowUserTable()))
        return NULL;

    Slot = W32kUserUsed++;
    ASSERT(Slot != 0);
    ASSERT(Slot < W32kUserCapacity);
    Entry = &W32kUserEntries[Slot];
    ASSERT(Entry->Type == W32kUserFree);
    ASSERT(Entry->Unique == 0);
    *Index = Slot;
    return Entry;
}

static
VOID
W32kFreeUserEntry(
    _In_ ULONG Index)
{
    PW32K_USER_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index != 0);
    ASSERT(Index < W32kUserUsed);

    Entry = &W32kUserEntries[Index];
    ASSERT(Entry->Type != W32kUserFree);
    ASSERT(Entry->Flags & W32K_USER_ENTRY_DESTROYED);
    ASSERT(W32kUserLive != 0);

    Entry->Type = W32kUserFree;
    Entry->Flags = 0;
    Entry->NextFree = W32kUserFreeHead;
    W32kUserFreeHead = Index;
    W32kUserLive--;
    W32kPublishUserEntry(Index);
}

PVOID
NTAPI
W32kCreateUserObject(
    _In_ W32K_USER_TYPE Type,
    _In_ SIZE_T Size,
    _In_opt_ PVOID Owner,
    _Out_ PHANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kUserOwnerProcess(Type, Owner);
    PW32K_USER_OBJECT Object;
    PW32K_USER_ENTRY Entry;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Type > W32kUserFree);
    ASSERT(Type < W32kUserTypeCount);
    ASSERT(Size >= sizeof(W32K_USER_OBJECT));
    ASSERT(Handle != NULL);

    *Handle = NULL;

    if (W32kUserQuotaReached(Type, W32Process))
    {
        W32kSetLastError(ERROR_NO_MORE_USER_HANDLES);
        return NULL;
    }
    Object = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_USER);
    if (Object == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Entry = W32kAllocateUserEntry(&Index);
    if (Entry == NULL)
    {
        ExFreePoolWithTag(Object, W32K_TAG_USER);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (W32Process != NULL)
        W32Process->UserObjects++;

    Entry->Unique = W32kNextUserUnique(Entry->Unique);
    Entry->Type = (UCHAR)Type;
    Entry->Flags = 0;
    Entry->Object = Object;
    W32kUserLive++;

    Object->Handle = W32K_MAKE_USER_HANDLE(Index, Entry->Unique);
    Object->References = 1;
    Object->Flags = 0;
    Object->Owner = Owner;

    ASSERT(W32K_USER_HANDLE_INDEX(Object->Handle) == Index);
    ASSERT(W32K_USER_HANDLE_UNIQUE(Object->Handle) == Entry->Unique);

    W32kPublishUserEntry(Index);
    if (Owner != NULL && W32kIsThreadOwnedType(Type))
    {
        PW32K_THREAD W32Thread = Owner;

        W32kUserShared->Handles[Index].OwnerThreadId = HandleToULong(PsGetThreadId(W32Thread->Thread));
        W32kUserShared->Handles[Index].OwnerProcessId = HandleToULong(PsGetThreadProcessId(W32Thread->Thread));
    }
    else if (Owner != NULL)
    {
        PW32K_PROCESS W32Process = Owner;

        W32kUserShared->Handles[Index].OwnerProcessId = HandleToULong(PsGetProcessId(W32Process->Process));
    }

    *Handle = Object->Handle;
    return Object;
}

VOID
NTAPI
W32kSetUserObjectView(
    _In_ PVOID Object,
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_opt_ PVOID View)
{
    PW32K_USER_OBJECT Header = Object;
    PW32K_USER_HANDLE_ENTRY Shared;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Header != NULL);
    ASSERT((Desktop == NULL) == (View == NULL));

    Index = W32K_USER_HANDLE_INDEX(Header->Handle);
    ASSERT(Index != 0);
    ASSERT(Index < W32kUserUsed);
    ASSERT(W32kUserEntries[Index].Object == Header);

    Shared = &W32kUserShared->Handles[Index];
    if (View == NULL)
    {
        Shared->DesktopId = 0;
        Shared->HeapOffset = 0;
        return;
    }
    Shared->DesktopId = (USHORT)Desktop->DesktopId;
    Shared->HeapOffset = W32kDesktopHeapOffset(Desktop, View);
    ASSERT(Shared->HeapOffset != 0);
}

NTSTATUS
W32kMapUserSharedMemory(
    _In_ PEPROCESS Process,
    _Out_ PVOID *ClientView)
{
    PVOID Base = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kUserSharedSection != NULL);

    *ClientView = NULL;
    Status = MmMapViewOfSection(W32kUserSharedSection, Process, &Base, PsGetProcessWow64Process(Process) != NULL ? 1 : 0,
                                0, NULL, &ViewSize, ViewUnmap, 0, PAGE_READONLY);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(ViewSize >= sizeof(W32K_USER_SHARED_MEMORY));
    *ClientView = Base;
    return STATUS_SUCCESS;
}

static
PEPROCESS
W32kUserEntryOwnerProcess(
    _In_ PW32K_USER_ENTRY Entry)
{
    PVOID Owner = Entry->Object->Owner;

    if (Owner == NULL)
        return NULL;
    if (W32kIsThreadOwnedType(Entry->Type))
    {
        ASSERT(((PW32K_THREAD)Owner)->Process != NULL);
        return ((PW32K_THREAD)Owner)->Process->Process;
    }
    return ((PW32K_PROCESS)Owner)->Process;
}

static
PW32K_USER_ENTRY
W32kLookupUserEntry(
    _In_opt_ HANDLE Handle)
{
    PW32K_USER_ENTRY Entry;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Index = W32K_USER_HANDLE_INDEX(Handle);
    if (Index == 0 || Index >= W32kUserUsed)
        return NULL;

    Entry = &W32kUserEntries[Index];
    if (Entry->Type == W32kUserFree || (Entry->Flags & W32K_USER_ENTRY_DESTROYED))
        return NULL;

    if (!W32kUserUniqueMatches(W32K_USER_HANDLE_UNIQUE(Handle), Entry->Unique))
        return NULL;

    ASSERT(Entry->Object != NULL);
    ASSERT(W32K_USER_HANDLE_INDEX(Entry->Object->Handle) == Index);
    return Entry;
}

NTSTATUS
NTAPI
W32kMapUserObjectView(
    _In_opt_ HANDLE Handle,
    _Out_ PVOID *ClientAddress)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_USER_HANDLE_ENTRY Shared;
    PW32K_USER_ENTRY Entry;
    PVOID Base;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(ClientAddress != NULL);

    *ClientAddress = NULL;
    Entry = W32kLookupUserEntry(Handle);
    if (Entry == NULL || !W32kIsUserObjectAccessible(Entry->Object->Handle, W32kUserEntryOwnerProcess(Entry), FALSE))
        return STATUS_INVALID_HANDLE;

    Shared = &W32kUserShared->Handles[W32K_USER_HANDLE_INDEX(Entry->Object->Handle)];
    ASSERT((Shared->DesktopId == 0) == (Shared->HeapOffset == 0));
    /* FIXME: an object on a desktop the thread is not on is refused; whether its heap is mapped instead is not measured */
    if (Shared->HeapOffset == 0 || W32Thread == NULL || W32Thread->Desktop == NULL ||
        Shared->DesktopId != (USHORT)W32Thread->Desktop->DesktopId)
    {
        return STATUS_INVALID_HANDLE;
    }

    Status = W32kMapDesktopView(W32Thread->Process, W32Thread->Desktop, &Base);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Shared->HeapOffset < W32Thread->Desktop->HeapSize);
    *ClientAddress = (PUCHAR)Base + Shared->HeapOffset;
    return STATUS_SUCCESS;
}

PVOID
NTAPI
W32kValidateUserHandle(
    _In_opt_ HANDLE Handle,
    _In_ W32K_USER_TYPE Type)
{
    PW32K_USER_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Type > W32kUserFree);
    ASSERT(Type < W32kUserTypeCount);

    Entry = W32kLookupUserEntry(Handle);
    if (Entry == NULL || Entry->Type != (UCHAR)Type)
        return NULL;
    if (!W32kIsUserObjectAccessible(Entry->Object->Handle, W32kUserEntryOwnerProcess(Entry), FALSE))
        return NULL;

    ASSERT(Entry->Object->References > 0);
    ASSERT(!(Entry->Object->Flags & W32K_USER_OBJECT_DESTROYED));
    return Entry->Object;
}

/* A destroyed object that is still referenced keeps its handle entry; its owner may be gone already */
PVOID
NTAPI
W32kFindDestroyedUserObject(
    _In_opt_ HANDLE Handle,
    _In_ W32K_USER_TYPE Type)
{
    PW32K_USER_ENTRY Entry;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());
    ASSERT(Type > W32kUserFree);
    ASSERT(Type < W32kUserTypeCount);

    Index = W32K_USER_HANDLE_INDEX(Handle);
    if (Index == 0 || Index >= W32kUserUsed)
        return NULL;
    Entry = &W32kUserEntries[Index];
    if (Entry->Type != (UCHAR)Type || !(Entry->Flags & W32K_USER_ENTRY_DESTROYED))
        return NULL;
    if (!W32kUserUniqueMatches(W32K_USER_HANDLE_UNIQUE(Handle), Entry->Unique))
        return NULL;

    ASSERT(Entry->Object != NULL);
    ASSERT(Entry->Object->References > 0);
    ASSERT(Entry->Object->Flags & W32K_USER_OBJECT_DESTROYED);
    return Entry->Object;
}

NTSTATUS
NTAPI
W32kQueryUserHandleOwner(
    _In_opt_ HANDLE Handle,
    _Out_ PHANDLE FullHandle,
    _Out_ PEPROCESS *OwnerProcess)
{
    PW32K_USER_ENTRY Entry;
    PEPROCESS Process;

    PAGED_CODE();
    ASSERT(FullHandle != NULL);
    ASSERT(OwnerProcess != NULL);

    *FullHandle = NULL;
    *OwnerProcess = NULL;

    Entry = W32kLookupUserEntry(Handle);
    if (Entry == NULL)
        return STATUS_INVALID_HANDLE;
    Process = W32kUserEntryOwnerProcess(Entry);
    if (!W32kIsUserObjectAccessible(Entry->Object->Handle, Process, FALSE))
        return STATUS_INVALID_HANDLE;

    *FullHandle = Entry->Object->Handle;
    *OwnerProcess = Process;
    return STATUS_SUCCESS;
}

VOID
NTAPI
W32kReferenceUserObject(
    _In_ PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;
    LONG References;

    ASSERT(W32kIsUserLocked());
    ASSERT(Header != NULL);

    References = InterlockedIncrement(&Header->References);
    ASSERT(References > 1);
}

VOID
NTAPI
W32kDereferenceUserObject(
    _In_ PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;
    LONG References;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Header != NULL);

    References = InterlockedDecrement(&Header->References);
    ASSERT(References >= 0);
    if (References != 0)
        return;

    ASSERT(Header->Flags & W32K_USER_OBJECT_DESTROYED);
    Index = W32K_USER_HANDLE_INDEX(Header->Handle);
    ASSERT(W32kUserEntries[Index].Object == Header);
    if (W32kUserCleanups[W32kUserEntries[Index].Type] != NULL)
        W32kUserCleanups[W32kUserEntries[Index].Type](Header);
    ASSERT(Header->References == 0);
    W32kFreeUserEntry(Index);
    ExFreePoolWithTag(Header, W32K_TAG_USER);
}

VOID
NTAPI
W32kRegisterUserCleanup(
    _In_ W32K_USER_TYPE Type,
    _In_ PW32K_USER_CLEANUP Cleanup)
{
    PAGED_CODE();
    ASSERT(Type > W32kUserFree);
    ASSERT(Type < W32kUserTypeCount);
    ASSERT(Cleanup != NULL);
    /* Every session registers the same routine of the one image */
    ASSERT(W32kUserCleanups[Type] == NULL || W32kUserCleanups[Type] == Cleanup);

    W32kUserCleanups[Type] = Cleanup;
}

VOID
NTAPI
W32kDestroyUserObject(
    _In_ PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;
    PW32K_USER_ENTRY Entry;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Header != NULL);

    if (Header->Flags & W32K_USER_OBJECT_DESTROYED)
        return;

    Index = W32K_USER_HANDLE_INDEX(Header->Handle);
    ASSERT(Index != 0);
    ASSERT(Index < W32kUserUsed);
    Entry = &W32kUserEntries[Index];
    ASSERT(Entry->Object == Header);
    ASSERT(!(Entry->Flags & W32K_USER_ENTRY_DESTROYED));

    W32kUncountUserObject((W32K_USER_TYPE)Entry->Type, Header->Owner);
    Entry->Flags |= W32K_USER_ENTRY_DESTROYED;
    Header->Flags |= W32K_USER_OBJECT_DESTROYED;
    W32kPublishUserEntry(Index);
    W32kDereferenceUserObject(Header);
}

VOID
NTAPI
W32kDisownUserObject(
    _In_ PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Header != NULL);
    ASSERT(!(Header->Flags & W32K_USER_OBJECT_DESTROYED));

    Index = W32K_USER_HANDLE_INDEX(Header->Handle);
    ASSERT(Index != 0);
    ASSERT(Index < W32kUserUsed);
    ASSERT(W32kUserEntries[Index].Object == Header);
    ASSERT(!W32kIsThreadOwnedType((W32K_USER_TYPE)W32kUserEntries[Index].Type));

    W32kUncountUserObject((W32K_USER_TYPE)W32kUserEntries[Index].Type, Header->Owner);
    Header->Owner = NULL;
    W32kUserShared->Handles[Index].OwnerThreadId = 0;
    W32kUserShared->Handles[Index].OwnerProcessId = 0;
}

ULONG
NTAPI
W32kCountUserObjects(
    _In_opt_ PEPROCESS Process)
{
    PW32K_USER_ENTRY Entry;
    PW32K_PROCESS W32Process;
    PVOID Owner;
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    for (Index = 1; Index < W32kUserUsed; Index++)
    {
        Entry = &W32kUserEntries[Index];
        if (Entry->Type == W32kUserFree || (Entry->Flags & W32K_USER_ENTRY_DESTROYED))
            continue;
        if (Process == NULL)
        {
            Count++;
            continue;
        }
        Owner = Entry->Object->Owner;
        if (Owner == NULL)
            continue;
        W32Process = W32kUserOwnerProcess((W32K_USER_TYPE)Entry->Type, Owner);
        if (W32Process != NULL && W32Process->Process == Process)
            Count++;
    }
    ASSERT(Count <= W32kUserLive);
    ASSERT(Process == NULL || PsGetProcessWin32Process(Process) == NULL ||
           Count == ((PW32K_PROCESS)PsGetProcessWin32Process(Process))->UserObjects);
    return Count;
}

VOID
W32kDestroyProcessUserObjects(
    _In_ PVOID Owner)
{
    PW32K_USER_ENTRY Entry;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Owner != NULL);

    for (Index = 1; Index < W32kUserUsed; Index++)
    {
        Entry = &W32kUserEntries[Index];
        if (Entry->Type == W32kUserFree || (Entry->Flags & W32K_USER_ENTRY_DESTROYED))
            continue;

        if (Entry->Object->Owner == Owner)
            W32kDestroyUserObject(Entry->Object);
    }
}

PW32K_USER_SYSTEM_INFO
W32kGetSharedSystemInfo(VOID)
{
    return W32kUserShared != NULL ? &W32kUserShared->System : NULL;
}

VOID
NTAPI
W32kMarkConsoleWindow(
    _In_ PW32K_USER_OBJECT Object)
{
    ULONG Index = W32K_USER_HANDLE_INDEX(Object->Handle);

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < W32kUserUsed);
    ASSERT(W32kUserShared->Handles[Index].Type == W32kUserWindow);

    W32kUserShared->Handles[Index].Flags |= W32K_USER_HANDLE_CONSOLE_OWNER;
}

/* FIXME: the argument shape stands in until measured */
BOOL
NTAPI
NtUserValidateHandleSecure(
    _In_opt_ HANDLE Handle)
{
    PW32K_USER_ENTRY Entry;
    BOOL Valid;

    PAGED_CODE();

    W32kEnterUserShared();
    Entry = W32kLookupUserEntry(Handle);
    Valid = Entry != NULL &&
            W32kIsUserObjectAccessible(Entry->Object->Handle, W32kUserEntryOwnerProcess(Entry), TRUE);
    W32kLeaveUser();
    return Valid;
}
