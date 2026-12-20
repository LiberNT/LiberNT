/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Bind the debugger link before the first debug packet
 */

#include <ntoskrnl.h>
#include <internal/kdlink.h>
#include <kdboot.h>

static const KD_LINK KdpDefaultLink =
{
    KdDebuggerInitialize0, KdDebuggerInitialize1, KdSendPacket, KdReceivePacket,
    KdD0Transition, KdD3Transition, KdSave, KdRestore
};

const KD_LINK *KdpDebugLink = &KdpDefaultLink;

BOOLEAN
KdpExternalDebugger(VOID)
{
#ifdef _WINKD_
    return TRUE;
#else
    return KdpDebugLink != &KdpDefaultLink;
#endif
}

NTSTATUS
KdpSelectDebugLink(PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    KD_BOOT_DEBUGGER Selection = KdBootDebugger(LoaderBlock ? LoaderBlock->LoadOptions : NULL);

#ifndef _WINKD_
    const KD_LINK *Link;
#endif

    if (Selection == KdBootDefault)
        return STATUS_SUCCESS;
    if (Selection == KdBootLibernt)
        return KdpExternalDebugger() ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
    if (Selection == KdBootInvalid)
        return STATUS_INVALID_PARAMETER;

#ifndef _WINKD_
    Link = KdQueryDebugLink();
    if (Link == NULL)
        return STATUS_NOT_SUPPORTED;
    KdpDebugLink = Link;
#endif
    return STATUS_SUCCESS;
}
