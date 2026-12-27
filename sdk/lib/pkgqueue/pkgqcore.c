/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scheduler of the download queue and the install queue
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

static BOOLEAN
PkgqCoreInstallsLast(
    _In_ const PKGQ_CORE *Core,
    _In_ ULONG Index)
{
    return Core->Flags && (Core->Flags[Index] & PKGQ_ITEM_INSTALL_LAST);
}

VOID
PkgqCoreInit(
    _Out_ PPKGQ_CORE Core,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const ULONG *Flags,
    _Out_writes_(Count) PKGQ_STATE *States,
    _Out_writes_(Count) PULONG ReadyStorage,
    _Out_writes_opt_(Count) PULONG RequiresStorage)
{
    ULONG Index;

    assert(Core != NULL);
    assert(Count == 0 || States != NULL);
    assert(Count == 0 || ReadyStorage != NULL);

    Core->Count = Count;
    Core->NextDownload = 0;
    Core->ReadyCount = 0;
    Core->Downloading = 0;
    Core->Installing = FALSE;
    Core->Cancelled = FALSE;
    Core->Flags = Flags;
    Core->States = States;
    Core->Ready = ReadyStorage;
    Core->Requires = RequiresStorage;
    for (Index = 0; Index < Count; Index++)
    {
        States[Index] = PkgqQueued;
        if (RequiresStorage)
            RequiresStorage[Index] = PKGQ_NO_REQUIREMENT;
    }
}

BOOLEAN
PkgqCoreRequire(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ ULONG Required)
{
    ULONG Step, Hops;

    assert(Core->Requires != NULL);
    assert(Index < Core->Count);
    assert(Required < Core->Count);
    assert(Core->NextDownload == 0);
    assert(!Core->Cancelled);
    assert(Core->Requires[Index] == PKGQ_NO_REQUIREMENT);

    for (Step = Required, Hops = 0; Step != PKGQ_NO_REQUIREMENT; Step = Core->Requires[Step], Hops++)
    {
        assert(Step < Core->Count);
        assert(Hops < Core->Count);
        if (Step == Index)
            return FALSE;
    }
    Core->Requires[Index] = Required;
    return TRUE;
}

static BOOLEAN
PkgqCoreWaitsForRequirement(
    _In_ const PKGQ_CORE *Core,
    _In_ ULONG Index)
{
    ULONG Required;
    PKGQ_STATE State;

    if (!Core->Requires || Core->Requires[Index] == PKGQ_NO_REQUIREMENT)
        return FALSE;
    Required = Core->Requires[Index];
    assert(Required < Core->Count);
    assert(Required != Index);
    State = Core->States[Required];
    return State != PkgqInstalled && State != PkgqFailed && State != PkgqCancelled;
}

BOOLEAN
PkgqCoreDownloadsEnded(
    _In_ const PKGQ_CORE *Core)
{
    assert(Core->NextDownload <= Core->Count);
    assert(Core->Downloading <= PKGQ_DOWNLOAD_SLOTS);
    return Core->Downloading == 0 && (Core->Cancelled || Core->NextDownload == Core->Count);
}

BOOLEAN
PkgqCoreNextDownload(
    _Inout_ PPKGQ_CORE Core,
    _Out_ PULONG Index)
{
    assert(Core->NextDownload <= Core->Count);
    assert(Core->Downloading <= PKGQ_DOWNLOAD_SLOTS);

    if (Core->Cancelled || Core->Downloading == PKGQ_DOWNLOAD_SLOTS || Core->NextDownload == Core->Count)
        return FALSE;

    assert(Core->States[Core->NextDownload] == PkgqQueued);
    *Index = Core->NextDownload++;
    Core->States[*Index] = PkgqDownloading;
    Core->Downloading++;
    return TRUE;
}

VOID
PkgqCoreDownloadDone(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ BOOLEAN Succeeded)
{
    assert(Core->Downloading > 0 && Core->Downloading <= PKGQ_DOWNLOAD_SLOTS);
    assert(Index < Core->NextDownload);
    assert(Core->States[Index] == PkgqDownloading);
    assert(Core->ReadyCount < Core->Count);

    Core->Downloading--;
    if (!Succeeded)
    {
        Core->States[Index] = PkgqFailed;
        return;
    }
    if (Core->Cancelled)
    {
        Core->States[Index] = PkgqCancelled;
        return;
    }
    Core->States[Index] = PkgqDownloaded;
    Core->Ready[Core->ReadyCount++] = Index;
}

BOOLEAN
PkgqCoreNextInstall(
    _Inout_ PPKGQ_CORE Core,
    _Out_ PULONG Index)
{
    BOOLEAN DownloadsEnded = PkgqCoreDownloadsEnded(Core);
    ULONG Slot;

    if (Core->Cancelled || Core->Installing)
        return FALSE;

    for (Slot = 0; Slot < Core->ReadyCount; Slot++)
    {
        ULONG Candidate = Core->Ready[Slot];

        assert(Candidate < Core->Count);
        assert(Core->States[Candidate] == PkgqDownloaded);
        if (PkgqCoreInstallsLast(Core, Candidate) && !DownloadsEnded)
            continue;
        if (PkgqCoreWaitsForRequirement(Core, Candidate))
            continue;

        for (; Slot + 1 < Core->ReadyCount; Slot++)
            Core->Ready[Slot] = Core->Ready[Slot + 1];
        Core->ReadyCount--;
        *Index = Candidate;
        Core->States[Candidate] = PkgqInstalling;
        Core->Installing = TRUE;
        return TRUE;
    }
    return FALSE;
}

VOID
PkgqCoreInstallDone(
    _Inout_ PPKGQ_CORE Core,
    _In_ ULONG Index,
    _In_ BOOLEAN Succeeded)
{
    assert(Core->Installing);
    assert(Index < Core->Count);
    assert(Core->States[Index] == PkgqInstalling);

    Core->Installing = FALSE;
    Core->States[Index] = Succeeded ? PkgqInstalled : PkgqFailed;
}

VOID
PkgqCoreCancel(
    _Inout_ PPKGQ_CORE Core)
{
    ULONG Index;

    Core->Cancelled = TRUE;
    for (Index = Core->NextDownload; Index < Core->Count; Index++)
    {
        assert(Core->States[Index] == PkgqQueued);
        Core->States[Index] = PkgqCancelled;
    }
    Core->NextDownload = Core->Count;
    for (Index = 0; Index < Core->ReadyCount; Index++)
    {
        assert(Core->States[Core->Ready[Index]] == PkgqDownloaded);
        Core->States[Core->Ready[Index]] = PkgqCancelled;
    }
    Core->ReadyCount = 0;
}

BOOLEAN
PkgqCoreFinished(
    _In_ const PKGQ_CORE *Core)
{
    if (Core->Downloading != 0 || Core->Installing)
        return FALSE;
    if (Core->Cancelled)
        return TRUE;
    return Core->NextDownload == Core->Count && Core->ReadyCount == 0;
}
