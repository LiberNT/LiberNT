/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Recording COM manager stubs backing the extracted inetcpl
 *              teardown code, plus the trampoline declarations the test
 *              driver uses.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include "guishim.h"
#include "comshim.h"

unsigned GuiComZoneDestroyEnumCalls;
unsigned GuiComZoneReleaseCalls;
unsigned GuiComSecReleaseCalls;

static ULONG zone_release(void *mgr) {
    (void)mgr;
    GuiComZoneReleaseCalls++;
    return 0;
}
static HRESULT zone_create_enum(void *mgr, DWORD *e, DWORD *n, DWORD f) {
    (void)mgr; (void)e; (void)n; (void)f;
    return 0;
}
static HRESULT zone_destroy_enum(void *mgr, DWORD e) {
    (void)mgr; (void)e;
    GuiComZoneDestroyEnumCalls++;
    return 0;
}
static ULONG sec_release(void *mgr) {
    (void)mgr;
    GuiComSecReleaseCalls++;
    return 0;
}

static const IZoneMgrVtbl ZoneVtbl = {
    NULL, NULL, zone_release, zone_create_enum, zone_destroy_enum
};
static const ISecMgrVtbl SecVtbl = {
    NULL, NULL, sec_release
};

/* the harness populates the secdlg data with these live managers */
static IInternetZoneManager ZoneMgrInstance = { &ZoneVtbl };
static IInternetSecurityManager SecMgrInstance = { &SecVtbl };

void *LvTestZoneManager(void) { return &ZoneMgrInstance; }
void *LvTestSecManager(void) { return &SecMgrInstance; }
void LvTestComReset(void) {
    GuiComZoneDestroyEnumCalls = 0;
    GuiComZoneReleaseCalls = 0;
    GuiComSecReleaseCalls = 0;
}
