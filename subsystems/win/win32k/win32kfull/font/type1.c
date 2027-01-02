/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Type 1 fonts: the metrics and the outlines file are one counted resource, and no text is drawn with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"

#define W32K_TAG_TYPE1 '1K3W'

typedef struct _W32K_TYPE1_FONT
{
    LIST_ENTRY Link;
    ULONG References;
    DWORD Flags;
    /* The process of a private resource, else NULL */
    HANDLE ProcessId;
    ULONG Size;
    WCHAR Paths[ANYSIZE_ARRAY];
} W32K_TYPE1_FONT, *PW32K_TYPE1_FONT;

typedef struct _W32K_TYPE1_SESSION
{
    ULONG_PTR Lock;
    LIST_ENTRY Fonts;
} W32K_TYPE1_SESSION, *PW32K_TYPE1_SESSION;

static
VOID
NTAPI
W32kInitializeType1Session(
    _Inout_ PVOID Part)
{
    PW32K_TYPE1_SESSION Session = Part;

    ExInitializePushLock(&Session->Lock);
    InitializeListHead(&Session->Fonts);
}

W32K_DEFINE_SESSION_PART(W32kType1Session, W32K_TYPE1_SESSION, W32kInitializeType1Session);

#define W32kType1State() W32K_FULL_SESSION(W32kType1Session, W32K_TYPE1_SESSION)

/* Two strings, each with its terminating NUL, fill the buffer */
static
BOOLEAN
W32kAreType1Paths(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size)
{
    ULONG First = 0;

    while (First < Size && Paths[First] != UNICODE_NULL)
        First++;
    return First != 0 && First + 2 < Size && Paths[Size - 1] == UNICODE_NULL &&
           wcslen(&Paths[First + 1]) == Size - First - 2;
}

static
PW32K_TYPE1_FONT
W32kFindType1FontLocked(
    _In_ PW32K_TYPE1_SESSION Session,
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size,
    _In_ DWORD Flags,
    _In_opt_ HANDLE ProcessId)
{
    UNICODE_STRING Wanted;
    UNICODE_STRING Name;
    PW32K_TYPE1_FONT Font;
    PLIST_ENTRY Entry;

    ASSERT(Size <= UNICODE_STRING_MAX_CHARS);

    Wanted.Buffer = (PWSTR)Paths;
    Wanted.Length = Wanted.MaximumLength = (USHORT)(Size * sizeof(WCHAR));
    for (Entry = Session->Fonts.Flink; Entry != &Session->Fonts; Entry = Entry->Flink)
    {
        Font = CONTAINING_RECORD(Entry, W32K_TYPE1_FONT, Link);
        ASSERT(Font->References != 0);
        if (Font->Size != Size || Font->Flags != Flags || Font->ProcessId != ProcessId)
            continue;
        Name.Buffer = Font->Paths;
        Name.Length = Name.MaximumLength = (USHORT)(Size * sizeof(WCHAR));
        if (RtlEqualUnicodeString(&Name, &Wanted, TRUE))
            return Font;
    }
    return NULL;
}

BOOLEAN
W32kAddType1Font(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size,
    _In_ DWORD Flags)
{
    PW32K_TYPE1_SESSION Session = W32kType1State();
    HANDLE ProcessId = (Flags & FR_PRIVATE) ? PsGetCurrentProcessId() : NULL;
    PW32K_TYPE1_FONT Font;
    BOOLEAN Added = FALSE;

    PAGED_CODE();

    if (Size > UNICODE_STRING_MAX_CHARS || !W32kAreType1Paths(Paths, Size))
        return FALSE;
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Session->Lock, 0);
    Font = W32kFindType1FontLocked(Session, Paths, Size, Flags, ProcessId);
    if (Font != NULL)
    {
        Added = Font->References != MAXULONG;
        if (Added)
            Font->References++;
    }
    else
    {
        Font = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_TYPE1_FONT, Paths) + Size * sizeof(WCHAR), W32K_TAG_TYPE1);
        if (Font != NULL)
        {
            Font->References = 1;
            Font->Flags = Flags;
            Font->ProcessId = ProcessId;
            Font->Size = Size;
            RtlCopyMemory(Font->Paths, Paths, Size * sizeof(WCHAR));
            InsertTailList(&Session->Fonts, &Font->Link);
            Added = TRUE;
        }
    }
    ExReleasePushLockExclusiveEx(&Session->Lock, 0);
    KeLeaveCriticalRegion();
    return Added;
}

BOOLEAN
W32kRemoveType1Font(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size,
    _In_ DWORD Flags)
{
    PW32K_TYPE1_SESSION Session = W32kType1State();
    HANDLE ProcessId = (Flags & FR_PRIVATE) ? PsGetCurrentProcessId() : NULL;
    PW32K_TYPE1_FONT Font;

    PAGED_CODE();

    if (Size > UNICODE_STRING_MAX_CHARS || !W32kAreType1Paths(Paths, Size))
        return FALSE;
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Session->Lock, 0);
    Font = W32kFindType1FontLocked(Session, Paths, Size, Flags, ProcessId);
    if (Font != NULL && --Font->References == 0)
    {
        RemoveEntryList(&Font->Link);
        ExFreePoolWithTag(Font, W32K_TAG_TYPE1);
    }
    ExReleasePushLockExclusiveEx(&Session->Lock, 0);
    KeLeaveCriticalRegion();
    return Font != NULL;
}

VOID
W32kRemoveProcessType1Fonts(
    _In_ HANDLE ProcessId)
{
    PW32K_TYPE1_SESSION Session = W32kType1State();
    PW32K_TYPE1_FONT Font;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(ProcessId != NULL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&Session->Lock, 0);
    for (Entry = Session->Fonts.Flink; Entry != &Session->Fonts; Entry = Next)
    {
        Next = Entry->Flink;
        Font = CONTAINING_RECORD(Entry, W32K_TYPE1_FONT, Link);
        if (Font->ProcessId != ProcessId)
            continue;
        RemoveEntryList(&Font->Link);
        ExFreePoolWithTag(Font, W32K_TAG_TYPE1);
    }
    ExReleasePushLockExclusiveEx(&Session->Lock, 0);
    KeLeaveCriticalRegion();
}
