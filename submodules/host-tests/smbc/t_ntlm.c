/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A logon that runs out of memory gives back all the memory that it took
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <malloc.h>

static int Blocks, Left, Exposed;

static void *Take(size_t Count, size_t Size)
{
    void *Block = Left-- > 0 ? calloc(Count, Size) : NULL;

    Blocks += Block != NULL;
    return Block;
}

static char *TakeCopy(const char *Text)
{
    char *Copy = Take(strlen(Text) + 1, 1);

    return Copy != NULL ? strcpy(Copy, Text) : NULL;
}

static void Give(void *Block)
{
    static const char Wide[] = "S\0003\000c\000r\000e\000t";

    if (Block != NULL && (memmem(Block, malloc_usable_size(Block), "S3cret", 6) || memmem(Block, malloc_usable_size(Block), Wide, 11)))
        Exposed++;
    Blocks -= Block != NULL;
    free(Block);
}

#undef strdup
#define malloc(Size) Take(Size, 1)
#define calloc(Count, Size) Take(Count, Size)
#define strdup(Text) TakeCopy(Text)
#define free(Block) Give(Block)
#include "sdk/lib/3rdparty/libsmb2/lib/ntlmssp.c"
#include "sdk/lib/3rdparty/libsmb2/lib/spnego-wrapper.c"
#include "sdk/lib/3rdparty/libsmb2/lib/unicode.c"
#undef malloc
#undef calloc
#undef strdup
#undef free
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;

static uint8_t Challenge[2000];

static void Put(uint8_t *Bytes, uint64_t Value, int Count)
{
    for (; Count--; Value >>= 8)
        *Bytes++ = (uint8_t)Value;
}

static int Get(const uint8_t *Bytes) { return Bytes[0] | Bytes[1] << 8; }

static int Attribute(int At, int Id, const char *Text, int Wide)
{
    int i, Length = (int)strlen(Text) * (Wide ? 2 : 1);

    Put(Challenge + At, Id, 2);
    Put(Challenge + At + 2, Length, 2);
    for (i = 0; Text[i]; i++)
        Challenge[At + 4 + i * (Wide ? 2 : 1)] = Text[i];
    return At + 4 + Length;
}

/* MS-NLMP 2.2.1.2 */
static int MakeChallenge(int Time, int Ended)
{
    int At = 62;

    memset(Challenge, 0, sizeof(Challenge));
    memcpy(Challenge, "NTLMSSP", 8);
    Put(Challenge + 8, 2, 4);
    Put(Challenge + 12, 6, 2);
    Put(Challenge + 14, 6, 2);
    Put(Challenge + 16, 56, 4);
    Put(Challenge + 20, 0xE28A8215, 4);
    memcpy(Challenge + 24, "87654321", 8);
    memcpy(Challenge + 56, "S\0R\0V", 6);
    At = Attribute(At, 2, "WORK", 1);
    At = Attribute(At, 9, "cifs/other", 1);
    if (Time)
        At = Attribute(At, 7, "timetime", 0);
    At = Attribute(At, 3, "srv.example", 1);
    if (Ended)
        At += 4;
    Put(Challenge + 40, At - 62, 2);
    Put(Challenge + 42, At - 62, 2);
    Put(Challenge + 44, 62, 4);
    return At;
}

/* MS-NLMP 3.1.5.1.2: the server's time is the time of the answer and calls for a MIC; the target is the server that was meant */
static void CheckAnswer(const char *Server, int Time, int Ended)
{
    struct smb2_context *Ctx = smb2_init_context();
    struct auth_data *Auth;
    uint8_t First[64], *Answer, Copy[4000], Mac[16], *Key, KeySize, *Info;
    uint16_t Length, FirstLength;
    int Size = MakeChallenge(Time, Ended), Offset, Response, At, Id, End, Targets = 0, Flags = 0, Closed = 0;
    size_t i;

    Left = 1000;
    smb2_set_user(Ctx, "joe");
    smb2_set_password(Ctx, "S3cretPw");
    smb2_set_domain(Ctx, "WORK");
    Ctx->server = strdup(Server);
    Auth = ntlmssp_init_context("joe", "S3cretPw", "WORK", "PC", "12345678");
    HOST_CHECK(ntlmssp_generate_blob(NULL, Ctx, 1000, Auth, NULL, 0, &Answer, &FirstLength) == 0 && FirstLength <= sizeof(First));
    memcpy(First, Answer, FirstLength);
    HOST_CHECK(ntlmssp_generate_blob(NULL, Ctx, 1000, Auth, Challenge, Size, &Answer, &Length) == 0 && Length > 88);
    Response = Get(Answer + 20);
    Offset = Get(Answer + 24);
    HOST_CHECK(Offset + Response <= Length && Response > 48);
    HOST_CHECK_MSG((memcmp(Answer + Offset + 24, "timetime", 8) == 0) == Time, "the time of the answer, server's time %d", Time);
    Info = Answer + Offset + 44;
    End = Response - 44;
    for (At = 0; At + 4 <= End && !Closed; At += 4 + Get(Info + At + 2))
    {
        Id = Get(Info + At);
        Closed = Id == 0;
        if (Id == 6)
            Flags = Get(Info + At + 4);
        if (Id == 9)
        {
            Targets++;
            HOST_CHECK(Get(Info + At + 2) == 2 * (5 + strlen(Server)));
            for (i = 0; i < strlen(Server) && 14 + i * 2 < Get(Info + At + 2) + 4; i++)
                HOST_CHECK(Info[At + 14 + i * 2] == Server[i]);
        }
    }
    HOST_CHECK_MSG(Closed && Targets == 1, "server of %zu characters, ended %d: %d targets, closed %d", strlen(Server), Ended, Targets, Closed);
    HOST_CHECK_MSG(Flags == (Time ? 2 : 0), "flags %x, server's time %d", Flags, Time);
    if (Time && Flags == 2)
    {
        HOST_CHECK(Get(Answer + 32) >= 88);
        ntlmssp_get_session_key(Auth, &Key, &KeySize);
        memcpy(Copy, First, FirstLength);
        memcpy(Copy + FirstLength, Challenge, Size);
        memcpy(Copy + FirstLength + Size, Answer, Length);
        memset(Copy + FirstLength + Size + 72, 0, 16);
        smb2_hmac_md5(Copy, FirstLength + Size + Length, Key, 16, Mac);
        HOST_CHECK_MSG(memcmp(Mac, Answer + 72, 16) == 0, "the MIC is wrong");
        Give(Key);
    }
    Exposed = 0;
    ntlmssp_destroy_context(Auth);
    HOST_CHECK_MSG(Exposed == 0, "the password is in freed memory");
    smb2_destroy_context(Ctx);
}

