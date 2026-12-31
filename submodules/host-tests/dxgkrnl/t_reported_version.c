/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The reported WDDM version is the minimum of the four ceilings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/object_core.c"
#include <libernt/drivers/directx/dxgmms2.h>
#include <hostrt.h>

static VOID SetAllLevels(PDXGK_CAPS_INPUT Input, ULONG Level)
{
    RtlZeroMemory(Input, sizeof(*Input));
    Input->MiniportDeclaredLevel = Level;
    Input->OsCompletedLevel = Level;
    Input->ProviderCompletedLevel = Level;
    Input->ConfiguredLevel = Level;
}

static void test_formula_is_the_minimum(void)
{
    DXGK_CAPS_INPUT Input;
    ULONG Reported;

    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_3_2, "all ceilings agree: the level is reported");

    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_5;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_5, "the OS ceiling alone lowers the version");

    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Input.ProviderCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_0;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_0, "the provider ceiling alone lowers the version");

    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Input.MiniportDeclaredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_1_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_1_2, "the miniport keeps its lower number");

    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_5;
    Input.ProviderCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_4;
    Input.MiniportDeclaredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_2;
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_0;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_2, "the lowest of several wins, not the last examined");

    /* Zero means "this participant has no opinion", never "report zero". */
    SetAllLevels(&Input, DXGK_CAPS_CORE_LEVEL_WDDM_3_2);
    Input.OsCompletedLevel = 0;
    Input.ProviderCompletedLevel = 0;
    Input.ConfiguredLevel = 0;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_3_2, "zero ceilings do not clamp to zero");
}

static void test_selector_normalization_of_the_ceilings(void)
{
    ULONG Level;

    Level = DxgkCapsCoreInterfaceVersionToLevel(DXGMMS2_WDDM_VERSION_2_5);
    HOST_CHECK_MSG(Level == DXGK_CAPS_CORE_LEVEL_WDDM_2_5, "the provider 2.5 selector normalizes to 2.5");
    HOST_CHECK_MSG(DXGMMS2_PROVIDER_WDDM_CEILING == 0xA00BUL, "the provider ceiling is the published WDDM 2.5 selector");

    /* The published WDDM 2.5 selector, psdk/d3dukmdt.h
     * DXGKDDI_INTERFACE_VERSION_WDDM2_5 (the product asserts the provider
     * ceiling equals it in dxgmms2_client.c); d3dukmdt.h forbids direct
     * inclusion here. */
    Level = DxgkCapsCoreInterfaceVersionToLevel(0xA00BUL);
    HOST_CHECK_MSG(Level == DXGK_CAPS_CORE_LEVEL_WDDM_2_5, "the header's 2.5 selector normalizes to 2.5");

    Level = DxgkCapsCoreInterfaceVersionToLevel(0xA007UL);
    HOST_CHECK_MSG(Level == DXGK_CAPS_CORE_LEVEL_WDDM_2_5, "the earlier 2.5 revision normalizes to 2.5");

    Level = DxgkCapsCoreInterfaceVersionToLevel(0x5023UL);
    HOST_CHECK_MSG(Level == DXGK_CAPS_CORE_LEVEL_WDDM_2_0, "the 2.0 selector stays 2.0");

    Level = DxgkCapsCoreInterfaceVersionToLevel(0x7000UL);
    HOST_CHECK_MSG(Level == 0, "an unpublished 2.2 base is not a level");
}

static void test_shipped_tree_scenarios(void)
{
    DXGK_CAPS_INPUT Input;
    ULONG Reported;

    /* The shipped tree before the ceilings rose: an adapter whose miniport
     * declares 3.2 and whose provider had completed only 2.0 reported 2.0. */
    RtlZeroMemory(&Input, sizeof(Input));
    Input.MiniportDeclaredLevel = DxgkCapsCoreInterfaceVersionToLevel(0x11007UL);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_0;
    Input.ProviderCompletedLevel = DxgkCapsCoreInterfaceVersionToLevel(0x5023UL);
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_0, "provider 2.0 clamps everything else to 2.0");

    /* Both ceilings raised to 2.5 (DXGKP_OS_COMPLETED_WDDM_LEVEL and the
     * dxgmms2 provider): a 3.2 miniport on a 3.2 build reports 2.5. */
    RtlZeroMemory(&Input, sizeof(Input));
    Input.MiniportDeclaredLevel = DxgkCapsCoreInterfaceVersionToLevel(0x11007UL);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_5;
    Input.ProviderCompletedLevel =
        DxgkCapsCoreInterfaceVersionToLevel(DXGMMS2_PROVIDER_WDDM_CEILING);
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_5, "raised OS and provider ceilings report 2.5");

    /* Raising one ceiling alone changes nothing: the other still clamps. */
    RtlZeroMemory(&Input, sizeof(Input));
    Input.MiniportDeclaredLevel = DxgkCapsCoreInterfaceVersionToLevel(0x11007UL);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_5;
    Input.ProviderCompletedLevel = DxgkCapsCoreInterfaceVersionToLevel(0x5023UL);
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_0, "the old provider ceiling still clamps to 2.0");

    /* The shipping provider ceiling with the OS ceiling left at 2.0 also
     * stays at 2.0. */
    RtlZeroMemory(&Input, sizeof(Input));
    Input.MiniportDeclaredLevel = DxgkCapsCoreInterfaceVersionToLevel(0x11007UL);
    Input.OsCompletedLevel = DXGK_CAPS_CORE_LEVEL_WDDM_2_0;
    Input.ProviderCompletedLevel =
        DxgkCapsCoreInterfaceVersionToLevel(DXGMMS2_PROVIDER_WDDM_CEILING);
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_0, "the OS ceiling alone still clamps to 2.0");
}

static void test_shipped_ceiling_values(void)
{
    DXGK_CAPS_INPUT Input;
    ULONG Reported;

    /* Both ceilings taken from the values the product builds with, so
     * restoring either to 2.0 fails here while the in-guest tests stay
     * portable (requested in the #5190 review). */
    HOST_CHECK_MSG(DXGKP_OS_COMPLETED_WDDM_LEVEL == DXGK_CAPS_CORE_LEVEL_WDDM_2_5,
                   "the build's OS ceiling ships at 2.5");

    /* The dxgmms2 adapter start answers with min(requested, provider);
     * DXGMMS2_PROVIDER_WDDM_CEILING is that provider value in the build,
     * shared with the clamp in drivers/directx/dxgmms2/adapter.c. */
    RtlZeroMemory(&Input, sizeof(Input));
    Input.MiniportDeclaredLevel = DxgkCapsCoreInterfaceVersionToLevel(0x11007UL);
    Input.OsCompletedLevel = DXGKP_OS_COMPLETED_WDDM_LEVEL;
    Input.ProviderCompletedLevel =
        DxgkCapsCoreInterfaceVersionToLevel(DXGMMS2_PROVIDER_WDDM_CEILING);
    Input.ConfiguredLevel = DXGK_CAPS_CORE_LEVEL_WDDM_3_2;
    Reported = DxgkCapsCoreReportedVersion(&Input);
    HOST_CHECK_MSG(Reported == DXGK_CAPS_CORE_LEVEL_WDDM_2_5,
                   "the shipped ceilings report 2.5 to a 3.2 miniport");
}

int
main(void)
{
    test_formula_is_the_minimum();
    test_selector_normalization_of_the_ceilings();
    test_shipped_tree_scenarios();
    test_shipped_ceiling_values();
    return HOST_CHECK_DONE();
}
