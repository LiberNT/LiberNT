/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Who owns the display while the desktop is on it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ndk/inbvfuncs.h>

START_TEST(DxgkBootDisplayOwner)
{
    ok_eq_bool(InbvCheckDisplayOwnership(), FALSE);
}
