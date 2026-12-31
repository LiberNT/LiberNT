/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Damaged referrals, folder listings and search answers are refused or read within their bounds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <string.h>
#define _strdup strdup
#define _strnicmp strncasecmp
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>

static PWSTR HostDuplicate(PCWSTR Text)
{
    size_t Bytes = (wcslen(Text) + 1) * sizeof(WCHAR);
    PWSTR Copy = malloc(Bytes);

    return Copy != NULL ? memcpy(Copy, Text, Bytes) : NULL;
}
#define _wcsdup HostDuplicate

#include "base/services/smbc/dfs.c"
#include "base/services/smbc/names.c"
#include "base/services/smbc/discovery.c"
#include <hostcheck.h>

#define CHECK HOST_CHECK
#define ROUNDS 40000
#define ROOM   4096
#define ID     "urn:uuid:0a0b0c0d-1111-2222-3333-444455556666"
#define HEAD(Action) \
    "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\"" \
    " xmlns:x=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"><e:Header><w:Action>http://schemas.xmlsoap.org/" Action \
    "</w:Action><w:RelatesTo>" ID "</w:RelatesTo></e:Header><e:Body>"
#define MATCH(Number) \
    "<x:ProbeMatch><w:EndpointReference><w:Address>urn:uuid:" Number "</w:Address></w:EndpointReference>" \
    "<x:XAddrs>http://192.0.2.1:5357/" Number " http://[fe80::1]:5357/</x:XAddrs><x:MetadataVersion>1</x:MetadataVersion></x:ProbeMatch>"

static const char Matches[] =
    HEAD("ws/2005/04/discovery/ProbeMatches") "<x:ProbeMatches>" MATCH("1") MATCH("2") "</x:ProbeMatches></e:Body></e:Envelope>";
static const char Device[] =
    HEAD("ws/2004/09/transfer/GetResponse") "<p:ThisDevice><p:FriendlyName>A &amp; B &#x5d0;</p:FriendlyName></p:ThisDevice>"
    "<p:Host><p:Computer>BOX/Workgroup:HOME</p:Computer></p:Host></e:Body></e:Envelope>";
static ULONGLONG Seed;
static ULONG Taken;

VOID SmbcLog(const char *Format, ...) { UNREFERENCED_PARAMETER(Format); }

static ULONG Random(ULONG Below)
{
    Seed ^= Seed << 13;
    Seed ^= Seed >> 7;
    Seed ^= Seed << 17;
    return (ULONG)((Seed >> 16) % Below);
}

/* a copy that ends where its block of memory ends: cut, overwritten, or with a piece in another place */
static PUCHAR Damage(const void *Good, ULONG *Length)
{
    static const ULONG Values[] = { 0, 1, 7, 8, 0x7F, 0xFF, 0x7FFF, 0x8000, 0xFFFE, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFF8, 0xFFFFFFFF };
    ULONG Size = Random(3) == 0 ? Random(*Length + 1) : *Length, Times = Random(5), Place, Bytes, From;
    PUCHAR Copy = malloc(Size != 0 ? Size : 1);

    memcpy(Copy, Good, Size);
    while (Times-- != 0 && Size != 0)
    {
        Place = Random(Size);
        switch (Random(4))
        {
        case 0:
            Copy[Place] = (UCHAR)Random(256);
            break;
        case 1:
            Copy[Place] ^= 1 << Random(8);
            break;
        case 2:
            Bytes = 1u << Random(3);
            Bytes = min(Bytes, Size - Place);
            memcpy(Copy + Place, &Values[Random(ARRAYSIZE(Values))], Bytes);
            break;
        default:
            From = Random(Size);
            Bytes = Random(min(64, Size - max(Place, From)) + 1);
            memmove(Copy + Place, Copy + From, Bytes);
            break;
        }
    }
    *Length = Size;
    return Copy;
}

