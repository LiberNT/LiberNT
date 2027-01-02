/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count what the frame code tells the direct display of full-screen windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostrt.h>

typedef struct _HOST_FLIP_CALLS
{
    ULONG Events;
    ULONG Windows;
    ULONG Looks;
    ULONG Captures;
    ULONG Pointers;
    ULONG Outputs;
    ULONG Rechecks;
    ULONG Snapshots;
    ULONG Presents;
    ULONG Publishes;
} HOST_FLIP_CALLS;

static HOST_FLIP_CALLS HostFlip;

VOID W32kFlipEvent(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    HostFlip.Events++;
}

VOID W32kFlipWindowChanged(PW32K_WINDOW Window)
{
    HOST_CHECK(Window != NULL && W32kIsUserLocked());
    HostFlip.Windows++;
}

VOID W32kFlipLookChanged(PW32K_COMPOSE_SESSION Session, PW32K_WINDOW Window)
{
    HOST_CHECK(Session != NULL && Window != NULL && W32kIsUserLocked());
    HostFlip.Looks++;
}

VOID W32kFlipCapture(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    HostFlip.Captures++;
}

VOID W32kFlipPointerChanged(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    HostFlip.Pointers++;
}

VOID W32kFlipSetOutput(PW32K_COMPOSE_SESSION Session, ULONG Output, const W32K_GPU_OUTPUT *Slot)
{
    HOST_CHECK(Session != NULL && Output < DWM_MAX_GPU_OUTPUTS && !W32kIsUserLocked());
    HOST_CHECK(Slot == NULL || Slot == &Session->Outputs[Output]);
    HostFlip.Outputs++;
}

VOID W32kFlipRecheck(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    HostFlip.Rechecks++;
}

PW32K_WINDOW W32kFlipStays(PW32K_COMPOSE_SESSION Session, PDWM_FRAME_HEADER Frame, PW32K_WINDOW const *Stack, ULONG Count)
{
    HOST_CHECK(Session != NULL && Frame != NULL && (Stack != NULL || Count == 0));
    return NULL;
}

VOID W32kFlipChoose(PW32K_COMPOSE_SESSION Session, PDWM_FRAME_HEADER Frame, const DWM_WIN *Windows,
                    PW32K_WINDOW const *Stack, ULONG Count)
{
    HOST_CHECK(Session != NULL && Frame != NULL && Windows != NULL && (Stack != NULL || Count == 0));
}

VOID W32kFlipSnapshot(PW32K_COMPOSE_SESSION Session, const DWM_FRAME_HEADER *Frame, const DWM_WIN *Windows)
{
    HOST_CHECK(Session != NULL && Frame != NULL && Windows != NULL && Session->FrameSequence != 0);
    HostFlip.Snapshots++;
}

ULONG W32kFlipRetry(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    return 0;
}

NTSTATUS W32kFlipNominate(PW32K_COMPOSE_SESSION Session, const DWM_DX_SURFACE_EXCHANGE *Request)
{
    HOST_CHECK(Session != NULL && Request != NULL && W32kIsUserLocked());
    return STATUS_INVALID_PARAMETER;
}

VOID W32kFlipPresented(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session != NULL && W32kIsUserLocked());
    HostFlip.Presents++;
}

VOID W32kFlipResolveShares(RXGK_PRIMARY_FRAME *Frame, ULONG Handle, ULONG Share)
{
    HOST_CHECK(Frame != NULL && Handle != 0 && Share != 0);
}

BOOLEAN W32kFlipPublish(PW32K_COMPOSE_SESSION Session, PW32K_WINDOW Source, PW32K_REDIRECTION Redirection,
                        const DWM_DX_SURFACE_EXCHANGE *Request, const RXGK_PRIMARY_FRAME *Primary, PNTSTATUS Result)
{
    HOST_CHECK(Session != NULL && Source != NULL && Redirection != NULL && Request != NULL && Primary != NULL);
    HOST_CHECK(*Result == STATUS_SUCCESS && W32kIsUserLocked());
    HostFlip.Publishes++;
    return FALSE;
}

NTSTATUS W32kFlipQueryStats(PVOID User)
{
    HOST_CHECK(User != NULL && !W32kIsUserLocked());
    return STATUS_SUCCESS;
}
