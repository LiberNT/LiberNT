/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet identifiers and diagnostic output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"


#if DBG
VOID
DisplayIPPacket(PIP_PACKET Packet)
{
    ASSERT(Packet);
    DbgPrint("IPv%u packet %u bytes (%u header)\n", Packet->Type, Packet->TotalSize, Packet->HeaderSize);
}
#endif
