/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Low box numbers, and the handles the tokens of a logon session keep open together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

/* TODO: the numbers are on one list, so HashEntry stays zero */
typedef struct _SEP_LOWBOX_NUMBER
{
    LIST_ENTRY Link;
    ULONG SessionId;
    SEP_LOWBOX_NUMBER_ENTRY Entry;
} SEP_LOWBOX_NUMBER, *PSEP_LOWBOX_NUMBER;

static LIST_ENTRY SepLowboxNumbers = {&SepLowboxNumbers, &SepLowboxNumbers};
static EX_PUSH_LOCK SepLowboxNumberLock;

static
VOID
SepLockPush(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(Lock);
}

static
VOID
SepUnlockPush(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    ExReleasePushLockExclusive(Lock);
    KeLeaveCriticalRegion();
}

static
BOOLEAN
SepLowboxNumberTaken(
    _In_ ULONG SessionId,
    _In_ ULONG Number)
{
    PSEP_LOWBOX_NUMBER Item;
    PLIST_ENTRY Link;

    for (Link = SepLowboxNumbers.Flink; Link != &SepLowboxNumbers; Link = Link->Flink)
    {
        Item = CONTAINING_RECORD(Link, SEP_LOWBOX_NUMBER, Link);
        if (Item->SessionId == SessionId && Item->Entry.LowboxNumber == Number) return TRUE;
    }

    return FALSE;
}

