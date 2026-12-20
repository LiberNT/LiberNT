/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window manager's process and thread callouts get a graphics kernel record and give it back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/w32khandover.c"
#include <hostrt.h>

typedef LONG (__cdecl *PROCESS_CALLOUT)(PVOID *, const VOID *, UCHAR);
typedef LONG (__cdecl *THREAD_CALLOUT)(PVOID *, UCHAR);
typedef ULONG (__cdecl *COUNT_CALLOUT)(VOID);

static UCHAR TestProcess[0x1000];
static UCHAR TestThread[0x1000];

PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)TestProcess; }
PETHREAD NTAPI PsGetCurrentThread(VOID) { return (PETHREAD)TestThread; }

int main(void)
{
    /* The engine interface header the window manager hands over: size 0x1E0, version 0xC */
    static const USHORT Interface[4] = { 0x1e0, 0xc, 0, 0 };
    PROCESS_CALLOUT ProcessCallout = (PROCESS_CALLOUT)DxgkpHandOverCallouts[2];
    COUNT_CALLOUT AdapterLimit = (COUNT_CALLOUT)DxgkpHandOverCallouts[7];
    THREAD_CALLOUT ThreadCallout = (THREAD_CALLOUT)DxgkpHandOverCallouts[41];
    PVOID ProcessSlot = NULL;
    PVOID ThreadSlot = NULL;
    PVOID OtherSlot = NULL;
    LONG Status;

    HOST_CHECK(ProcessCallout != NULL);
    HOST_CHECK(ThreadCallout != NULL);

    Status = ProcessCallout(&ProcessSlot, Interface, TRUE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the process callout answers %#x", (unsigned)Status);
    HOST_CHECK(ProcessSlot != NULL);
    Status = ProcessCallout(&OtherSlot, Interface, TRUE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a second process answers %#x", (unsigned)Status);
    HOST_CHECK(OtherSlot != NULL);
    HOST_CHECK(OtherSlot != ProcessSlot);

    Status = ThreadCallout(&ThreadSlot, TRUE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the thread callout answers %#x", (unsigned)Status);
    HOST_CHECK(ThreadSlot != NULL);
    HOST_CHECK(ThreadSlot != ProcessSlot);

    Status = ThreadCallout(&ThreadSlot, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the thread teardown answers %#x", (unsigned)Status);
    HOST_CHECK(ThreadSlot == NULL);

    Status = ProcessCallout(&OtherSlot, Interface, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the second process teardown answers %#x", (unsigned)Status);
    HOST_CHECK(OtherSlot == NULL);
    HOST_CHECK(ProcessSlot != NULL);
    Status = ProcessCallout(&ProcessSlot, Interface, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the process teardown answers %#x", (unsigned)Status);
    HOST_CHECK(ProcessSlot == NULL);

    /* The most adapters a session can hold, the same in every session */
    HOST_CHECK_MSG(AdapterLimit() == 34, "a session holds %u adapters", (unsigned)AdapterLimit());
    return HOST_CHECK_DONE();
}
