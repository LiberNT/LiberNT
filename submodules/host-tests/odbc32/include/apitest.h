/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lets the API tests of odbc32 run on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <hostcheck.h>

#define ok(Expression, ...) HOST_CHECK(Expression)
#define START_TEST(Name) void func_##Name(void)
