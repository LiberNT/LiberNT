/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The LLMNR question the SMB engine asks and the answers it takes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/dnsrslvr/llmnr_core.h"
#include <stdio.h>
#include <hostcheck.h>

#define CHECK(Name, Condition) \
    do { \
        int Holds = (Condition) != 0; \
        if (!Holds) \
            printf("%s\n", Name); \
        HOST_CHECK(Holds); \
    } while (0)

/* a reply as the responder builds it (llmnr.c): the query's question
 * copied, one answer pointing at it; Flags replaces byte 2 */
static size_t
BuildReply(unsigned char *Out, const unsigned char *Query, size_t QueryLength, const char *QuestionName,
           unsigned short Flags, unsigned char AnswerType, const unsigned char *Rdata, unsigned short RdLength)
{
    size_t Used = 12, NameLength = strlen(QuestionName);

    memcpy(Out, Query, 12);
    Out[2] = (unsigned char)(Flags >> 8);
    Out[3] = (unsigned char)Flags;
    Out[6] = 0;
    Out[7] = 1;
    Out[8] = Out[9] = Out[10] = Out[11] = 0;
    Out[Used++] = (unsigned char)NameLength;
    memcpy(Out + Used, QuestionName, NameLength);
    Used += NameLength;
    Out[Used++] = 0;
    Out[Used++] = 0;
    Out[Used++] = 1;
    Out[Used++] = 0;
    Out[Used++] = 1;
    Out[Used++] = 0xc0;
    Out[Used++] = 0x0c;
    Out[Used++] = 0;
    Out[Used++] = AnswerType;
    Out[Used++] = 0;
    Out[Used++] = 1;
    Out[Used++] = 0;
    Out[Used++] = 0;
    Out[Used++] = 0;
    Out[Used++] = 30;
    Out[Used++] = (unsigned char)(RdLength >> 8);
    Out[Used++] = (unsigned char)RdLength;
    memcpy(Out + Used, Rdata, RdLength);
    Used += RdLength;
    (void)QueryLength;
    return Used;
}

