/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RedirectSavedLink completes only a matching link whose recreation succeeds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/symlink.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

static int DeleteCalls, CreateCalls, CreateTargetCorrect;
static NTSTATUS DeleteStatus, CreateStatus;
static PVOID FreedName, FreedEntry;
static BOOLEAN NameFreed, EntryFreed;
static ULONG LiveAllocations;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block = calloc(1, NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
        LiveAllocations++;
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (P == FreedName)
        NameFreed = TRUE;
    if (P == FreedEntry)
        EntryFreed = TRUE;
    if (P)
        LiveAllocations--;
    free(P);
}

NTSTATUS NTAPI TestIoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    DeleteCalls++;
    return DeleteStatus;
}

NTSTATUS NTAPI TestIoCreateSymbolicLink2(PUNICODE_STRING SymbolicLinkName, PIO_SYMBOLIC_LINK_PARAMETERS Parameters)
{
    PUNICODE_STRING DeviceName = &Parameters->DeviceName;
    static WCHAR ExpectedTarget[] = L"\\Device\\TargetVolume";

    CreateCalls++;
    CreateTargetCorrect = DeviceName->Length == sizeof(ExpectedTarget) - sizeof(WCHAR) &&
                          memcmp(DeviceName->Buffer, ExpectedTarget, DeviceName->Length) == 0;
    return CreateStatus;
}

static PVOID TestAlloc(SIZE_T Size)
{
    return ExAllocatePoolWithTag(PagedPool, Size, 'AtnM');
}

static PSYMLINK_INFORMATION AddSavedLink(PSAVED_LINK_INFORMATION Saved, PCWSTR Text)
{
    PSYMLINK_INFORMATION Entry = TestAlloc(sizeof(*Entry));
    ULONG Chars = 0;
    SIZE_T Bytes;

    while (Text[Chars])
        Chars++;
    Bytes = (Chars + 1) * sizeof(WCHAR);

    Entry->Name.Buffer = TestAlloc(Bytes);
    memcpy(Entry->Name.Buffer, Text, Bytes);
    Entry->Name.Length = (USHORT)(Bytes - sizeof(WCHAR));
    Entry->Name.MaximumLength = (USHORT)Bytes;
    InsertTailList(&Saved->SymbolicLinksListHead, &Entry->SymbolicLinksListEntry);
    return Entry;
}

static VOID FreeRemaining(PSAVED_LINK_INFORMATION Saved)
{
    while (!IsListEmpty(&Saved->SymbolicLinksListHead))
    {
        PLIST_ENTRY Head = RemoveHeadList(&Saved->SymbolicLinksListHead);
        PSYMLINK_INFORMATION Entry = CONTAINING_RECORD(Head, SYMLINK_INFORMATION, SymbolicLinksListEntry);
        ExFreePoolWithTag(Entry->Name.Buffer, 'AtnM');
        ExFreePoolWithTag(Entry, 'AtnM');
    }
}

static VOID Reset(PSAVED_LINK_INFORMATION *Saved)
{
    *Saved = calloc(1, sizeof(**Saved));
    InitializeListHead(&(*Saved)->SymbolicLinksListHead);
    DeleteCalls = CreateCalls = CreateTargetCorrect = 0;
    DeleteStatus = CreateStatus = STATUS_SUCCESS;
    FreedName = FreedEntry = NULL;
    NameFreed = EntryFreed = FALSE;
    LiveAllocations = 0;
}

int main(void)
{
    static WCHAR DosX[] = L"\\DosDevices\\X:";
    static WCHAR Target[] = L"\\Device\\TargetVolume";
    UNICODE_STRING X = { sizeof(DosX) - sizeof(WCHAR), sizeof(DosX), DosX };
    UNICODE_STRING NewTarget = { sizeof(Target) - sizeof(WCHAR), sizeof(Target), Target };
    SAVED_LINK_INFORMATION *Saved;
    PSYMLINK_INFORMATION Entry;
    BOOLEAN Result;
    ULONG Before;

    /* A matching saved link is redirected and consumed only after recreation succeeds. */
    Reset(&Saved);
    Entry = AddSavedLink(Saved, L"\\DosDevices\\X:");
    FreedName = Entry->Name.Buffer;
    FreedEntry = Entry;
    Before = LiveAllocations;
    Result = RedirectSavedLink(Saved, &X, &NewTarget);
    HOST_CHECK_MSG(Result == TRUE && DeleteCalls == 1 && CreateCalls == 1 && CreateTargetCorrect,
                   "the matching link is not recreated for the new target");
    HOST_CHECK_MSG(IsListEmpty(&Saved->SymbolicLinksListHead) && NameFreed && EntryFreed &&
                   LiveAllocations + 2 == Before,
                   "the consumed saved link is not freed exactly once");
    FreeRemaining(Saved);
    free(Saved);

    /* A different saved link is not a redirection request for this name. */
    Reset(&Saved);
    AddSavedLink(Saved, L"\\DosDevices\\Y:");
    Result = RedirectSavedLink(Saved, &X, &NewTarget);
    HOST_CHECK_MSG(Result == FALSE && DeleteCalls == 0 && CreateCalls == 0 &&
                   !IsListEmpty(&Saved->SymbolicLinksListHead),
                   "a nonmatching saved link is consumed as the requested link");
    FreeRemaining(Saved);
    free(Saved);

    /* A delete failure does not make recreation impossible: creation proves the final state. */
    Reset(&Saved);
    AddSavedLink(Saved, L"\\DosDevices\\X:");
    DeleteStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Result = RedirectSavedLink(Saved, &X, &NewTarget);
    HOST_CHECK_MSG(Result == TRUE && DeleteCalls == 1 && CreateCalls == 1 && IsListEmpty(&Saved->SymbolicLinksListHead),
                   "a successful recreation is rejected only because delete reported object-not-found");
    FreeRemaining(Saved);
    free(Saved);

    /* A failed recreation is not completion and does not consume the saved entry. */
    Reset(&Saved);
    Entry = AddSavedLink(Saved, L"\\DosDevices\\X:");
    FreedName = Entry->Name.Buffer;
    FreedEntry = Entry;
    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    Before = LiveAllocations;
    Result = RedirectSavedLink(Saved, &X, &NewTarget);
    HOST_CHECK_MSG(Result == FALSE && DeleteCalls == 1 && CreateCalls == 1,
                   "a failed recreation is reported as a redirected link");
    HOST_CHECK_MSG(!IsListEmpty(&Saved->SymbolicLinksListHead) && !NameFreed && !EntryFreed && LiveAllocations == Before,
                   "a failed recreation frees or loses the saved entry");
    FreeRemaining(Saved);
    free(Saved);

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: RedirectSavedLink completes only a matching link whose recreation succeeds");
        return CheckResult;
    }
}
