/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Architecture policy for the shared C exception-raising helpers on Alpha64
 * COPYRIGHT:   Copyright 2026 John Fabienke
 */

#pragma once

#define RTLP_RAISE_CONTEXT_FLAGS CONTEXT_FULL
#define RTLP_RAISE_STATUS_ADDRESS(Context) ((PVOID)(ULONG_PTR)(Context)->Fir)
