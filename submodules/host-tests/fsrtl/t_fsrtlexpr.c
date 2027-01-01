/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Run the FsRtl wildcard expression kmtest against the kernel matchers on the host
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/fsrtl/unicodename.c"
#include "ntos/fsrtl/ansiname.c"
#include <hostrt.h>

/* What kmt_test.h gives to a test */
#define _KMTEST_TEST_H_
#define START_TEST(Name) VOID Test_##Name(VOID)
#define ok(e, ...) HOST_CHECK_MSG(e, __VA_ARGS__)
#define skip(e, ...) (!(e))
#define GetNTVersion() _WIN32_WINNT_WIN10
static BOOLEAN KmtIsCheckedBuild = FALSE;

#include "modules/rostests/kmtests/ntos_fsrtl/FsRtlExpression.c"

int main(void)
{
    Test_FsRtlExpression();
    return HOST_CHECK_DONE();
}
