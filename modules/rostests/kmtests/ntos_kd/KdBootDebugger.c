/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Kernel debugger and transport selection at boot
 */

#include <kmt_test.h>
#include <libernt/kdboot.h>

START_TEST(KdBootDebugger)
{
    static const struct
    {
        PCSTR Options;
        KD_BOOT_DEBUGGER Expected;
    } Cases[] =
    {
        {NULL, KdBootDefault},
        {" DEBUGPORT=COM1", KdBootDefault},
        {"DEBUG DEBUGGER=LIBERNT DEBUGPORT=NET DEBUGPORT=COM1", KdBootLibernt},
        {"/debug /debugger=windbg /debugport=com2", KdBootWinDbgSerial},
        {"DEBUGGER=WINDBG\tDEBUGPORT=NET", KdBootWinDbgNet},
        {"DEBUGPORT=NET DEBUGGER=WINDBG NODEBUG", KdBootDefault},
        {"XDEBUGGER=WINDBG DEBUGPORT=NET", KdBootDefault},
        {"DEBUGGER=WINDBG", KdBootInvalid},
        {"DEBUGGER=WINDBG DEBUGPORT=COM0", KdBootInvalid},
        {"DEBUGGER=WINDBG DEBUGPORT=COM1a", KdBootInvalid},
        {"DEBUGGER=WINDBG DEBUGPORT=COM1,NET", KdBootInvalid},
        {"DEBUGGER=WINDBG DEBUGPORT=COM1 DEBUGPORT=NET", KdBootInvalid},
        {"DEBUGGER=WINDBG2 DEBUGPORT=COM1", KdBootInvalid},
        {"DEBUGGER=WINDBG DEBUGGER=LIBERNT DEBUGPORT=COM1", KdBootInvalid},
        {"DEBUGGER=BAD NODEBUG", KdBootDefault}
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        KD_BOOT_DEBUGGER Actual = KdBootDebugger(Cases[i].Options);
        ok(Actual == Cases[i].Expected, "case %lu: expected %u, got %u\n", i, Cases[i].Expected, Actual);
    }
}