/* However little memory there is, the logon ends in an error or in a whole message */
static void CheckNoMemory(int Wrapped)
{
    struct smb2_context *Ctx = smb2_init_context();
    struct auth_data *Auth;
    uint8_t *Answer;
    uint16_t Length;
    int Allowed, Size = MakeChallenge(1, 1), First, Second = -1, Full = 0;

    smb2_set_password(Ctx, "S3cretPw");
    smb2_set_domain(Ctx, "WORK");
    Ctx->server = strdup("nas");
    for (Allowed = -1; Allowed < 100 && Second != 0; Allowed++)
    {
        Blocks = 0;
        Left = 1000;
        Auth = ntlmssp_init_context("joe", "S3cretPw", "WORK", "PC", "12345678");
        ntlmssp_set_spnego_wrapping(Auth, Wrapped);
        Left = Allowed < 0 ? 1000 : Allowed;
        First = ntlmssp_generate_blob(NULL, Ctx, 1000, Auth, NULL, 0, &Answer, &Length);
        HOST_CHECK_MSG(First != 0 || Length >= 32, "%d blocks: %d bytes", Allowed, Length);
        Second = First ? First : ntlmssp_generate_blob(NULL, Ctx, 1000, Auth, Challenge, Size, &Answer, &Length);
        if (Allowed < 0)
        {
            HOST_CHECK(Second == 0 && Answer[0] == (Wrapped ? 0xa1 : 'N'));
            Full = Length;
            Second = -1;
        }
        HOST_CHECK_MSG(Second != 0 || Length == Full, "%d blocks: %d of %d bytes", Allowed, Length, Full);
        ntlmssp_destroy_context(Auth);
        HOST_CHECK_MSG(Blocks == 0, "%d blocks: %d are left", Allowed, Blocks);
    }
    HOST_CHECK(Second == 0);
    smb2_destroy_context(Ctx);
}

/* MS-NLMP 3.3.2: the user's name in upper case, whatever its script, and the domain as it is */
static void CheckNames(void)
{
    static const char *Pairs[][2] = { { "joe", "JOE" }, { "jos\xc3\xa9", "JOS\xc3\x89" }, { "\xd0\xb8\xd0\xb2\xd0\xb0\xd0\xbd", "\xd0\x98\xd0\x92\xd0\x90\xd0\x9d" },
                                      { "\xce\xbd\xce\xaf\xce\xba\xce\xbf\xcf\x82", "\xce\x9d\xce\x8a\xce\x9a\xce\x9f\xcf\x82" } };
    unsigned char Small[16], Large[16], Domain[16];
    size_t i;

    Left = 1000;
    for (i = 0; i < sizeof(Pairs) / sizeof(Pairs[0]) - 1; i++)
    {
        HOST_CHECK(NTOWFv2(Pairs[i][0], "pw", "Work", Small) == 0 && NTOWFv2(Pairs[i][1], "pw", "Work", Large) == 0);
        HOST_CHECK_MSG(memcmp(Small, Large, 16) == 0, "%s is not %s", Pairs[i][0], Pairs[i][1]);
        HOST_CHECK(NTOWFv2(Pairs[i][0], "pw", "WORK", Domain) == 0 && memcmp(Small, Domain, 16) != 0);
    }
}

int main(void)
{
    struct auth_data *Auth = NULL;
    int Allowed;

    for (Allowed = 0; Allowed < 16 && Auth == NULL; Allowed++)
    {
        Blocks = 0;
        Left = Allowed;
        Auth = ntlmssp_init_context("nasuser", "right", "WORKGROUP", "PC", "12345678");
        HOST_CHECK(Auth != NULL ? Blocks == Allowed : Blocks == 0);
    }
    HOST_CHECK(Auth != NULL && Allowed == 7);
    ntlmssp_destroy_context(Auth);
    HOST_CHECK(Blocks == 0);

    setlocale(LC_ALL, "C.UTF-8");
    CheckNames();
    CheckAnswer("nas", 0, 1);
    CheckAnswer("nas", 1, 1);
    CheckAnswer("nas", 1, 0);
    CheckAnswer("a-server-with-a-name-that-is-as-long-as-names-get-in-the-dns-0001.a-server-with-a-name-that-is-as-long-as-names-get-in-the-dns-0002."
                "a-server-with-a-name-that-is-as-long-as-names-get-in-the-dns-0003.a-server-with-a-name-that-is-long.example", 1, 1);
    CheckNoMemory(0);
    CheckNoMemory(1);
    return HOST_CHECK_DONE();
}