/* A package has one number in a session, the lowest that was free when its first token there was made */
NTSTATUS
SepReferenceLowboxNumber(
    _In_ ULONG SessionId,
    _In_ PSID Package,
    _Out_ PSEP_LOWBOX_NUMBER_ENTRY *Entry)
{
    ULONG Length = RtlLengthSid(Package);
    PSEP_LOWBOX_NUMBER Item;
    PLIST_ENTRY Link;

    PAGED_CODE();

    *Entry = NULL;
    SepLockPush(&SepLowboxNumberLock);

    for (Link = SepLowboxNumbers.Flink; Link != &SepLowboxNumbers; Link = Link->Flink)
    {
        Item = CONTAINING_RECORD(Link, SEP_LOWBOX_NUMBER, Link);
        if (Item->SessionId != SessionId || !RtlEqualSid(Item->Entry.PackageSid, Package)) continue;

        ASSERT(Item->Entry.ReferenceCount > 0);
        Item->Entry.ReferenceCount++;
        *Entry = &Item->Entry;
        break;
    }

    if (*Entry == NULL)
    {
        Item = ExAllocatePoolWithTag(PagedPool, sizeof(*Item) + Length, TAG_SE);
        if (Item != NULL)
        {
            RtlZeroMemory(Item, sizeof(*Item));
            Item->SessionId = SessionId;
            Item->Entry.ReferenceCount = 1;
            Item->Entry.PackageSid = Item + 1;
            RtlCopyMemory(Item->Entry.PackageSid, Package, Length);
            for (Item->Entry.LowboxNumber = 1; SepLowboxNumberTaken(SessionId, Item->Entry.LowboxNumber);)
                Item->Entry.LowboxNumber++;
            InsertTailList(&SepLowboxNumbers, &Item->Link);
            *Entry = &Item->Entry;
        }
    }

    SepUnlockPush(&SepLowboxNumberLock);
    return (*Entry != NULL) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

VOID
SepShareLowboxNumber(
    _Inout_ PSEP_LOWBOX_NUMBER_ENTRY Entry)
{
    PAGED_CODE();

    SepLockPush(&SepLowboxNumberLock);
    ASSERT(Entry->ReferenceCount > 0);
    Entry->ReferenceCount++;
    SepUnlockPush(&SepLowboxNumberLock);
}

VOID
SepDereferenceLowboxNumber(
    _Inout_ PSEP_LOWBOX_NUMBER_ENTRY Entry)
{
    PSEP_LOWBOX_NUMBER Item = CONTAINING_RECORD(Entry, SEP_LOWBOX_NUMBER, Entry);
    BOOLEAN Last;

    PAGED_CODE();

    SepLockPush(&SepLowboxNumberLock);
    ASSERT(Entry->ReferenceCount > 0);
    Last = --Entry->ReferenceCount == 0;
    if (Last) RemoveEntryList(&Item->Link);
    SepUnlockPush(&SepLowboxNumberLock);

    if (Last) ExFreePoolWithTag(Item, TAG_SE);
}

static
ULONG
SepCachedHandlesSignature(
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Descriptor)
{
    ULONG Signature = 0;
    ULONG i;

    if (Descriptor->DescriptorType == SepCachedHandlesEntryBnoIsolation)
    {
        RtlHashUnicodeString(&Descriptor->IsolationPrefix, TRUE, HASH_STRING_ALGORITHM_X65599, &Signature);
        return Signature;
    }

    for (i = 0; i < *RtlSubAuthorityCountSid(Descriptor->PackageSid); i++)
        Signature = Signature * 31 + *RtlSubAuthoritySid(Descriptor->PackageSid, i);

    return Signature;
}

static
BOOLEAN
SepSameCachedHandles(
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *First,
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Second)
{
    if (First->DescriptorType != Second->DescriptorType) return FALSE;

    if (First->DescriptorType == SepCachedHandlesEntryBnoIsolation)
        return RtlEqualUnicodeString(&First->IsolationPrefix, &Second->IsolationPrefix, TRUE);

    return RtlEqualSid(First->PackageSid, Second->PackageSid);
}

static
PSEP_CACHED_HANDLES_ENTRY
SepFindCachedHandles(
    _In_ PRTL_DYNAMIC_HASH_TABLE Table,
    _In_ ULONG Signature,
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Descriptor)
{
    RTL_DYNAMIC_HASH_TABLE_CONTEXT Context;
    PRTL_DYNAMIC_HASH_TABLE_ENTRY Link;
    PSEP_CACHED_HANDLES_ENTRY Entry;

    for (Link = RtlLookupEntryHashTable(Table, Signature, &Context);
         Link != NULL;
         Link = RtlGetNextEntryHashTable(Table, &Context))
    {
        Entry = CONTAINING_RECORD(Link, SEP_CACHED_HANDLES_ENTRY, HashEntry);
        if (SepSameCachedHandles(&Entry->EntryDescriptor, Descriptor)) return Entry;
    }

    return NULL;
}

static
PSEP_CACHED_HANDLES_ENTRY
SepMakeCachedHandles(
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Descriptor)
{
    BOOLEAN Isolation = Descriptor->DescriptorType == SepCachedHandlesEntryBnoIsolation;
    ULONG Length = Isolation ? Descriptor->IsolationPrefix.Length + sizeof(UNICODE_NULL) : RtlLengthSid(Descriptor->PackageSid);
    PSEP_CACHED_HANDLES_ENTRY Entry;

    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry) + Length, TAG_SE);
    if (Entry == NULL) return NULL;

    RtlZeroMemory(Entry, sizeof(*Entry) + Length);
    Entry->ReferenceCount = 1;
    Entry->EntryDescriptor.DescriptorType = Descriptor->DescriptorType;

    if (Isolation)
    {
        Entry->EntryDescriptor.IsolationPrefix.Buffer = (PWCH)(Entry + 1);
        Entry->EntryDescriptor.IsolationPrefix.Length = Descriptor->IsolationPrefix.Length;
        Entry->EntryDescriptor.IsolationPrefix.MaximumLength = (USHORT)Length;
        RtlCopyMemory(Entry + 1, Descriptor->IsolationPrefix.Buffer, Descriptor->IsolationPrefix.Length);
    }
    else
    {
        Entry->EntryDescriptor.PackageSid = Entry + 1;
        RtlCopyMemory(Entry + 1, Descriptor->PackageSid, Length);
    }

    return Entry;
}

static
VOID
SepCloseCachedHandles(
    _In_ ULONG HandleCount,
    _In_reads_opt_(HandleCount) PHANDLE Handles)
{
    ULONG i;

    ASSERT(HandleCount == 0 || Handles != NULL);

    for (i = 0; i < HandleCount; i++)
        ObCloseHandle(Handles[i], KernelMode);

    if (Handles != NULL) ExFreePoolWithTag(Handles, TAG_SE);
}

static
BOOLEAN
SepPathIsBelow(
    _In_ PCUNICODE_STRING Path,
    _In_ PCUNICODE_STRING Root)
{
    return RtlPrefixUnicodeString(Root, Path, TRUE) &&
           (Path->Length == Root->Length || Path->Buffer[Root->Length / sizeof(WCHAR)] == OBJ_NAME_PATH_SEPARATOR);
}

