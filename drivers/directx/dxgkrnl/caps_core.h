/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WDDM level normalization and capability gating
 */

#ifndef _DXGK_CAPS_CORE_H_
#define _DXGK_CAPS_CORE_H_

#include <ntddk.h>

/*
 * D3DKMT_DRIVERVERSION values. Keep these separate from the raw
 * DXGKDDI_INTERFACE_VERSION selector: a selector identifies a particular DDI
 * revision (for example, both 0x5022 and 0x5023 are WDDM 2.0), while these
 * values identify the feature level exposed to KMT clients.
 */
#define DXGK_CAPS_CORE_LEVEL_WDDM_1_0   1000UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_1_1   1105UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_1_2   1200UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_1_3   1300UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_0   2000UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_1   2100UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_2   2200UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_3   2300UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_4   2400UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_5   2500UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_6   2600UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_7   2700UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_8   2800UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_9   2900UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_3_0   3000UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_3_1   3100UL
#define DXGK_CAPS_CORE_LEVEL_WDDM_3_2   3200UL

/*
 * OS-completed ceiling for public version reporting.  DxgkpGetReportedDriver-
 * Version takes the minimum of this, the miniport's declared level, dxgmms2's
 * provider ceiling and the build's configured level, so this constant claims
 * only the OS-side (dxgkrnl) contracts: display, presentation, synchronization
 * and teardown paths up to WDDM 2.5.
 *
 * The claim reaches WDDM 2.5 because every path that reported 2.5 opens exists
 * to its honest end: the user-mode callback table carries the 2.2_1/2.4_2/
 * 2.5_2 tail (d3dumdrt.c), the KMT entry points and their IOCTL handlers
 * (DxgkpKmtIoctlMinimumConfiguredLevel) route hw-context/hw-queue submissions,
 * and the KMTQAITYPE_DRIVERVERSION and KMTQAITYPE_DRIVERVERSION_RENDER
 * queries (min levels 1.1 and 2.4) return the level itself.  Reporting 2.5 is
 * what lets vendor compute runtimes that refuse adapters below it bind; the
 * scheduler and VidMm halves of the level are claimed separately by dxgmms2.
 *
 * This says nothing about hardware scheduling: DxgkpAdapterSchedulesInHardware
 * stays FALSE and the hw-queue submissions answer their documented refusal,
 * which is the truth of the tree's miniports, not a gap at this level.
 *
 * The value is the published KMT_DRIVERVERSION_WDDM_2_5 (psdk/d3dukmdt.h),
 * written in this header's own level namespace.  It lives here, with the
 * levels it is compared against, so the host test can pin the shipped value.
 */
#define DXGKP_OS_COMPLETED_WDDM_LEVEL   DXGK_CAPS_CORE_LEVEL_WDDM_2_5

typedef struct _DXGK_CAPS_INPUT
{
    ULONG MiniportDeclaredLevel;
    ULONG OsCompletedLevel;
    ULONG ProviderCompletedLevel;
    ULONG ConfiguredLevel;
    BOOLEAN DisplayOnly;
    BOOLEAN HasRenderCallbacks;
} DXGK_CAPS_INPUT, *PDXGK_CAPS_INPUT;

/* The reported version is the lowest of every ceiling: claiming more than the
 * weakest participant implements is how a client is told a feature works and
 * then finds it does not. */
ULONG DxgkCapsCoreReportedVersion(_In_ const DXGK_CAPS_INPUT *Input);
/*
 * Convert a known kernel DDI selector to its WDDM feature level. Unknown
 * revisions return zero: sharing a high selector family is not sufficient
 * proof that two revisions expose the same initialization-table prefix.
 * Historical official revisions, including the Windows 10 10240 0x5022
 * WDDM 2.0 selector, are listed explicitly.
 */
ULONG DxgkCapsCoreInterfaceVersionToLevel(_In_ ULONG InterfaceVersion);
ULONG DxgkCapsCoreDriverCapsSize(_In_ ULONG InterfaceVersion);
ULONG DxgkCapsCorePhysicalAdapterCapsSize(_In_ ULONG InterfaceVersion);
BOOLEAN DxgkCapsCoreStablePowerSet(_Inout_ PLONG ProcessReferences, _Inout_ PLONG AdapterReferences, _In_ BOOLEAN Enabled);
BOOLEAN DxgkCapsCoreStablePowerRelease(_Inout_ PLONG ProcessReferences, _Inout_ PLONG AdapterReferences);
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(
    _In_ ULONG InterfaceVersion,
    _In_ ULONG MinimumLevel);
BOOLEAN DxgkCapsCoreInterfaceVersionInRange(
    _In_ ULONG InterfaceVersion,
    _In_ ULONG MinimumLevel,
    _In_ ULONG MaximumLevel);
BOOLEAN DxgkCapsCoreInterfaceVersionPermitted(
    _In_ ULONG InterfaceVersion,
    _In_ ULONG ConfiguredLevel);
BOOLEAN DxgkCapsCoreRenderSupported(_In_ const DXGK_CAPS_INPUT *Input);
BOOLEAN DxgkCapsCoreFeatureAvailable(_In_ const DXGK_CAPS_INPUT *Input, _In_ ULONG RequiredVersion);
/*
 * Some contracts are valid only for a bounded range. A zero MaximumVersion
 * means that the contract remains valid at all later levels.
 */
BOOLEAN DxgkCapsCoreFeatureAvailableInRange(
    _In_ const DXGK_CAPS_INPUT *Input,
    _In_ ULONG MinimumVersion,
    _In_ ULONG MaximumVersion);

#endif /* _DXGK_CAPS_CORE_H_ */
