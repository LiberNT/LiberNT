/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that ARM64 generic timer reads and compare writes are synchronized
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/arm64/interrupt.c"
#include <hostrt.h>

/* A read of the counter may be done early, before the loads that come first, unless an ISB is in between */
static BOOLEAN Synchronized, Pending;
static ULONG Reads, Unordered, Writes;
static int LastWrite;
LONG64 _ReadStatusReg(int Register)
{
    HOST_CHECK(Register == ARM64_SR_CNTVCT_EL0 || Register == ARM64_SR_CNTPCT_EL0);
    Reads++;
    Unordered += !Synchronized;
    Synchronized = FALSE;
    return 1000;
}
VOID _WriteStatusReg(int Register, LONG64 Value)
{
    HOST_CHECK(Value == 1234);
    Writes++;
    Pending = TRUE;
    LastWrite = Register;
}
VOID __isb(unsigned int Type) { Synchronized = TRUE; Pending = FALSE; }

int main(void)
{
    BOOLEAN Virtual;

    for (Virtual = FALSE; Virtual <= TRUE; Virtual++)
    {
        KiArm64UseVirtualTimer = Virtual;
        Synchronized = FALSE;
        Reads = Unordered = Writes = 0;
        HOST_CHECK(KiArm64ReadCounter() == 1000);
        HOST_CHECK(Reads == 1 && Unordered == 0);

        KiArm64WriteTimerCompare(1234);
        HOST_CHECK(Writes == 1 && LastWrite == (Virtual ? ARM64_SR_CNTV_CVAL_EL0 : ARM64_SR_CNTP_CVAL_EL0) && !Pending);
    }
    return HOST_CHECK_DONE();
}