/* The prefix's own directory in the session's BaseNamedObjects, a link in that directory, or a link with the prefix's name */
static
NTSTATUS
SepCheckIsolationObject(
    _In_ PVOID Object,
    _In_ PCUNICODE_STRING Prefix,
    _In_ ULONG SessionId)
{
    BOOLEAN IsLink = ObGetObjectType(Object) == ObpSymbolicLinkObjectType;
    WCHAR RootBuffer[sizeof("\\Sessions\\4294967295\\BaseNamedObjects")];
    POBJECT_NAME_INFORMATION Information;
    UNICODE_STRING Root, Path, Last;
    ULONG Length = 0;
    ULONG Levels;
    NTSTATUS Status;

    if (!IsLink && ObGetObjectType(Object) != ObpDirectoryObjectType) return STATUS_INVALID_PARAMETER;

    if (SessionId == 0)
        RtlStringCbCopyW(RootBuffer, sizeof(RootBuffer), L"\\BaseNamedObjects");
    else
        RtlStringCbPrintfW(RootBuffer, sizeof(RootBuffer), L"\\Sessions\\%lu\\BaseNamedObjects", SessionId);
    RtlInitUnicodeString(&Root, RootBuffer);

    ObQueryNameString(Object, NULL, 0, &Length);
    if (Length <= sizeof(*Information)) return STATUS_INVALID_PARAMETER;

    Information = ExAllocatePoolWithTag(PagedPool, Length, TAG_SE);
    if (Information == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObQueryNameString(Object, Information, Length, &Length);
    if (NT_SUCCESS(Status))
    {
        Status = STATUS_INVALID_PARAMETER;
        Path = Information->Name;

        for (Levels = IsLink ? 2 : 1; Levels != 0 && SepPathIsBelow(&Path, &Root); Levels--)
        {
            Last = Path;
            while (Path.Buffer[Path.Length / sizeof(WCHAR) - 1] != OBJ_NAME_PATH_SEPARATOR) Path.Length -= sizeof(WCHAR);
            Last.Buffer += Path.Length / sizeof(WCHAR);
            Last.Length -= Path.Length;
            Path.Length -= sizeof(WCHAR);

            if (RtlEqualUnicodeString(&Last, Prefix, TRUE))
            {
                Status = STATUS_SUCCESS;
                break;
            }
        }
    }

    ExFreePoolWithTag(Information, TAG_SE);
    return Status;
}

/* FIXME: Windows 11 takes only the package's own directory for a low box, every other object is STATUS_INVALID_PARAMETER */
static
NTSTATUS
SepOpenCachedHandles(
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Descriptor,
    _In_ ULONG SessionId,
    _In_ ULONG HandleCount,
    _In_reads_(HandleCount) const HANDLE *Handles,
    _In_ KPROCESSOR_MODE HandleMode,
    _Out_ PHANDLE *Opened)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PHANDLE Copies;
    PVOID Object;
    ULONG i;

    *Opened = NULL;
    if (HandleCount == 0) return STATUS_SUCCESS;
    if (HandleCount > MAXULONG / sizeof(HANDLE)) return STATUS_INVALID_PARAMETER;

    Copies = ExAllocatePoolWithTag(PagedPool, HandleCount * sizeof(HANDLE), TAG_SE);
    if (Copies == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    for (i = 0; i < HandleCount; i++)
    {
        Status = ObReferenceObjectByHandle(Handles[i], 0, NULL, HandleMode, &Object, NULL);
        if (!NT_SUCCESS(Status)) break;

        if (Descriptor->DescriptorType == SepCachedHandlesEntryBnoIsolation)
            Status = SepCheckIsolationObject(Object, &Descriptor->IsolationPrefix, SessionId);

        if (NT_SUCCESS(Status))
            Status = ObOpenObjectByPointer(Object, OBJ_KERNEL_HANDLE, NULL, 0, NULL, KernelMode, &Copies[i]);
        ObDereferenceObject(Object);
        if (!NT_SUCCESS(Status)) break;
    }

    if (!NT_SUCCESS(Status))
    {
        SepCloseCachedHandles(i, Copies);
        return Status;
    }

    *Opened = Copies;
    return STATUS_SUCCESS;
}

/* An entry keeps the first handles any of its tokens came with; later ones are checked and closed again */
NTSTATUS
SepReferenceCachedHandles(
    _Inout_ PSEP_LOGON_SESSION_REFERENCES Session,
    _In_ const SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR *Descriptor,
    _In_ ULONG SessionId,
    _In_ ULONG HandleCount,
    _In_reads_opt_(HandleCount) const HANDLE *Handles,
    _In_ KPROCESSOR_MODE HandleMode,
    _Out_ PSEP_CACHED_HANDLES_ENTRY *Entry)
{
    PSEP_CACHED_HANDLES_TABLE Table = &Session->CachedHandlesTable;
    ULONG Signature = SepCachedHandlesSignature(Descriptor);
    PSEP_CACHED_HANDLES_ENTRY Found = NULL;
    PHANDLE Opened;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(HandleCount == 0 || Handles != NULL);

    *Entry = NULL;

    Status = SepOpenCachedHandles(Descriptor, SessionId, HandleCount, Handles, HandleMode, &Opened);
    if (!NT_SUCCESS(Status)) return Status;

    SepLockPush(&Table->Lock);

    if (Table->HashTable != NULL || RtlCreateHashTable(&Table->HashTable, 0, 0))
    {
        Found = SepFindCachedHandles(Table->HashTable, Signature, Descriptor);
        if (Found != NULL)
        {
            ASSERT(Found->ReferenceCount > 0);
            Found->ReferenceCount++;
        }
        else
        {
            Found = SepMakeCachedHandles(Descriptor);
            if (Found != NULL) RtlInsertEntryHashTable(Table->HashTable, &Found->HashEntry, Signature, NULL);
        }
    }

    if (Found != NULL && Found->HandleCount == 0 && HandleCount != 0)
    {
        ASSERT(Found->Handles == NULL);
        Found->Handles = Opened;
        Found->HandleCount = HandleCount;
        Opened = NULL;
        HandleCount = 0;
    }

    SepUnlockPush(&Table->Lock);

    SepCloseCachedHandles(HandleCount, Opened);

    if (Found == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    *Entry = Found;
    return STATUS_SUCCESS;
}

VOID
SepShareCachedHandles(
    _Inout_ PSEP_LOGON_SESSION_REFERENCES Session,
    _Inout_ PSEP_CACHED_HANDLES_ENTRY Entry)
{
    PAGED_CODE();

    SepLockPush(&Session->CachedHandlesTable.Lock);
    ASSERT(Entry->ReferenceCount > 0);
    Entry->ReferenceCount++;
    SepUnlockPush(&Session->CachedHandlesTable.Lock);
}

VOID
SepDereferenceCachedHandles(
    _Inout_ PSEP_LOGON_SESSION_REFERENCES Session,
    _Inout_ PSEP_CACHED_HANDLES_ENTRY Entry)
{
    PSEP_CACHED_HANDLES_TABLE Table = &Session->CachedHandlesTable;
    BOOLEAN Last;

    PAGED_CODE();
    ASSERT(Table->HashTable != NULL);

    SepLockPush(&Table->Lock);
    ASSERT(Entry->ReferenceCount > 0);
    Last = --Entry->ReferenceCount == 0;
    if (Last) RtlRemoveEntryHashTable(Table->HashTable, &Entry->HashEntry, NULL);
    SepUnlockPush(&Table->Lock);

    if (!Last) return;

    SepCloseCachedHandles(Entry->HandleCount, Entry->Handles);
    ExFreePoolWithTag(Entry, TAG_SE);
}

NTSTATUS
SepSetTokenBnoIsolation(
    _Inout_ PTOKEN Token,
    _In_ PCUNICODE_STRING Prefix,
    _In_ ULONG HandleCount,
    _In_reads_(HandleCount) const HANDLE *Handles,
    _In_ KPROCESSOR_MODE HandleMode)
{
    SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR Descriptor = {SepCachedHandlesEntryBnoIsolation};
    PSEP_CACHED_HANDLES_ENTRY New;
    PSEP_CACHED_HANDLES_ENTRY Old;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(HandleCount != 0);
    ASSERT(Prefix->Length != 0);
    ASSERT(Token->LogonSession != NULL);

    Descriptor.IsolationPrefix = *Prefix;
    Status = SepReferenceCachedHandles(Token->LogonSession, &Descriptor, Token->SessionId, HandleCount, Handles, HandleMode, &New);
    if (!NT_SUCCESS(Status)) return Status;

    SepAcquireTokenLockExclusive(Token);
    Old = Token->BnoIsolationHandlesEntry;
    Token->BnoIsolationHandlesEntry = New;
    ExAllocateLocallyUniqueId(&Token->ModifiedId);
    SepReleaseTokenLock(Token);

    if (Old != NULL) SepDereferenceCachedHandles(Token->LogonSession, Old);

    return STATUS_SUCCESS;
}

/* Every token of the session is gone, and with them every entry */
VOID
SepDeleteCachedHandlesTable(
    _Inout_ PSEP_CACHED_HANDLES_TABLE Table)
{
    PAGED_CODE();

    if (Table->HashTable == NULL) return;

    ASSERT(Table->HashTable->NumEntries == 0);
    RtlDeleteHashTable(Table->HashTable);
    Table->HashTable = NULL;
}
