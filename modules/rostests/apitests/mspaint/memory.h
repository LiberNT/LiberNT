/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint memory with a planned failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern long AllocationsLeft;
extern long LiveBlocks;
extern long Refusals;
extern bool RefuseOnce;

const long NeverFail = -1;
