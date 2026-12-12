/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Host unit test of the file index entry walk (index.c compiled natively): one synthetic
 *              QUERY_DIRECTORY reply per server layout, both must give the same file id
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Built and run on the host: cc -Wall -Wextra -Werror -I.. ../index.c index_test.c
 * One line per case; a non-zero exit when any case fails.
 */
#include <stdio.h>
#include <string.h>
#include "index.h"

static int Failures = 0;

/* the host's compare: ASCII case-insensitive over UTF-16 units (the engine passes the CRT's) */
static int
MatchAscii(const unsigned short *Name, unsigned int NameChars, const unsigned short *Leaf, unsigned int LeafChars)
{
    unsigned int i;

    if (NameChars != LeafChars)
        return 0;
    for (i = 0; i < NameChars; i++)
    {
        unsigned int a = Name[i], b = Leaf[i];

        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return 0;
    }
    return 1;
}

static void
Put32(unsigned char *At, unsigned int Value)
{
    At[0] = (unsigned char)Value;
    At[1] = (unsigned char)(Value >> 8);
    At[2] = (unsigned char)(Value >> 16);
    At[3] = (unsigned char)(Value >> 24);
}

static void
Put64(unsigned char *At, unsigned long long Value)
{
    Put32(At, (unsigned int)Value);
    Put32(At + 4, (unsigned int)(Value >> 32));
}

/* one entry: the fixed part is zeroed, the name length at 0x3C, the file id and the name at the
 * layout's offsets; returns the entry's size (the next entry's offset, a multiple of 8) */
static unsigned int
Entry(unsigned char *At, unsigned int Next, const char *Name, unsigned long long FileId, int Packed)
{
    unsigned int NameChars = (unsigned int)strlen(Name), NameBytes = NameChars * 2, Size, i;
    unsigned int IdOffset = Packed ? SMBC_INDEX_FILE_ID_PACKED : SMBC_INDEX_FILE_ID_PADDED;
    unsigned int NameOffset = Packed ? SMBC_INDEX_NAME_PACKED : SMBC_INDEX_NAME_PADDED;

    Size = NameOffset + NameBytes;
    Size = (Size + 7) & ~7u;
    memset(At, 0, Size);
    Put32(At + SMBC_INDEX_NEXT_OFFSET, Next);
    Put32(At + SMBC_INDEX_NAME_LENGTH, NameBytes);
    Put64(At + IdOffset, FileId);
    for (i = 0; i < NameChars; i++)
    {
        At[NameOffset + 2 * i] = (unsigned char)Name[i];
        At[NameOffset + 2 * i + 1] = 0;
    }
    return Size;
}

static unsigned int
Leaf16(const char *Leaf, unsigned short *Out)
{
    unsigned int i, Chars = (unsigned int)strlen(Leaf);

    for (i = 0; i < Chars; i++)
        Out[i] = (unsigned short)Leaf[i];
    return Chars;
}

static void
Check(int Condition, const char *What, unsigned long long Got, unsigned long long Expected)
{
    if (Condition)
        printf("ok   %s\n", What);
    else
    {
        printf("FAIL %s: got %016llx, expected %016llx\n", What, Got, Expected);
        Failures++;
    }
}

static void
Find(const unsigned char *Entries, unsigned int Returned, const char *Leaf, unsigned long long Expected, const char *What)
{
    unsigned short LeafW[64];
    unsigned long long Found = 0;

    SmbcIndexFindFileId(Entries, Returned, LeafW, Leaf16(Leaf, LeafW), MatchAscii, &Found);
    Check(Found == Expected && (Expected == 0 || Found != 0), What, Found, Expected);
}

int
main(void)
{
    unsigned char Padded[256], Packed[256];
    unsigned int Size;

    /* one entry per layout, padded then packed: the same answer */
    Size = Entry(Padded, 0, "hello.txt", 0x107, 0);
    Find(Padded, Size, "hello.txt", 0x107, "padded: hello.txt is 107");
    Size = Entry(Packed, 0, "hello.txt", 0x107, 1);
    Find(Packed, Size, "hello.txt", 0x107, "packed: hello.txt is 107");

    /* a chain of two per layout: the walk reaches the second entry (the first's next offset) */
    Size = Entry(Padded, 0, "other.txt", 0x999, 0);
    Put32(Padded, Size);
    Size += Entry(Padded + Size, 0, "hello.txt", 0x107, 0);
    Find(Padded, Size, "hello.txt", 0x107, "padded chain: hello.txt is 107");
    Find(Padded, Size, "other.txt", 0x999, "padded chain: other.txt is 999");

    Size = Entry(Packed, 0, "other.txt", 0x999, 1);
    Put32(Packed, Size);
    Size += Entry(Packed + Size, 0, "hello.txt", 0x107, 1);
    Find(Packed, Size, "hello.txt", 0x107, "packed chain: hello.txt is 107");
    Find(Packed, Size, "other.txt", 0x999, "packed chain: other.txt is 999");

    /* not there, in either layout; an empty reply; a name longer than the leaf */
    Size = Entry(Packed, 0, "hello.txt", 0x107, 1);
    Find(Packed, Size, "hellx.txt", 0, "packed: another name is not found");
    Find(Packed, 0, "hello.txt", 0, "empty reply: not found");
    Size = Entry(Packed, 0, "hello.txt", 0x107, 1);
    Find(Packed, Size, "hello.txtx", 0, "packed: a longer leaf is not found");
    Find(Packed, Size - 3, "hello.txt", 0, "packed: a truncated entry is not found");   /* 96 - 3 < 0x4C + 18 */

    /* the case the compare decides: the same name in another case */
    Size = Entry(Padded, 0, "hello.txt", 0x107, 0);
    Find(Padded, Size, "HELLO.TXT", 0x107, "padded: HELLO.TXT matches hello.txt");

    /* a packed entry whose name at the padded offset would read as the leaf: the 4 bytes past the
     * entry (the next entry's next offset) make the padded compare fail, the packed one answers */
    Size = Entry(Packed, 0, "xyhello.txt", 0x107, 1);
    Size += Entry(Packed + Size, 0, "zzz.txt", 0x555, 1);
    Put32(Packed, Entry(Packed, 0, "xyhello.txt", 0x107, 1));
    Find(Packed, Size, "hello.txt", 0, "packed: a shifted look-alike is not hello.txt");
    Find(Packed, Size, "xyhello.txt", 0x107, "packed: xyhello.txt is 107");

    printf("index_test: %d failure(s)\n", Failures);
    return Failures != 0;
}
