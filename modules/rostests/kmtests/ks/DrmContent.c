/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the rights of audio content in drmk.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"
#include <windef.h>
#include <punknown.h>
#include <drmk.h>

/* This status has no public name */
#define NO_CONTENT ((NTSTATUS)0x800000CD)

START_TEST(DrmContent)
{
    ULONG First = 0, Second = 0, Mixed = 0, Late = 0, Parts[3];
    DRMRIGHTS Rights;

    /* Identifier zero stands for content without any restriction */
    RtlFillMemory(&Rights, sizeof(Rights), 0xAA);
    ok_eq_hex(DrmGetContentRights(0, &Rights), STATUS_SUCCESS);
    ok_eq_int(Rights.CopyProtect, FALSE);
    ok_eq_int(Rights.DigitalOutputDisable, FALSE);

    ok_eq_hex(DrmCreateContentMixed(NULL, 0, &First), STATUS_INVALID_PARAMETER);
    Parts[0] = 0;
    ok_eq_hex(DrmCreateContentMixed(Parts, 1, &First), STATUS_SUCCESS);
    ok(First != 0, "Identifier zero\n");
    RtlFillMemory(&Rights, sizeof(Rights), 0xAA);
    ok_eq_hex(DrmGetContentRights(First, &Rights), STATUS_SUCCESS);
    ok_eq_int(Rights.CopyProtect, FALSE);
    ok_eq_int(Rights.DigitalOutputDisable, FALSE);

    ok_eq_hex(DrmCreateContentMixed(&First, 1, &Second), STATUS_SUCCESS);
    ok(Second != 0 && Second != First, "Identifier %lu after %lu\n", Second, First);
    Parts[0] = First;
    Parts[1] = 0;
    Parts[2] = Second;
    ok_eq_hex(DrmCreateContentMixed(Parts, 3, &Mixed), STATUS_SUCCESS);
    ok(Mixed != 0 && Mixed != First && Mixed != Second, "Identifier %lu\n", Mixed);
    ok_eq_hex(DrmAddContentHandlers(Mixed, NULL, 0), STATUS_SUCCESS);

    ok_eq_hex(DrmDestroyContent(First), STATUS_SUCCESS);

    /* A mix is only as good as its parts */
    ok_eq_hex(DrmGetContentRights(First, &Rights), NO_CONTENT);
    ok_eq_hex(DrmDestroyContent(First), NO_CONTENT);
    ok_eq_hex(DrmAddContentHandlers(First, NULL, 0), STATUS_SUCCESS);
    ok_eq_hex(DrmGetContentRights(Mixed, &Rights), NO_CONTENT);
    ok_eq_hex(DrmGetContentRights(Second, &Rights), NO_CONTENT);
    ok_eq_hex(DrmCreateContentMixed(&First, 1, &Late), STATUS_SUCCESS);
    ok_eq_hex(DrmGetContentRights(Late, &Rights), NO_CONTENT);
    ok_eq_hex(DrmDestroyContent(Late), STATUS_SUCCESS);
    ok_eq_hex(DrmDestroyContent(Second), STATUS_SUCCESS);
    ok_eq_hex(DrmDestroyContent(Mixed), STATUS_SUCCESS);
}
