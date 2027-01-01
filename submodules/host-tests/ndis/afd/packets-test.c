/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify completion byte counts when a datagram send fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "transmit.h"

static VOID
CheckCompletion(ULONG Fail, ULONG_PTR Expected)
{
    AFD_TRANSMIT_PACKET_ELEMENT_INFO Elements[2] = {{0}};
    AFD_TRANSMIT_PACKETS_INFO Info = {0};
    IO_STATUS_BLOCK Iosb;

    Elements[0].Address = (ULONG_PTR)"abc";
    Elements[0].Length = 3;
    Elements[0].Flags = AFD_TP_ELEMENT_MEMORY | AFD_TP_ELEMENT_EOP;
    Elements[1].Address = (ULONG_PTR)"de";
    Elements[1].Length = 2;
    Elements[1].Flags = AFD_TP_ELEMENT_MEMORY;
    Info.Elements = (ULONG_PTR)Elements;
    Info.ElementCount = RTL_NUMBER_OF(Elements);

    OpenSocket(TRUE);
    FailAt = Fail;
    Iosb = Transmit(AfdTransmitPackets, &Info, sizeof(Info));
    HOST_CHECK(Sends == (Fail ? Fail : 2));
    HOST_CHECK(Iosb.Status == (Fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS));
    HOST_CHECK_MSG(Iosb.Information == Expected, "failed send %u, completed %zu bytes, expected %zu", Fail,
                   (size_t)Iosb.Information, (size_t)Expected);
    HOST_CHECK(SentBytes == Expected && !memcmp(Sent, "abcde", Expected));
}

int main(void)
{
    CheckCompletion(0, 5);
    CheckCompletion(1, 0);
    CheckCompletion(2, 3);
    return HOST_CHECK_DONE();
}
