/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the tree.com ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef TREEALLOC_H
#define TREEALLOC_H

#include <windows.h>

LPVOID WINAPI TreeTrackHeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes);
BOOL WINAPI TreeTrackHeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem);

void TreeTrackReset(void);
void TreeTrackFailAllocation(UINT Ordinal);
UINT TreeTrackCount(void);
UINT TreeTrackFreeCount(void);
UINT TreeTrackActiveCount(void);
UINT TreeTrackInvalidFrees(void);
UINT TreeTrackDoubleFrees(void);
UINT TreeTrackOverflows(void);

#endif
