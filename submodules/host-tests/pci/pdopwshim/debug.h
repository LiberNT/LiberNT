/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host declarations for the PCI restart test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef HOSTSHIM_DEBUG_H
#define HOSTSHIM_DEBUG_H
#include <stdio.h>
#define DPRINT1(...) do { fprintf(stderr, __VA_ARGS__); } while (0)
#define DPRINT(...) do {} while (0)
#define DBGPRINT(...) do {} while (0)
#endif
