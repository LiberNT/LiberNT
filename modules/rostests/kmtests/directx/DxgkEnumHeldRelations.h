/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the display enumeration test and its child process share
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define TEST_ADAPTER_ID L"ROOT\\KMTESTDXGKDISPLAY"

/* Exit code of the child process */
#define ENUM_FINISHED       0x1000
#define ENUM_FOUND_DISPLAYS 0x1
#define ENUM_FOUND_ADAPTER  0x2
