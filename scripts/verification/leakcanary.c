/*
 * PROJECT:     LiberNT verification kit
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     umdh lane positive control: leaks a recognizable allocation stream on a timer
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

// positive-control leak canary for the umdh lane: allocates a recognizable
// stream of heap blocks and then idles, so two snapshots bracket real growth.
// HeapAlloc on the process heap directly: UMDH's user-stack-tracked capture
// keys on the NT heap manager, and the CRT malloc layer is an unnecessary
// variable in a control whose only job is to leak provably. Self-reporting:
// every phase is printed and flushed, because a control that cannot account
// for its own execution cannot falsify a broken capture pipeline.
#include <windows.h>
#include <stdio.h>
int main(void) {
    HANDLE heap = GetProcessHeap();
    int ok1 = 0, ok2 = 0;
    printf("leakcanary up\n");
    fflush(stdout);
    for (int i = 0; i < 200; i++) {
        void *p = HeapAlloc(heap, 0, 4096);
        if (p) { memset(p, 1, 4096); ok1++; }  // touch it so the pages commit
    }
    printf("leakcanary burst1 done: %d/200 blocks\n", ok1);
    fflush(stdout);
    // second phase marker: allocate another burst after a pause, so the
    // before/after snapshots straddle visible growth
    Sleep(12000);
    for (int i = 0; i < 200; i++) {
        void *p = HeapAlloc(heap, 0, 4096);
        if (p) { memset(p, 2, 4096); ok2++; }
    }
    printf("leakcanary burst2 done: %d/200 blocks\n", ok2);
    fflush(stdout);
    for (;;) Sleep(10000);
    return 0;
}
