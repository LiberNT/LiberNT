/*
 * PROJECT:     LiberNT Windows Sockets Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the helper sets up when it is loaded and gives back when it is unloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MOST_BUCKETS         256
#define MOST_CLIENT_BUCKETS  32
#define LEAST_SERVER_BUCKETS 32
#define LEAST_CLIENT_BUCKETS 8
#define DEFAULT_SPIN_COUNT   2000
#define MOST_SPIN_COUNT      8000

HANDLE GlobalHeap;
BOOL Ws2helpInitialized;
static CRITICAL_SECTION StartupLock;

static void
ReadSetting(HKEY Key, LPCSTR Name, PDWORD Value)
{
    DWORD Setting, Size = sizeof(Setting);

    if (RegQueryValueExA(Key, Name, NULL, NULL, (LPBYTE)&Setting, &Size) == ERROR_SUCCESS)
        *Value = Setting;
}

/* The table of handles has a power of two of buckets, the highest one that the setting contains */
/* Each setting has a default, so this does not fail */
static BOOL
ReadSettings(void)
{
    NT_PRODUCT_TYPE Product;
    SYSTEM_INFO System;
    DWORD Setting, Buckets, Least, Most, SpinCount;
    BOOL Client;
    HKEY Key;

    Client = !RtlGetNtProductType(&Product) || Product == NtProductWinNt;
    Least = Client ? LEAST_CLIENT_BUCKETS : LEAST_SERVER_BUCKETS;
    Most = Client ? MOST_CLIENT_BUCKETS : MOST_BUCKETS;
    Setting = Least;

    GetSystemInfo(&System);
    SpinCount = System.dwNumberOfProcessors > 1 ? DEFAULT_SPIN_COUNT : 0;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Winsock2\\Parameters", 0,
                      KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        ReadSetting(Key, "Ws2_32NumHandleBuckets", &Setting);
        if (System.dwNumberOfProcessors > 1)
            ReadSetting(Key, "Ws2_32SpinCount", &SpinCount);

        RegCloseKey(Key);
    }

    Buckets = MOST_BUCKETS;
    while (Buckets && !(Buckets & Setting))
        Buckets >>= 1;

    gHandleToIndexMask = min(max(Buckets, Least), Most) - 1;
    gdwSpinCount = min(SpinCount, MOST_SPIN_COUNT);
    return TRUE;
}

DWORD
WINAPI
Ws2helpInitialize(VOID)
{
    EnterCriticalSection(&StartupLock);
    if (!Ws2helpInitialized)
    {
        Ws2helpInitialized = ReadSettings();
    }

    LeaveCriticalSection(&StartupLock);
    return ERROR_SUCCESS;
}

/* The entry point of ws2_32 calls this when it is loaded and unloaded, not at the end of the process */
BOOL
APIENTRY
Ws2HelpDllMain(HANDLE Module, DWORD Reason, LPVOID Reserved)
{
    HANDLE Heap = GetProcessHeap();

    if (Reason == DLL_PROCESS_ATTACH)
    {
        InitializeCriticalSection(&StartupLock);
        GlobalHeap = Heap;
    }
    else if (Reason == DLL_PROCESS_DETACH)
    {
        DeleteCriticalSection(&StartupLock);
    }

    return TRUE;
}
