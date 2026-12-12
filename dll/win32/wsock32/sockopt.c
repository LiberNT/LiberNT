/*
 * PROJECT:     LiberNT WinSock 1.1
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Socket options in their Winsock 1.1 numbering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <winsock2.h>
#include <ws2ipdef.h>

#define WS1_IP_MULTICAST_IF 2
#define WS1_IP_MULTICAST_TTL 3
#define WS1_IP_MULTICAST_LOOP 4
#define WS1_IP_ADD_MEMBERSHIP 5
#define WS1_IP_DROP_MEMBERSHIP 6
#define WS1_IP_TTL 7
#define WS1_IP_TOS 8
#define WS1_IP_DONTFRAGMENT 9

static INT
Ws1IpOption(INT Level, INT OptionName)
{
    if (Level != IPPROTO_IP)
        return OptionName;

    switch (OptionName)
    {
        case WS1_IP_MULTICAST_IF: return IP_MULTICAST_IF;
        case WS1_IP_MULTICAST_TTL: return IP_MULTICAST_TTL;
        case WS1_IP_MULTICAST_LOOP: return IP_MULTICAST_LOOP;
        case WS1_IP_ADD_MEMBERSHIP: return IP_ADD_MEMBERSHIP;
        case WS1_IP_DROP_MEMBERSHIP: return IP_DROP_MEMBERSHIP;
        case WS1_IP_TTL: return IP_TTL;
        case WS1_IP_TOS: return IP_TOS;
        case WS1_IP_DONTFRAGMENT: return IP_DONTFRAGMENT;
        default: return OptionName;
    }
}

INT
WINAPI
Ws1SetSockOpt(SOCKET Socket, INT Level, INT OptionName, const CHAR *OptionValue, INT OptionLength)
{
    return setsockopt(Socket, Level, Ws1IpOption(Level, OptionName), OptionValue, OptionLength);
}

INT
WINAPI
Ws1GetSockOpt(SOCKET Socket, INT Level, INT OptionName, CHAR *OptionValue, INT *OptionLength)
{
    return getsockopt(Socket, Level, Ws1IpOption(Level, OptionName), OptionValue, OptionLength);
}
