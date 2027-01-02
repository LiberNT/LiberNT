/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Architecture-specific Linux file flags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

#define LX_O_DIRECTORY      0200000
#define LX_O_NOFOLLOW       0400000
#define LX_O_DIRECT         040000
#define LX_O_LARGEFILE      0100000

#define LX_MINSIGSTKSZ      4096
#define LX_ELF_PLATFORM     "loongarch"

#include "../lxgenabi.h"
