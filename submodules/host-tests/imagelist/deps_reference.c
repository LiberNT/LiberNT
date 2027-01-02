/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compiles the pre-fix reference of the servman dependencies
 *              page with the entry point renamed, so one test binary pins
 *              both directions of the ordering oracle.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include "guishim.h"
#include "winextra.h"

#define __SERVMAN_PRECOMP_H
#define DependenciesPageProc DependenciesPageProc_ref
#define AddItemToTreeView AddItemToTreeView_ref
#include "reference_servman.c"
