/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The lock and event calls of messagegate.h, counted by its test
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define FALSE 0
#define SRWLOCK_INIT {0}
#define DUPLICATE_SAME_ACCESS 2

typedef int BOOL;
typedef int LONG;
typedef unsigned int DWORD;
typedef struct EVENT *HANDLE;
typedef struct
{
    int Held;
} SRWLOCK;

void AcquireSRWLockExclusive(SRWLOCK *Lock);
void ReleaseSRWLockExclusive(SRWLOCK *Lock);
HANDLE GetCurrentProcess();
BOOL DuplicateHandle(HANDLE, HANDLE Source, HANDLE, HANDLE *Target, DWORD, BOOL, DWORD);
BOOL SetEvent(HANDLE Event);
BOOL CloseHandle(HANDLE Event);
