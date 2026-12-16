/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Process flag setters return the previous flag and leave the other flags alone
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/ke/procctrl.c"
#include <hostrt.h>

int main(void)
{
    static KPROCESS Process;
    BOOLEAN (NTAPI *Setters[])(PKPROCESS, BOOLEAN) = { KeSetDisableBoostProcess, KeSetAutoAlignmentProcess, KeSetCheckStackExtentsProcess };
    int Bits[] = { KPSF_DISABLE_BOOST_BIT, KPSF_AUTO_ALIGNMENT_BIT, KPSF_CHECK_STACK_EXTENTS_BIT };
    unsigned i;

    Process.Header.Type = ProcessObject;
    InitializeListHead(&Process.ThreadListHead);
    for (i = 0; i < sizeof(Bits) / sizeof(Bits[0]); ++i)
    {
        Process.ProcessFlags = 0x4000;
        HOST_CHECK(Setters[i](&Process, TRUE) == FALSE);
        HOST_CHECK_MSG(Process.ProcessFlags == (0x4000 | (1 << Bits[i])), "flags %#x after setting bit %d", Process.ProcessFlags, Bits[i]);
        HOST_CHECK(Setters[i](&Process, TRUE) == TRUE);
        HOST_CHECK(Setters[i](&Process, FALSE) == TRUE);
        HOST_CHECK_MSG(Process.ProcessFlags == 0x4000, "flags %#x after clearing bit %d", Process.ProcessFlags, Bits[i]);
        HOST_CHECK(Setters[i](&Process, FALSE) == FALSE);
    }
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
