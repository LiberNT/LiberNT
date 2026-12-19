/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the remote assistance key of the network debugger carries enough random bits
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdio.h>
#include <kdkey.h>

#define KEY_BITS 100
#define KEY_SIZE 96

static UCHAR Stream[64];
static ULONG Offset;

static VOID
StreamRandom(PUCHAR Data, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        Data[i] = Offset + i < sizeof(Stream) ? Stream[Offset + i] : 0;
    Offset += Length;
}

static VOID
KeyFromStream(PCHAR Key)
{
    Offset = 0;
    KdNetGenerateKey(StreamRandom, Key, KEY_SIZE);
}

static ULONG
Significant(PCSTR Key)
{
    ULONG Count = 0;

    for (; *Key; Key++)
    {
        if (*Key != '-' && *Key != ' ')
            Count++;
    }
    return Count;
}

START_TEST(RemoteKey)
{
    static CHAR Keys[KEY_BITS][KEY_SIZE];
    CHAR Base[KEY_SIZE];
    ULONG Bit, Other, Unchanged = 0, Same = 0;
    PCSTR Character;

    ZeroMemory(Stream, sizeof(Stream));
    KeyFromStream(Base);
    trace("Key from zero bytes: %s\n", Base);
    ok(strlen(Base) < 40, "The key '%s' does not fit the 40-character display\n", Base);
    ok(Significant(Base) >= 20, "The key '%s' has only %lu characters\n", Base, Significant(Base));
    for (Character = Base; *Character; Character++)
    {
        ok((*Character >= '0' && *Character <= '9') || (*Character >= 'A' && *Character <= 'Z') || *Character == '-',
           "The key '%s' has the character '%c'\n", Base, *Character);
        ok(!strchr("ILOU", *Character), "The key '%s' has the ambiguous character '%c'\n", Base, *Character);
    }

    for (Bit = 0; Bit < KEY_BITS; Bit++)
    {
        ZeroMemory(Stream, sizeof(Stream));
        Stream[Bit / 8] = (UCHAR)(0x80 >> (Bit % 8));
        KeyFromStream(Keys[Bit]);
        if (!strcmp(Keys[Bit], Base))
            Unchanged++;
        for (Other = 0; Other < Bit; Other++)
        {
            if (!strcmp(Keys[Bit], Keys[Other]))
                Same++;
        }
    }
    ok(Unchanged == 0, "%lu of the first %u random bits do not change the key\n", Unchanged, KEY_BITS);
    ok(Same == 0, "%lu pairs of single random bits give the same key\n", Same);
}
