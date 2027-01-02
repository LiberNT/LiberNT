/*
 * PROJECT:     LiberNT DNS API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Multicast DNS messages that advertise one DNS-SD service
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#define MDNS_MAX_MESSAGE 9000

typedef struct _MDNS_SERVICE
{
    const char *InstanceName;
    const char *HostName;
    const unsigned char *Ip4;
    const unsigned char *Ip6;
    unsigned short Port;
    unsigned short Priority;
    unsigned short Weight;
    unsigned int PropertyCount;
    char **Keys;
    char **Values;
    unsigned int Recent;
} MDNS_SERVICE;

int MdnsCheckService(const MDNS_SERVICE *Service, int Size);
int MdnsBuildProbe(const MDNS_SERVICE *Service, unsigned char *Out, int Size);
int MdnsBuildAnnouncement(const MDNS_SERVICE *Service, int Goodbye, unsigned char *Out, int Size);
int MdnsBuildResponse(const MDNS_SERVICE *Service, const unsigned char *Query, int QueryLength,
                      int Legacy, unsigned char *Out, int Size);
unsigned int MdnsResponseRecords(const MDNS_SERVICE *Service, const unsigned char *Query, int QueryLength);
int MdnsWantsUnicast(const unsigned char *Query, int QueryLength);
int MdnsProbeLoses(const MDNS_SERVICE *Service, const unsigned char *Message, int Length);
int MdnsIsConflict(const MDNS_SERVICE *Service, const unsigned char *Message, int Length);
