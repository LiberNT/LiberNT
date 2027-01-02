/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Counted memory with a planned failure for the self-test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

#if DBG
extern long AllocationsLeft;
extern long LiveBlocks;
extern long Refusals;
extern bool RefuseOnce;

const long NeverFail = -1;
#endif
