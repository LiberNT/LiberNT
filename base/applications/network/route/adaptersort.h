/*
 * PROJECT:     LiberNT route command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adapter ordering helper shared with the route apitest
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#pragma once

static inline int
CompareAdapterAddressesForSort(
    _In_ const void *elem1,
    _In_ const void *elem2)
{
    PIP_ADAPTER_ADDRESSES Adapter1 = *(const PIP_ADAPTER_ADDRESSES *)elem1;
    PIP_ADAPTER_ADDRESSES Adapter2 = *(const PIP_ADAPTER_ADDRESSES *)elem2;

    if (Adapter1->IfIndex == Adapter2->IfIndex)
        return 0;

    return Adapter1->IfIndex < Adapter2->IfIndex ? 1 : -1;
}