static ULONG Referral(PUCHAR Reply)
{
    static const WCHAR Target[] = L"\\other\\share\\dir";
    ULONG Offset = 8, Entries = 1 + Random(4), Head, i;

    memset(Reply, 0, ROOM);
    *(PUSHORT)Reply = 16 * sizeof(WCHAR);
    *(PUSHORT)(Reply + 2) = (USHORT)Entries;
    for (i = 0; i < Entries; i++)
    {
        PUSHORT Entry = (PUSHORT)(Reply + Offset);

        Entry[0] = (USHORT)(1 + Random(4));
        Head = Entry[0] == 1 ? 8 : Entry[0] == 2 ? 22 : 34;
        Entry[1] = (USHORT)(Head + sizeof(Target));
        if (Entry[0] == 2)
            Entry[10] = (USHORT)Head;
        else if (Entry[0] > 2)
            Entry[8] = (USHORT)Head;
        memcpy(Reply + Offset + Head, Target, sizeof(Target));
        Offset += Entry[1];
    }
    return Offset;
}

static VOID TestReferrals(VOID)
{
    static UCHAR Good[ROOM];
    ULONG Length, Covers, Seconds, Chars, i, Round;
    WCHAR Server[SMBC_MAX_NAME + 1];
    PUCHAR Reply;
    PCWSTR Target;

    Taken = 0;
    for (Round = 0; Round < ROUNDS; Round++)
    {
        Length = Referral(Good);
        Reply = Damage(Good, &Length);
        Covers = SmbcReferralCovers(Reply, Length, L"\\server\\dfs\\link\\file");
        CHECK(Covers <= 21);
        for (i = 0; Covers != 0 && i < SmbcGet16(Reply + 2) && i < 8; i++)
        {
            Target = SmbcReferralTarget(Reply, Length, i, &Seconds);
            if (Target == NULL)
                continue;
            Taken++;
            Chars = (ULONG)wcslen(Target);
            CHECK((PUCHAR)Target >= Reply + 8 && (PUCHAR)(Target + Chars + 1) <= Reply + Length && Target[0] == '\\');
            if (SmbcReferralServer(Target, Server))
                CHECK(wcslen(Server) <= SMBC_MAX_NAME && Server[0] != 0);
        }
        free(Reply);
    }
    CHECK(Taken > ROUNDS / 4);
}

static ULONG Listing(PUCHAR Reply)
{
    ULONG Offset = 0, Entries = 1 + Random(6), Chars, Size, i, j;

    memset(Reply, 0, ROOM);
    for (i = 0; i < Entries; i++)
    {
        SMBC_NAME_ENTRY *Entry = (SMBC_NAME_ENTRY *)(Reply + Offset);

        Chars = 1 + Random(20);
        Size = FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) + Chars * sizeof(WCHAR);
        Entry->FileNameLength = Chars * sizeof(WCHAR);
        for (j = 0; j < Chars; j++)
            Entry->FileName[j] = (WCHAR)('a' + j);
        if (i + 1 == Entries)
            return Offset + Size;
        Entry->NextEntryOffset = (Size + 7) & ~7u;
        Offset += Entry->NextEntryOffset;
    }
    return Offset;
}

static VOID TestListings(VOID)
{
    static UCHAR Good[ROOM];
    static const char Name[] = "abcdefghijklmnopqrst";
    SMBC_NAMES Folder = { 0 };
    ULONG Length, Used, Round;
    PUCHAR Reply;
    BOOL Added;

    Taken = 0;
    for (Round = 0; Round < ROUNDS; Round++)
    {
        Length = Listing(Good);
        Reply = Damage(Good, &Length);
        Used = Folder.Used;
        Added = SmbcNamesAdd(&Folder, Reply, Length);
        CHECK(Folder.Used == (Added ? Used + ((Length + 7) & ~7u) : Used) && Folder.Used <= SMBC_NAMES_MAX);
        Taken += Added;
        for (Length = 0; Length < sizeof(Name); Length++)
        {
            char Asked[sizeof(Name)] = { 0 };

            memcpy(Asked, Name, Length);
            SmbcNameListed(&Folder, Asked);
        }
        if (Random(2) == 0)
        {
            free(Folder.Names);
            memset(&Folder, 0, sizeof(Folder));
        }
        free(Reply);
    }
    free(Folder.Names);
    CHECK(Taken > ROUNDS / 4);
}

static const char Resolved[] =
    "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\""
    " xmlns:x=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"><e:Header><w:RelatesTo>" ID "</w:RelatesTo></e:Header><e:Body>"
    "<x:ResolveMatches><x:ResolveMatch><w:EndpointReference><w:Address>urn:uuid:1</w:Address></w:EndpointReference>"
    "<x:XAddrs>https://192.0.2.7/1 http://192.0.2.7:5357/1</x:XAddrs><x:MetadataVersion>1</x:MetadataVersion>"
    "</x:ResolveMatch></x:ResolveMatches></e:Body></e:Envelope>";

