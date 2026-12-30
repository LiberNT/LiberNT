/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The results of pow that are reported as underflow on i386
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <float.h>
#include <math.h>

#define POW_UNDERFLOWS(z) (fabs(z) < DBL_MIN)
