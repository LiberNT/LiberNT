/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Bind the debugger link before the first debug packet
 */

#define NOEXTAPI
#include <ntifs.h>
#include <arc/arc.h>
#include <windbgkd.h>
#include <libernt/kddll.h>
#include <kdlink.h>

const KD_LINK *
NTAPI
KdQueryDebugLink(VOID)
{
    static const KD_LINK Link =
    {
        KdDebuggerInitialize0, KdDebuggerInitialize1, KdSendPacket, KdReceivePacket,
        KdD0Transition, KdD3Transition, KdSave, KdRestore
    };
    return &Link;
}