static BOOL Ends(const char *Text, size_t Size)
{
    return memchr(Text, 0, Size) != NULL;
}

static VOID TestSearch(VOID)
{
    static SMBC_WSD_PROBE Probe;
    char Host[SMBC_WSD_HOST_SIZE], Path[64], Whole[ROOM];
    size_t BodyStart, BodyLength, Needed;
    SMBC_WSD_DEVICE Names;
    ULONG Length, Round, i;
    unsigned short Port;
    PUCHAR Reply;
    int Status;

    Taken = 0;
    for (Round = 0; Round < ROUNDS; Round++)
    {
        SmbcWsdProbeStart(&Probe, ID);
        Length = sizeof(Matches) - 1;
        Reply = Damage(Matches, &Length);
        Status = SmbcWsdProbeFeed(&Probe, "192.0.2.7", (PCSTR)Reply, Length);
        CHECK(Status >= -1 && Status <= 1 && Probe.Count <= SMBC_WSD_MATCHES_MAX && (Status == -1 || Status == (Probe.Count != 0)));
        Taken += Status == 1;
        for (i = 0; i < Probe.Count; i++)
        {
            CHECK(Ends(Probe.Matches[i].Endpoint, sizeof(Probe.Matches[i].Endpoint)));
            CHECK(Ends(Probe.Matches[i].XAddrs, sizeof(Probe.Matches[i].XAddrs)));
            if (SmbcWsdSplitXAddr(Probe.Matches[i].XAddrs, Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0)
                CHECK(Ends(Host, sizeof(Host)) && Ends(Path, sizeof(Path)) && Host[0] != 0);
        }
        SmbcWsdLogNamespaces((PCSTR)Reply, Length);
        free(Reply);

        SmbcWsdProbeStart(&Probe, "urn:uuid:0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f8");
        Probe.Count = 1;
        strcpy(Probe.Matches[0].Endpoint, "urn:uuid:1");
        strcpy(Probe.Matches[0].Sender, "192.0.2.7");
        strcpy(Probe.Matches[0].ResolveId, ID);
        Length = sizeof(Resolved) - 1;
        Reply = Damage(Resolved, &Length);
        Status = SmbcWsdResolveFeed(&Probe, "192.0.2.7", (PCSTR)Reply, Length);
        CHECK(Status >= -1 && Status <= 1 && Probe.Count == 1 && (Status == 1) == (Probe.Matches[0].XAddrs[0] != 0));
        CHECK(Ends(Probe.Matches[0].XAddrs, sizeof(Probe.Matches[0].XAddrs)) && strcmp(Probe.Matches[0].Endpoint, "urn:uuid:1") == 0);
        Taken += Status == 1;
        free(Reply);

        Length = sizeof(Device) - 1;
        Reply = Damage(Device, &Length);
        memset(&Names, 0, sizeof(Names));
        Status = SmbcWsdParseGetResponse((PCSTR)Reply, Length, ID, &Names);
        CHECK(Status >= -1 && Status <= 1);
        CHECK(Ends(Names.FriendlyName, sizeof(Names.FriendlyName)) && Ends(Names.Computer, sizeof(Names.Computer)));
        CHECK(Ends(Names.Domain, sizeof(Names.Domain)));
        Taken += Status == 0;
        free(Reply);

        Length = (ULONG)snprintf(Whole, sizeof(Whole), "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", sizeof(Device) - 1, Device);
        if (Random(2) == 0)
            Length = 60;
        Reply = Damage(Whole, &Length);
        BodyStart = BodyLength = Needed = 0;
        Status = SmbcWsdParseHttpReply((PCSTR)Reply, Length, Length & 1, &BodyStart, &BodyLength, &Needed);
        if (Status > 0)
            CHECK(BodyStart <= Length && BodyLength <= Length - BodyStart);
        Taken += Status > 0;
        free(Reply);
    }
    CHECK(Taken > ROUNDS / 2);
}

int main(void)
{
    for (Seed = 1; Seed != 0 && Seed <= 3; )
    {
        ULONGLONG Start = Seed;

        Seed = Start * 0x9E3779B97F4A7C15ull;
        TestReferrals();
        TestListings();
        TestSearch();
        Seed = Start + 1;
    }
    return HOST_CHECK_DONE();
}
