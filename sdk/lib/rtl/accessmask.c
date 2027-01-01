/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access mask tests and generic access mapping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

BOOLEAN
NTAPI
RtlAreAllAccessesGranted(ACCESS_MASK Granted, ACCESS_MASK Desired)
{
    return !(Desired & ~Granted);
}

BOOLEAN
NTAPI
RtlAreAnyAccessesGranted(ACCESS_MASK Granted, ACCESS_MASK Desired)
{
    return (Granted & Desired) != 0;
}

VOID
NTAPI
RtlMapGenericMask(PACCESS_MASK Access, PGENERIC_MAPPING Mapping)
{
    ACCESS_MASK Mask;

    ASSERT(Access != NULL);
    ASSERT(Mapping != NULL);

    Mask = *Access;
    if (Mask & GENERIC_READ)
        Mask |= Mapping->GenericRead;
    if (Mask & GENERIC_WRITE)
        Mask |= Mapping->GenericWrite;
    if (Mask & GENERIC_EXECUTE)
        Mask |= Mapping->GenericExecute;
    if (Mask & GENERIC_ALL)
        Mask |= Mapping->GenericAll;

    *Access = Mask & ~(GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL);
}
