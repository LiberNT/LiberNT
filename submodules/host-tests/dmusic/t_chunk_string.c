/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read texts of every length into buffers of every size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int HRESULT;
typedef unsigned int ULONG, DWORD;
typedef unsigned short WCHAR;
typedef struct { ULONG Left; } IStream;

struct chunk_entry
{
    DWORD size;
};

#define S_OK 0
#define S_FALSE 1
#define E_FAIL ((HRESULT)0x80004005)
#define FAILED(Result) ((Result) < 0)
#define min(a, b) ((a) < (b) ? (a) : (b))

static int Failures;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s, text %u, buffer %u\n", __FILE__, __LINE__, #Condition, Text, Size);            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static HRESULT IStream_Read(IStream *Stream, void *Buffer, ULONG Size, ULONG *Read)
{
    *Read = min(Size, Stream->Left);
    memset(Buffer, 'a', *Read);
    Stream->Left -= *Read;
    return S_OK;
}

#include "dmusic_chunk_code.h"

int main(void)
{
    ULONG Text, Size, Length;

    for (Size = 0; Size <= 40; Size++)
    {
        for (Text = 0; Text <= 44; Text++)
        {
            struct chunk_entry Chunk = {Text};
            IStream Stream = {Text};
            WCHAR *Buffer = malloc(Size);
            HRESULT Result = stream_chunk_get_wstr(&Stream, &Chunk, Buffer, Size);

            if (Size < sizeof(WCHAR))
            {
                CHECK(FAILED(Result));
            }
            else
            {
                CHECK(Result == (Text <= Size ? S_OK : S_FALSE));
                for (Length = 0; Length < Size / sizeof(WCHAR) && Buffer[Length]; Length++)
                    ;
                CHECK(Length == min(Text, Size - sizeof(WCHAR)) / sizeof(WCHAR));
            }
            free(Buffer);
        }
    }
    return Failures != 0;
}
