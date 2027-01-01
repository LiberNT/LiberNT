/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARM64 performance counter ntdll reads is ordered after the loads that come first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/ntdll/rtl/arm64/perfctr.c"
#include <hostcheck.h>

/* A read of the counter may be done early, before the loads that come first, unless an ISB is in between */
static BOOLEAN Synchronized;
static ULONG Reads, Unordered;
LONG64 _ReadStatusReg(int Register)
{
    HOST_CHECK(Register == ARM64_SR_CNTVCT_EL0);
    Reads++;
    Unordered += !Synchronized;
    Synchronized = FALSE;
    return 1000;
}
VOID __isb(unsigned int Type) { Synchronized = TRUE; }

int main(void)
{
    KUSER_SHARED_DATA *Shared = (KUSER_SHARED_DATA *)SharedUserData;
    LARGE_INTEGER Counter;

    Shared->QpcData = RTL_ARM64_QPC_BYPASS_CONFIGURATION;
    Shared->QpcBias = 5;
    HOST_CHECK(RtlpArchQueryPerformanceCounter(&Counter) && Counter.QuadPart == 1005);
    HOST_CHECK(Reads == 1 && Unordered == 0);

    Shared->QpcData = 0;
    HOST_CHECK(!RtlpArchQueryPerformanceCounter(&Counter) && Reads == 1);
    return HOST_CHECK_DONE();
}
