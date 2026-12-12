/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The file index lookup's entry walk over a QUERY_DIRECTORY reply (index.h)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#include "index.h"

static unsigned int
Read32(const unsigned char *At)
{
    return (unsigned int)At[0] | ((unsigned int)At[1] << 8) | ((unsigned int)At[2] << 16) | ((unsigned int)At[3] << 24);
}

static unsigned long long
Read64(const unsigned char *At)
{
    return (unsigned long long)Read32(At) | ((unsigned long long)Read32(At + 4) << 32);
}

/* the name at NameOffset matches the leaf, and the entry really reaches to its end */
static int
NameAt(const unsigned char *Entries, unsigned int Returned, unsigned int Offset, unsigned int NameOffset,
       unsigned int NameBytes, const unsigned short *Leaf, unsigned int LeafChars, SMBC_INDEX_MATCH Match)
{
    if (Offset + NameOffset + NameBytes > Returned || (NameBytes & 1) != 0)
        return 0;
    return Match((const unsigned short *)(Entries + Offset + NameOffset), NameBytes / 2, Leaf, LeafChars);
}

int
SmbcIndexFindFileId(const unsigned char *Entries, unsigned int Returned, const unsigned short *Leaf,
                    unsigned int LeafChars, SMBC_INDEX_MATCH Match, unsigned long long *FileId)
{
    unsigned int Offset = 0, Next, NameBytes;

    while (Offset + SMBC_INDEX_NAME_LENGTH + 4 <= Returned)
    {
        Next = Read32(Entries + Offset + SMBC_INDEX_NEXT_OFFSET);
        NameBytes = Read32(Entries + Offset + SMBC_INDEX_NAME_LENGTH);
        if (NameAt(Entries, Returned, Offset, SMBC_INDEX_NAME_PADDED, NameBytes, Leaf, LeafChars, Match))
        {
            *FileId = Read64(Entries + Offset + SMBC_INDEX_FILE_ID_PADDED);
            return 1;
        }
        if (NameAt(Entries, Returned, Offset, SMBC_INDEX_NAME_PACKED, NameBytes, Leaf, LeafChars, Match))
        {
            *FileId = Read64(Entries + Offset + SMBC_INDEX_FILE_ID_PACKED);
            return 1;
        }
        if (Next < SMBC_INDEX_NAME_PADDED)
            break;   /* no next entry, or a chain that would not advance */
        Offset += Next;
    }
    return 0;
}
