/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check interface and address dumps in a dual-NIC ARM64 guest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    struct ifaddrs *list, *link, *address;
    unsigned adapters = 0, loopback = 0, failures = 0;

    if (getifaddrs(&list))
    {
        perror("getifaddrs");
        return 1;
    }
    for (link = list; link; link = link->ifa_next)
    {
        struct sockaddr_ll *device = (void *)link->ifa_addr;
        int local = !!(link->ifa_flags & IFF_LOOPBACK);
        unsigned matches = 0;

        if (!device || device->sll_family != AF_PACKET)
            continue;
        if (!local && device->sll_halen != 6)
            continue;
        for (address = list; address; address = address->ifa_next)
        {
            struct sockaddr_in6 *v6 = (void *)address->ifa_addr;

            if (!v6 || v6->sin6_family != AF_INET6 || strcmp(address->ifa_name, link->ifa_name) != 0)
                continue;
            if (local ? IN6_IS_ADDR_LOOPBACK(&v6->sin6_addr) :
                (IN6_IS_ADDR_LINKLOCAL(&v6->sin6_addr) && v6->sin6_scope_id == (unsigned)device->sll_ifindex))
                ++matches;
        }
        printf("Interfaces %s index %d flags %x IPv6 matches %u\n", link->ifa_name, device->sll_ifindex,
               link->ifa_flags, matches);
        failures += !matches || device->sll_ifindex <= 0 || !(link->ifa_flags & IFF_UP);
        if (local)
            ++loopback;
        else
            ++adapters;
    }
    freeifaddrs(list);
    failures += adapters < 2;
    failures += loopback != 1;
    printf("Interfaces %u checks, %u failures\n", adapters + loopback + 2, failures);
    return failures != 0;
}
