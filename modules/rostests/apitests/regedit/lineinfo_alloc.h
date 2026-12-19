/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation tracking for the regedit LINE_INFO lifetime test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef LINEINFO_ALLOC_H
#define LINEINFO_ALLOC_H

#include <windows.h>

LPVOID WINAPI LineinfoAllocHeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes);
BOOL WINAPI LineinfoAllocHeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem);
LPWSTR LineinfoAllocWcsdup(const WCHAR *String);
void LineinfoAllocFree(void *Memory);

void LineinfoAllocReset(void);
UINT LineinfoAllocCount(BOOL Names);
UINT LineinfoAllocFreeCount(BOOL Names);
UINT LineinfoAllocActiveCount(BOOL Names);
UINT LineinfoAllocInvalidFrees(void);
UINT LineinfoAllocDoubleFrees(void);
UINT LineinfoAllocWrongAllocatorFrees(void);
UINT LineinfoAllocOverflows(void);

#endif
