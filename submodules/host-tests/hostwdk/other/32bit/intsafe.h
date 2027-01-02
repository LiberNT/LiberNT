/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arithmetic on the pointer-sized types of 32bit/basetsd.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _WIN64 1
#include_next <intsafe.h>
#undef _WIN64
