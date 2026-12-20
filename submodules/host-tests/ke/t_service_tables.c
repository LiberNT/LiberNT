/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window manager's shadow and filtered service tables take their own slots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/procctrl.c"
#include <hostrt.h>

#define WIN32K_LIMIT 0x5c2

static ULONG_PTR ShadowBase[4];
static ULONG_PTR FilterBase[4];
static ULONG_PTR OtherBase[4];
static UCHAR ShadowNumber[8];
static UCHAR FilterNumber[8];
static UCHAR OtherNumber[8];

int main(void)
{
    HOST_CHECK(KeAddSystemServiceTable(ShadowBase, NULL, WIN32K_LIMIT, ShadowNumber, 1) == TRUE);
    HOST_CHECK(KeAddSystemServiceTable(FilterBase, NULL, WIN32K_LIMIT, FilterNumber, 2) == TRUE);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Base == ShadowBase);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Count == NULL);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Limit == WIN32K_LIMIT);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Number == ShadowNumber);

    HOST_CHECK(KeAddSystemServiceTable(FilterBase, NULL, WIN32K_LIMIT, FilterNumber, 2) == TRUE);
    HOST_CHECK(KeAddSystemServiceTable(OtherBase, NULL, WIN32K_LIMIT, OtherNumber, 2) == FALSE);
    HOST_CHECK(KeAddSystemServiceTable(OtherBase, NULL, WIN32K_LIMIT, OtherNumber, 3) == FALSE);

    HOST_CHECK(KeRemoveSystemServiceTable(1) == TRUE);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Base == NULL);
    HOST_CHECK(KeAddSystemServiceTable(OtherBase, NULL, WIN32K_LIMIT, OtherNumber, 2) == FALSE);
    HOST_CHECK(KeAddSystemServiceTable(ShadowBase, NULL, WIN32K_LIMIT, ShadowNumber, 1) == TRUE);

    HOST_CHECK(KeRemoveSystemServiceTable(2) == TRUE);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Base == ShadowBase);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Number == ShadowNumber);
    HOST_CHECK(KeAddSystemServiceTable(OtherBase, NULL, WIN32K_LIMIT, OtherNumber, 2) == TRUE);
    HOST_CHECK(KeServiceDescriptorTableShadow[1].Base == ShadowBase);
    HOST_CHECK(KeRemoveSystemServiceTable(3) == FALSE);
    return HOST_CHECK_DONE();
}
