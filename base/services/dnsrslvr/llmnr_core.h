/*
 * PROJECT:     LiberNT DNS Resolver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LLMNR: the query and the reply on the wire, with no OS
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The LLMNR packet (RFC 4795: a DNS message with one question, class IN) as functions of
 * (buffer, length): the question's encoding, the name matcher the responder uses (llmnr.c), the
 * query the SMB client engine's connect path sends and the reply it parses (smbc/resolve.c).
 * Everything compiles natively for the host test (hosttest/), as the engine's discovery_core.h
 * does. A single-label name is the only name LLMNR carries: one label, then the root, compared
 * without regard to case. Every length is explicit; a truncated or oversized packet is refused,
 * never read past its end.
 */
#ifndef _LLMNR_CORE_H_
#define _LLMNR_CORE_H_

#include <string.h>

#define LLMNR_PORT            5355
#define LLMNR_GROUP4          0xe00000fc    /* 224.0.0.252, network byte order as htonl makes it */
#define LLMNR_LABEL_MAX       63
#define LLMNR_QUERY_MAX       512           /* the query the client builds */
#define LLMNR_PACKET_MAX      1500          /* the reply the client accepts at most */
#define LLMNR_ANSWERS_MAX     64            /* the answers one reply may carry */

#define LLMNR_TYPE_A          1
#define LLMNR_TYPE_AAAA       28
#define LLMNR_CLASS_IN        1

static inline int
LlmnrLower(int Ch)
{
    return Ch >= 'A' && Ch <= 'Z' ? Ch + ('a' - 'A') : Ch;
}

/* the length of Name when it is a single label (1 to 63 ASCII characters: no dot, no separator,
 * nothing a host name cannot hold); 0 otherwise */
static inline size_t
LlmnrLabelLength(const char *Name)
{
    size_t Length = strlen(Name), i;

    if (Length == 0 || Length > LLMNR_LABEL_MAX)
        return 0;
    for (i = 0; i < Length; i++)
    {
        unsigned char Ch = (unsigned char)Name[i];

        if (Ch <= 0x20 || Ch >= 0x7f || Ch == '.' || Ch == '\\' || Ch == '/' || Ch == ':' || Ch == '*' ||
            Ch == '?' || Ch == '[' || Ch == ']' || Ch == '"' || Ch == '<' || Ch == '>' || Ch == '|' || Ch == ',')
            return 0;
    }
    return Length;
}

/* the question for Name appended at Buf[Used]: the label, the root, Type and Class; the new
 * Used, or 0 when Name is not a single label or the question does not fit */
static inline size_t
LlmnrAppendQuestion(unsigned char *Buf, size_t Cap, size_t Used, const char *Name, unsigned short Type)
{
    size_t Length = LlmnrLabelLength(Name);

    if (Length == 0 || Used > Cap || Cap - Used < Length + 2 + 4)
        return 0;
    Buf[Used++] = (unsigned char)Length;
    memcpy(Buf + Used, Name, Length);
    Used += Length;
    Buf[Used++] = 0;
    Buf[Used++] = (unsigned char)(Type >> 8);
    Buf[Used++] = (unsigned char)Type;
    Buf[Used++] = 0;
    Buf[Used++] = LLMNR_CLASS_IN;
    return Used;
}

/* the query for Name (an A record unless Type says otherwise): the header (Id, no flags: a
 * query that asks for no recursion) and the question; its length, or 0 */
static inline size_t
LlmnrBuildQuery(unsigned char *Buf, size_t Cap, const char *Name, unsigned short Type, unsigned short Id)
{
    if (Cap < 12)
        return 0;
    memset(Buf, 0, 12);
    Buf[0] = (unsigned char)(Id >> 8);
    Buf[1] = (unsigned char)Id;
    Buf[5] = 1;                       /* QDCOUNT */
    return LlmnrAppendQuestion(Buf, Cap, 12, Name, Type);
}

