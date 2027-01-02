/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network adapter samples and interface counter baselines
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <netioapi.h>

static inline void TmSampleAdapters(NetworkSample& sample, const MIB_IF_ROW2* rows,
                                    DWORD count, double seconds,
                                    void (*refresh)(const MIB_IF_ROW2*, NetSnapshot*))
{
    Vec<NetSnapshot>& next = sample.scratch;
    next.Clear();
    if (!rows || count > MAXLONG / sizeof(NetSnapshot) || !next.Reserve((int)count))
    {
        sample.available = FALSE;
        return;
    }

    double received = 0, sent = 0;
    for (DWORD i = 0; i < count; ++i)
    {
        const MIB_IF_ROW2& row = rows[i];
        if (row.Type == MIB_IF_TYPE_LOOPBACK || row.Type == IF_TYPE_TUNNEL)
            continue;

        int slot = next.n;
        if (slot >= sample.adapters.n || sample.adapters[slot].luid != row.InterfaceLuid.Value)
            slot = sample.Find(row.InterfaceLuid.Value);
        const NetSnapshot* old = slot >= 0 ? &sample.adapters[slot] : NULL;
        NetSnapshot& net = next[next.n++];
        if (old)
            net = *old;
        else
            ZeroMemory(&net, sizeof(net));

        net.luid = row.InterfaceLuid.Value;
        net.ifIndex = row.InterfaceIndex;
        net.connected = row.OperStatus == IfOperStatusUp;
        BOOL continuous = old && sample.available && old->connected && net.connected;
        net.recvBps = continuous ? TmOctetRate(row.InOctets, old->prevIn, seconds) : 0;
        net.sendBps = continuous ? TmOctetRate(row.OutOctets, old->prevOut, seconds) : 0;
        net.prevIn = row.InOctets;
        net.prevOut = row.OutOctets;
        net.hRecv.Push((float)net.recvBps);
        net.hSend.Push((float)net.sendBps);
        received += net.recvBps;
        sent += net.sendBps;
        if (!old || !sample.available || net.connected != old->connected ||
            net.ifIndex != old->ifIndex || ++net.metadataAge > 30)
        {
            net.metadataAge = 0;
            refresh(&row, &net);
        }
    }
    sample.adapters.Swap(next);
    sample.recvBps = received;
    sample.sendBps = sent;
    sample.available = TRUE;
}
