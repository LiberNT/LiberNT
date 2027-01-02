/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the multicast DNS messages of the DNS API
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "dll/win32/dnsapi/mdns.c"
#include <hostcheck.h>
#include <stdlib.h>

static char *Keys[] = { "path", "flag" };
static char *Values[] = { "/x", NULL };
static const unsigned char Address[4] = { 192, 0, 2, 1 };

static MDNS_SERVICE Service =
{
    "My.App._libernt-test._tcp.local", "host.local", Address, NULL, 50123, 7, 9, 2, Keys, Values
};

/* Parses from an exact-size copy, so the sanitizers see any read past the end */
static int
Respond(const unsigned char *Query, int Length, int Legacy, unsigned char *Out)
{
    unsigned char *Copy = malloc(Length ? Length : 1);
    int Result;

    memcpy(Copy, Query, Length);
    Result = MdnsBuildResponse(&Service, Copy, Length, Legacy, Out, MDNS_MAX_MESSAGE);
    MdnsIsConflict(&Service, Copy, Length);
    free(Copy);
    return Result;
}

int main(void)
{
    static const unsigned char Ptr[] =
        "\x12\x34\0\0\0\1\0\0\0\0\0\0"
        "\x0d_LiberNT-test\x04_tcp\x05local\0\0\x0c\0\1";
    static const unsigned char Other[] =
        "\0\0\0\0\0\1\0\0\0\0\0\0\x05_http\x04_tcp\x05local\0\0\x0c\0\1";
    static const unsigned char Loop[] = "\0\0\0\0\0\1\0\0\0\0\0\0\xc0\x0c\0\x0c\0\1";
    unsigned char Out[MDNS_MAX_MESSAGE], Message[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Moved = Service;
    int Length, i, j;

    Length = Respond(Ptr, sizeof(Ptr) - 1, 1, Out);
    HOST_CHECK(Length > 0);
    HOST_CHECK((Read16(Out)) == 0x1234);
    HOST_CHECK((Read16(Out + 2)) == 0x8400);
    HOST_CHECK((Read16(Out + 4)) == 1);
    HOST_CHECK((Read16(Out + 6)) == 1);
    HOST_CHECK((Read16(Out + 10)) == 3);

    Length = Respond(Ptr, sizeof(Ptr) - 1, 0, Out);
    HOST_CHECK((Read16(Out)) == 0);
    HOST_CHECK((Read16(Out + 4)) == 0);

    HOST_CHECK((Respond(Other, sizeof(Other) - 1, 0, Out)) == 0);
    HOST_CHECK((Respond(Loop, sizeof(Loop) - 1, 0, Out)) == 0);

    for (i = 0; i < (int)sizeof(Ptr) - 1; i++)
        HOST_CHECK((Respond(Ptr, i, 1, Out)) == 0);

    Length = MdnsBuildAnnouncement(&Service, 0, Message, sizeof(Message));
    HOST_CHECK(Length > 0);
    HOST_CHECK((Read16(Message + 6)) == 5);
    HOST_CHECK((MdnsIsConflict(&Service, Message, Length)) == 0);
    Moved.Port++;
    HOST_CHECK((MdnsIsConflict(&Moved, Message, Length)) == 1);
    for (i = 0; i < Length; i++)
        Respond(Message, i, 0, Out);
    for (i = 12; i < Length; i++)
    {
        for (j = 0; j < 4; j++)
        {
            unsigned char Saved = Message[i];

            Message[i] = (unsigned char)(j == 0 ? 0xc0 : j == 1 ? 0xff : j == 2 ? 0x3f : 0);
            Respond(Message, Length, 0, Out);
            Message[i] = Saved;
        }
    }

    HOST_CHECK((MdnsBuildAnnouncement(&Service, 1, Out, sizeof(Out)) > 0) == 1);
    HOST_CHECK((Read16(Out + 6)) == 3);
    HOST_CHECK(MdnsBuildProbe(&Service, Out, sizeof(Out)) > 0);
    HOST_CHECK((Read16(Out + 8)) == 1);
    HOST_CHECK((MdnsBuildAnnouncement(&Service, 0, Out, Length - 1)) == 0);
    HOST_CHECK((MdnsCheckService(&Service, MDNS_MAX_MESSAGE)) == 1);

    Moved.InstanceName = "My.App._libernt-test._TCP.local";
    HOST_CHECK((MdnsCheckService(&Moved, MDNS_MAX_MESSAGE)) == 1);
    Moved.InstanceName = "no-service-type.local";
    HOST_CHECK((MdnsCheckService(&Moved, MDNS_MAX_MESSAGE)) == 0);
    Moved = Service;
    Moved.HostName = "";
    HOST_CHECK((MdnsCheckService(&Moved, MDNS_MAX_MESSAGE)) == 0);

    return HOST_CHECK_DONE();
}