static void
CodecCases(void)
{
    static const unsigned char Expected[] = {
        0x12, 0x34, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 5, 'w', 'i', 'n', 'p', 'c', 0, 0, 1, 0, 1 };
    static const unsigned char Address4[4] = { 10, 0, 2, 2 };
    static const unsigned char Address16[16] = { 0xfe, 0x80 };
    unsigned char Query[LLMNR_QUERY_MAX], Packet[LLMNR_PACKET_MAX], Out[4], Long[70];
    size_t Length, Reply;
    char *LongName;
    int Pos;

    Length = LlmnrBuildQuery(Query, sizeof(Query), "winpc", LLMNR_TYPE_A, 0x1234);
    CHECK("query: the bytes on the wire", Length == sizeof(Expected) && memcmp(Query, Expected, Length) == 0);

    memset(Long, 'a', sizeof(Long));
    LongName = (char *)Long;
    LongName[63] = 0;
    CHECK("query: a 63-character label is a label", LlmnrBuildQuery(Query, sizeof(Query), LongName, LLMNR_TYPE_A, 1) == 12 + 65 + 4);
    LongName[63] = 'a';
    LongName[64] = 0;
    CHECK("query: 64 characters is not a label", LlmnrBuildQuery(Query, sizeof(Query), LongName, LLMNR_TYPE_A, 1) == 0);
    CHECK("query: a dotted name is not asked", LlmnrBuildQuery(Query, sizeof(Query), "a.b", LLMNR_TYPE_A, 1) == 0);
    CHECK("query: an empty name is not asked", LlmnrBuildQuery(Query, sizeof(Query), "", LLMNR_TYPE_A, 1) == 0);
    CHECK("query: a separator is not a label", LlmnrBuildQuery(Query, sizeof(Query), "win pc", LLMNR_TYPE_A, 1) == 0 &&
          LlmnrBuildQuery(Query, sizeof(Query), "win\\pc", LLMNR_TYPE_A, 1) == 0 &&
          LlmnrBuildQuery(Query, sizeof(Query), "win:pc", LLMNR_TYPE_A, 1) == 0 &&
          LlmnrBuildQuery(Query, sizeof(Query), "winpc.", LLMNR_TYPE_A, 1) == 0);
    CHECK("query: it does not fit, it is not written", LlmnrBuildQuery(Query, sizeof(Expected) - 1, "winpc", LLMNR_TYPE_A, 1) == 0 &&
          LlmnrBuildQuery(Query, 11, "winpc", LLMNR_TYPE_A, 1) == 0);
    CHECK("query: it fits exactly", LlmnrBuildQuery(Query, sizeof(Expected), "winpc", LLMNR_TYPE_A, 1) == sizeof(Expected));

    Length = LlmnrBuildQuery(Query, sizeof(Query), "winpc", LLMNR_TYPE_A, 0x1234);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_A, Address4, 4);
    memset(Out, 0, sizeof(Out));
    CHECK("reply: the responder's answer gives the address", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == 0 &&
          memcmp(Out, Address4, 4) == 0);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8080, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: a responder's AA and RA bits are accepted", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == 0);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8200, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: a truncated reply is refused", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8003, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: an error code is refused", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: another id is not our answer", LlmnrParseAddress(Packet, Reply, 0x1235, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x0000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: a query is not a reply", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_A, Address4, 4);
    Packet[7] = 0;
    CHECK("reply: no answer is not an answer", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "nasbox", 0x8000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: another name is not our answer", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "WINPC", 0x8000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: the name matches without regard to case", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == 0);
    Length = LlmnrBuildQuery(Query, sizeof(Query), "WinPC", LLMNR_TYPE_A, 0x1234);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: a query in upper case, a reply in lower", LlmnrParseAddress(Packet, Reply, 0x1234, "WinPC", Out) == 0);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_AAAA, Address16, 16);
    CHECK("reply: an AAAA answer is not an address", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_A, Address4, 4);
    CHECK("reply: a packet cut inside the address is refused", LlmnrParseAddress(Packet, Reply - 1, 0x1234, "winpc", Out) == -1);
    CHECK("reply: a packet cut inside the header is refused", LlmnrParseAddress(Packet, 11, 0x1234, "winpc", Out) == -1);
    CHECK("reply: an oversized packet is refused", LlmnrParseAddress(Packet, LLMNR_PACKET_MAX + 1, 0x1234, "winpc", Out) == -1);
    Packet[5] = 0;
    CHECK("reply: a reply without the question is refused", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == -1);

    /* two answers, the A record second: the owner name inline the first time, a pointer the second */
    Reply = BuildReply(Packet, Query, Length, "winpc", 0x8000, LLMNR_TYPE_AAAA, Address16, 16);
    Packet[7] = 2;
    Packet[Reply++] = 5;
    memcpy(Packet + Reply, "winpc", 5);
    Reply += 5;
    Packet[Reply++] = 0;
    Packet[Reply++] = 0;
    Packet[Reply++] = 1;
    Packet[Reply++] = 0;
    Packet[Reply++] = 1;
    Packet[Reply++] = 0;
    Packet[Reply++] = 0;
    Packet[Reply++] = 0;
    Packet[Reply++] = 30;
    Packet[Reply++] = 0;
    Packet[Reply++] = 4;
    memcpy(Packet + Reply, Address4, 4);
    Reply += 4;
    CHECK("reply: the A record behind an AAAA record, named inline", LlmnrParseAddress(Packet, Reply, 0x1234, "winpc", Out) == 0 &&
          memcmp(Out, Address4, 4) == 0);

    /* the matcher the responder uses */
    Pos = 12;
    CHECK("matcher: the responder's name", LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "winpc") && Pos == 19);
    Pos = 12;
    CHECK("matcher: without regard to case", LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "WINPC"));
    Pos = 12;
    CHECK("matcher: another name", !LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "winpx"));
    Pos = 12;
    CHECK("matcher: a longer name", !LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "winpc2"));
    Pos = 12;
    CHECK("matcher: a name that is cut", !LlmnrNameMatches(Expected, 16, &Pos, "winpc"));
    Pos = 12;
    CHECK("matcher: past the end", !LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "") &&
          (Pos = 19, !LlmnrNameMatches(Expected, (int)sizeof(Expected), &Pos, "winpc")));
}

int main(void)
{
    CodecCases();
    return HOST_CHECK_DONE();
}
