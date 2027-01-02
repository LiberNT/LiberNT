/*
 * PROJECT:     LiberNT verification kit
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application-verifier lane positive control: proves the verifier chain loaded in-process
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

// Application-verifier lane canary: exercises exactly the API families the
// Basics layers watch (heap, handles, locks, threads) and proves in-process
// that the verifier chain actually loaded: ntdll loads verifier.dll, which
// loads the provider DLLs for the armed layers, before main() runs. Without
// that proof an empty export.xml cannot distinguish "verified clean" from
// "verifier never attached". Exits 0 only when clean AND verified-in-process.
#include <windows.h>
#include <stdio.h>

int main(void) {
    HMODULE core = GetModuleHandleW(L"verifier.dll");
    HMODULE basics = GetModuleHandleW(L"vfbasics.dll");
    printf("avcanary: verifier.dll=%s vfbasics.dll=%s\n",
           core ? "loaded" : "ABSENT", basics ? "loaded" : "ABSENT");

    for (int i = 0; i < 200; i++) {
        void *p = HeapAlloc(GetProcessHeap(), 0, 4096);
        if (!p) return 1;
        memset(p, i, 4096);
        HeapFree(GetProcessHeap(), 0, p);
    }
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!event) return 2;
    SetEvent(event);
    WaitForSingleObject(event, 0);
    CloseHandle(event);
    CRITICAL_SECTION cs;
    InitializeCriticalSection(&cs);
    EnterCriticalSection(&cs);
    LeaveCriticalSection(&cs);
    DeleteCriticalSection(&cs);
    HANDLE thread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)Sleep, (LPVOID)1, 0, NULL);
    if (thread) {
        WaitForSingleObject(thread, 2000);
        CloseHandle(thread);
    }
    if (!core) {
        printf("avcanary: verifier core not in process\n");
        return 3;
    }
    printf("avcanary: clean\n");
    return 0;
}
