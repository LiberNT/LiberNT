/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Palm rejection delay zones windows register for pen and touch input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_PALM 'lP3W'

typedef struct _W32K_PALM_ZONE
{
    LIST_ENTRY Link;
    DWORD Id;
    PW32K_WINDOW Window;
    RECT Zone;
    HANDLE Device;
    RECT Edge;
    INT Flags;
} W32K_PALM_ZONE, *PW32K_PALM_ZONE;

typedef struct _W32K_PALM_SESSION
{
    LIST_ENTRY Zones;
    DWORD NextId;
} W32K_PALM_SESSION;

static
VOID
NTAPI
W32kInitializePalmSession(
    _Inout_ PVOID Part)
{
    W32K_PALM_SESSION *Session = Part;

    InitializeListHead(&Session->Zones);
}

W32K_DEFINE_SESSION_PART(W32kPalmSession, W32K_PALM_SESSION, W32kInitializePalmSession);

#define W32kPalmSessionOf() W32K_FULL_SESSION(W32kPalmSession, W32K_PALM_SESSION)

VOID
W32kDestroyWindowPalmZones(
    _In_ PW32K_WINDOW Window)
{
    W32K_PALM_SESSION *Session = W32kPalmSessionOf();
    PW32K_PALM_ZONE Zone;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    Entry = Session->Zones.Flink;
    while (Entry != &Session->Zones)
    {
        Zone = CONTAINING_RECORD(Entry, W32K_PALM_ZONE, Link);
        Entry = Entry->Flink;
        if (Zone->Window != Window)
            continue;
        RemoveEntryList(&Zone->Link);
        ExFreePoolWithTag(Zone, W32K_TAG_PALM);
    }
}

static
NTSTATUS
W32kCaptureZoneRect(
    _In_opt_ const RECT *UserRect,
    _Out_ PRECT Rect)
{
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(Rect, sizeof(*Rect));
    if (UserRect == NULL)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *Rect = *UserRect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* TODO: the touch processor delays the contacts that start in a zone; zones are only kept */
/* FIXME: the arguments are not measured: the window, its zone, the device, the edge zone and the flags stand in; the zone id is returned */
DWORD
APIENTRY
NtUserCreatePalmRejectionDelayZone(
    _In_ HWND Handle,
    _In_ const RECT *UserZone,
    _In_opt_ HANDLE Device,
    _In_opt_ const RECT *UserEdge,
    _In_ INT Flags)
{
    W32K_PALM_SESSION *Session;
    PW32K_PALM_ZONE Zone;
    PW32K_WINDOW Window;
    RECT ZoneRect, EdgeRect;
    NTSTATUS Status;
    DWORD Id;

    PAGED_CODE();

    if (UserZone == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Status = W32kCaptureZoneRect(UserZone, &ZoneRect);
    if (NT_SUCCESS(Status))
        Status = W32kCaptureZoneRect(UserEdge, &EdgeRect);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    if (ZoneRect.right <= ZoneRect.left || ZoneRect.bottom <= ZoneRect.top)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Zone = ExAllocatePoolZero(PagedPool, sizeof(*Zone), W32K_TAG_PALM);
    if (Zone == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Zone, W32K_TAG_PALM);
        W32kSetLastError(Window == NULL ? ERROR_INVALID_WINDOW_HANDLE : ERROR_ACCESS_DENIED);
        return 0;
    }
    Session = W32kPalmSessionOf();
    if (++Session->NextId == 0)
        ++Session->NextId;
    Id = Session->NextId;
    Zone->Id = Id;
    Zone->Window = Window;
    Zone->Zone = ZoneRect;
    Zone->Device = Device;
    Zone->Edge = EdgeRect;
    Zone->Flags = Flags;
    InsertTailList(&Session->Zones, &Zone->Link);
    W32kLeaveUser();
    return Id;
}

BOOL
APIENTRY
NtUserDestroyPalmRejectionDelayZone(
    _In_ DWORD Id)
{
    W32K_PALM_SESSION *Session;
    PW32K_PALM_ZONE Zone;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Session = W32kPalmSessionOf();
    for (Entry = Session->Zones.Flink; Entry != &Session->Zones; Entry = Entry->Flink)
    {
        Zone = CONTAINING_RECORD(Entry, W32K_PALM_ZONE, Link);
        if (Zone->Id != Id)
            continue;
        if (Zone->Window->Thread == NULL || Zone->Window->Thread->Process != W32kGetCurrentProcess())
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        RemoveEntryList(&Zone->Link);
        W32kLeaveUser();
        ExFreePoolWithTag(Zone, W32K_TAG_PALM);
        return TRUE;
    }
    W32kLeaveUser();
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}
