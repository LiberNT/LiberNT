/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve initialization where no synthetic function table is required
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "ehandler.h"

int
__mingw_init_ehandler(void)
{
    return 1;
}
