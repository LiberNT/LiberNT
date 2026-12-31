/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A full-WDDM (0xF000-family) miniport that exposes DxgkDdiPresent
 *              is routed to the GPU present path, while a DOD-layout adapter is
 *              not, so the present dispatch never reaches the full-WDDM DDI slot
 *              of a display-only driver.
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * STATUS:      Routing pin only. This test exercises the self-contained routing
 *              predicate (DXGK_CB_FULL selecting the full-WDDM vs DOD DDI slot),
 *              which is real product code reachable without a scheduler or page
 *              tables. It includes adapter.c (the translation unit that carries
 *              dxgkrnl_private.h's DXGKRNL_ADAPTER / DXGKRNL_MINIPORT_CONTEXT
 *              layout and the DXGK_CB_FULL macro, and that the sibling
 *              dxgkrnl.init_data_gate test already compiles in this host) rather
 *              than present.c, because nothing past the routing predicate is
 *              driven here. The live DxgkDdiPresent invocation is INFO_NEEDED
 *              (a committed VidPn is required before the scheduler publishes the
 *              DDI to present.c:4560/6112); it is not fabricated.
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

/*
 * The routing decision under test (present.c:4560 and 6112) reduces to the
 * DXGK_CB_FULL macro in dxgkrnl_private.h:163:
 *
 *   #define DXGK_CB_FULL(Adapter, Field) \
 *       ((Adapter)->MiniportContext->UseDodLayout \
 *           ? (__typeof__((Adapter)->MiniportContext->InitData.s.Field))NULL \
 *           : (Adapter)->MiniportContext->InitData.s.Field)
 *
 * So a full-WDDM adapter (UseDodLayout == FALSE) with DxgkDdiPresent populated
 * in InitData.s yields the DDI pointer, and a DOD adapter yields NULL no matter
 * what sits in the union. The fake 0xF000 miniport below is a full-WDDM context:
 * its DRIVER_INITIALIZATION_DATA declares the 0xF000 interface family base the
 * gate-6 kmtest already proved accepted by the live DxgkInitialize.
 */

static NTSTATUS APIENTRY
FakePresent(
    _In_ HANDLE PresentContext,
    _In_ DXGKARG_PRESENT *pPresent)
{
    (void)PresentContext;
    (void)pPresent;
    /* Reached only if the routing picks the full-WDDM slot; the host test never
     * actually invokes the scheduler, so this body is a marker, not a DDI run. */
    return STATUS_SUCCESS;
}

/* Sentinel distinct from NULL, used to prove the union slot was read verbatim. */
#define FULL_PRESENT_SENTINEL ((PVOID)(ULONG_PTR)0xDEADBEEF)

static BOOLEAN
RoutesToFullPresent(PDXGKRNL_ADAPTER Adapter, PVOID* OutCallback)
{
    PVOID Callback = DXGK_CB_FULL(Adapter, DxgkDdiPresent);
    *OutCallback = Callback;
    return Callback != NULL;
}

static void
CheckFullWddmAdapter(void)
{
    DXGKRNL_MINIPORT_CONTEXT Full;
    DXGKRNL_ADAPTER Adapter;
    PVOID Callback;

    RtlZeroMemory(&Full, sizeof(Full));
    Full.UseDodLayout = FALSE;
    Full.InitData.s.DxgkDdiPresent = FakePresent;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MiniportContext = &Full;

    HOST_CHECK_MSG(RoutesToFullPresent(&Adapter, &Callback),
                   "a full-WDDM adapter with DxgkDdiPresent was not routed to the present DDI");
    HOST_CHECK_MSG(Callback == (PVOID)FakePresent,
                   "DXGK_CB_FULL did not return the declared DxgkDdiPresent for a full WDDM");
}

static void
CheckDodAdapter(void)
{
    DXGKRNL_MINIPORT_CONTEXT Dod;
    DXGKRNL_ADAPTER Adapter;
    PVOID Callback;

    /*
     * A display-only driver (BasicDisplay, softgpu) sets UseDodLayout TRUE. The
     * full-WDDM InitData.s slot must read NULL even if a stale pointer sits
     * there, which is what keeps a DOD present off the full-WDDM code path
     * (the non-regression claim of T-007).
     */
    RtlZeroMemory(&Dod, sizeof(Dod));
    Dod.UseDodLayout = TRUE;
    Dod.InitData.s.DxgkDdiPresent = (PDXGKDDI_PRESENT)FULL_PRESENT_SENTINEL; /* deliberately planted */

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MiniportContext = &Dod;

    HOST_CHECK_MSG(!RoutesToFullPresent(&Adapter, &Callback),
                   "a DOD adapter was routed to the full-WDDM present DDI");
    HOST_CHECK_MSG(Callback == NULL,
                   "DXGK_CB_FULL leaked a DOD-layout InitData.s pointer: %p", Callback);
}

int
main(void)
{
    CheckFullWddmAdapter();
    CheckDodAdapter();
    /*
     * INFO_NEEDED: exercising the real DxgkpExecuteFullPresent (present.c:4560
     * onward) — the DMA packet build, engine select, and VidSch submit — needs a
     * committed VidPn so the scheduler reaches this adapter, which a fake
     * in-process context cannot supply without an unpublished contract. Sources
     * tried: sdk/include/ddk/dispmprt.h (KMDDOD_INITIALIZATION_DATA layout),
     * sdk/include/psdk/d3dukmdt.h (DRIVER_INITIALIZATION_DATA), present.c
     * dispatch guards. None publish a host-forcing seam for the live present.
     * Left INFO_NEEDED rather than guessed; the in-guest submit is proven by the
     * T007Wddm kmtest null-rendering chain instead.
     */
    return HOST_CHECK_DONE();
}
