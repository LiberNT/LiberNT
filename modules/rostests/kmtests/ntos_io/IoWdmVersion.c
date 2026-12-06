/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the WDM version IoIsWdmVersionAvailable reports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

START_TEST(IoWdmVersion)
{
    static const struct
    {
        UCHAR Major, Minor;
        BOOLEAN Available;
    } Cases[] =
    {
        { 0, 0, TRUE }, { 1, 0, TRUE }, { 1, 0x10, TRUE }, { 1, 0x20, TRUE }, { 1, 0x30, TRUE },
        { 1, 0x31, TRUE }, { 1, 0xff, TRUE }, { 2, 0, TRUE }, { 5, 0, TRUE }, { 6, 0, TRUE },
        { 6, 1, FALSE }, { 6, 2, FALSE }, { 6, 3, FALSE }, { 6, 4, FALSE }, { 6, 0xff, FALSE },
        { 7, 0, FALSE }, { 9, 0, FALSE }, { 10, 0, FALSE }, { 10, 1, FALSE }, { 11, 0, FALSE },
        { 0xff, 0, FALSE },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ok(IoIsWdmVersionAvailable(Cases[Index].Major, Cases[Index].Minor) == Cases[Index].Available,
           "WDM %u.%02x: expected %u\n", Cases[Index].Major, Cases[Index].Minor, Cases[Index].Available);
    }
}
