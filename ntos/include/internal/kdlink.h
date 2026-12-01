/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Kernel debugger transport selected for this boot
 */

#pragma once

#include <libernt/kdlink.h>

extern const KD_LINK *KdpDebugLink;
BOOLEAN KdpExternalDebugger(VOID);
NTSTATUS KdpSelectDebugLink(PLOADER_PARAMETER_BLOCK LoaderBlock);
