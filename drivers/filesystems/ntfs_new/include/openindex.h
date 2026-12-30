/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Index named descendants and file ID opens for rename
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _NTFS_OPEN_PARENT
{
    LIST_ENTRY Entry;
    ULONGLONG Reference;
    SIZE_T Users;
    struct _NTFS_OPEN_PARENT *Parent;
} NTFS_OPEN_PARENT, *PNTFS_OPEN_PARENT;

/* Metadata first, OpenLinkMutex only for shared holders, never nest a stream stripe. */
static inline
VOID
NtfsAssertOpenIndexLocked(_In_ PVolumeContextBlock VolCB)
{
    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource) ||
           VolCB->OpenLinkMutex.Owner == KeGetCurrentThread());
}

static inline
VOID
NtfsReleaseOpenParent(_In_opt_ PNTFS_OPEN_PARENT Node)
{
    while (Node)
    {
        PNTFS_OPEN_PARENT Parent = Node->Parent;

        ASSERT(Node->Users != 0);
        if (--Node->Users)
            break;
        RemoveEntryList(&Node->Entry);
        ExFreePoolWithTag(Node, TAG_NTFS);
        Node = Parent;
    }
}

static inline
VOID
NtfsSetOpenParent(_In_ PNTFS_NATIVE_LCB Lcb, _In_opt_ PNTFS_OPEN_PARENT Parent)
{
    PNTFS_LCB_ENTRY Link = CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb);

    NtfsReleaseOpenParent(Link->OpenParent);
    Link->OpenParent = Parent;
}

static inline
VOID
NtfsCleanupOpenLink(_In_ PVolumeContextBlock VolCB, _In_ PNTFS_NATIVE_LCB Lcb)
{
    NtfsAssertOpenIndexLocked(VolCB);
    ASSERT(Lcb->CleanupCount != 0);
    if (!--Lcb->CleanupCount)
        NtfsSetOpenParent(Lcb, NULL);
}

static inline
VOID
NtfsIndexIdOpen(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB, _In_ BOOLEAN Insert)
{
    PNTFS_NATIVE_CCB Ccb = &FileCB->NativeCcb;

    NtfsAssertOpenIndexLocked(VolCB);
    ASSERT(!Ccb->Lcb);
    if (!(FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID))
        return;
    if (Insert)
    {
        ASSERT(!Ccb->LcbEntry.Flink);
        InsertTailList(&VolCB->IdOpens, &Ccb->LcbEntry);
    }
    else
    {
        ASSERT(Ccb->LcbEntry.Flink != NULL);
        RemoveEntryList(&Ccb->LcbEntry);
        Ccb->LcbEntry.Flink = Ccb->LcbEntry.Blink = NULL;
    }
}

VOID
NtfsForgetOpenParent(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Reference);

NTSTATUS
NtfsReferenceOpenParent(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG Reference,
                        _Outptr_result_maybenull_ PNTFS_OPEN_PARENT *Result);

NTSTATUS
NtfsGetIdRenamePrefix(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _Out_ PUNICODE_STRING Prefix);

ULONG
NtfsIdPrefixLength(_In_ PCUNICODE_STRING Name, _In_ PCUNICODE_STRING Prefix);

SIZE_T
NtfsCollectOpenByIdBelow(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB,
                         _In_ PCUNICODE_STRING Prefix,
                         _Out_writes_opt_(Capacity) PFileContextBlock *Files,
                         _In_ SIZE_T Capacity);
