/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation interposition for the production tree.c compile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef TREE_INSTRUMENTED_H
#define TREE_INSTRUMENTED_H

#include "treealloc.h"

#define HeapAlloc TreeTrackHeapAlloc
#define HeapFree TreeTrackHeapFree

/* wmain parses the process command line rather than argv, so the test injects
   the line it parses through this interposition.  The macro also rewrites the
   winbase.h declaration consistently inside this compilation unit; the driver
   defines LPWSTR WINAPI TreeTestGetCommandLineW(void). */
#define GetCommandLineW TreeTestGetCommandLineW
/* Explicit prototype: the command line provider is implemented by the test
   driver; declared here so the rename is visible even if the system header
   declaration path changes. */
LPWSTR WINAPI TreeTestGetCommandLineW(VOID);

/* Keep the production entry point available to the test under its own name. */
#define wmain tree_wmain

#endif