/* the query (or the reply's question) at Packet[*Pos] asks for Host: one label equal to Host
 * without regard to case, then the root; *Pos moves past the name. The responder's test and the
 * client's: one matcher for both sides. */
static inline int
LlmnrNameMatches(const unsigned char *Packet, int Length, int *Pos, const char *Host)
{
    int Position = *Pos, i;
    unsigned char Label;

    if (Position < 0 || Position >= Length || Host == NULL)
        return 0;
    Label = Packet[Position];
    if (Label == 0 || Label > LLMNR_LABEL_MAX || Position + 1 + Label >= Length)
        return 0;
    if (Packet[Position + 1 + Label] != 0 || Label != (unsigned char)strlen(Host))
        return 0;
    for (i = 0; i < Label; i++)
    {
        if (LlmnrLower(Packet[Position + 1 + i]) != LlmnrLower(Host[i]))
            return 0;
    }
    *Pos = Position + 1 + Label + 1;
    return 1;
}

/* the reply to the query (Id) for Name: 0 with the IPv4 address in Address when the packet is a
 * response to that exact query (the id, the question: the name and the A type) carrying an A
 * record for the name, -1 otherwise: not a response, another id, an error, a truncated message,
 * another question, or no A record among the answers. The owner name of an answer is a pointer
 * (not followed: RFC 4795 replies point at the question) or the name itself. */
static inline int
LlmnrParseAddress(const unsigned char *Packet, size_t Length, unsigned short Id, const char *Name,
                  unsigned char Address[4])
{
    size_t Answers, i, Pos = 12;
    int Question;

    if (Length < 12 || Length > LLMNR_PACKET_MAX)
        return -1;
    if ((Packet[2] & 0x80) == 0 || (Packet[2] & 0x7a) || (Packet[3] & 0x0f))
        return -1;                    /* QR set, opcode 0, not truncated (AA and RD are the responder's), RCODE 0 */
    if ((((unsigned short)Packet[0] << 8) | Packet[1]) != Id)
        return -1;
    if (Packet[4] != 0 || Packet[5] != 1)
        return -1;                    /* the one question asked */
    Answers = (((size_t)Packet[6] << 8) | Packet[7]);
    if (Answers == 0 || Answers > LLMNR_ANSWERS_MAX)
        return -1;
    Question = 12;
    if (!LlmnrNameMatches(Packet, (int)Length, &Question, Name))
        return -1;
    Pos = (size_t)Question;
    if (Pos + 4 > Length || Packet[Pos] != 0 || Packet[Pos + 1] != LLMNR_TYPE_A ||
        Packet[Pos + 2] != 0 || Packet[Pos + 3] != LLMNR_CLASS_IN)
        return -1;
    Pos += 4;
    for (i = 0; i < Answers; i++)
    {
        unsigned short Type, Class, RdLength;

        if (Pos >= Length)
            return -1;
        if ((Packet[Pos] & 0xc0) == 0xc0)
        {
            if (Pos + 2 > Length)
                return -1;
            Pos += 2;
        }
        else
        {
            int Owner = (int)Pos;

            if (!LlmnrNameMatches(Packet, (int)Length, &Owner, Name))
                return -1;
            Pos = (size_t)Owner;
        }
        if (Pos + 10 > Length)
            return -1;
        Type = (unsigned short)((Packet[Pos] << 8) | Packet[Pos + 1]);
        Class = (unsigned short)((Packet[Pos + 2] << 8) | Packet[Pos + 3]);
        RdLength = (unsigned short)((Packet[Pos + 8] << 8) | Packet[Pos + 9]);
        Pos += 10;
        if (Pos + RdLength > Length)
            return -1;
        if (Type == LLMNR_TYPE_A && Class == LLMNR_CLASS_IN && RdLength == 4)
        {
            memcpy(Address, Packet + Pos, 4);
            return 0;
        }
        Pos += RdLength;
    }
    return -1;
}

#endif /* _LLMNR_CORE_H_ */
