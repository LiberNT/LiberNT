/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read texts of every length into buffers of every size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include "dll/directx/wine/dmusic/dmobject.c"
#include <hostwine.h>

static ULONG Left;

static HRESULT WINAPI Read(IStream *Stream, void *Buffer, ULONG Size, ULONG *Done)
{
    *Done = min(Size, Left);
    memset(Buffer, 'a', *Done);
    Left -= *Done;
    return S_OK;
}

int main(void)
{
    static IStreamVtbl Functions = {.Read = Read};
    IStream Stream = {&Functions};
    ULONG Text, Size, Length;

    for (Size = 0; Size <= 40; Size++)
    {
        for (Text = 0; Text <= 44; Text++)
        {
            struct chunk_entry Chunk = {.size = Text};
            WCHAR *Buffer = malloc(Size);
            HRESULT Result;

            Left = Text;
            Result = stream_chunk_get_wstr(&Stream, &Chunk, Buffer, Size);
            if (Size < sizeof(WCHAR))
            {
                HOST_CHECK_MSG(FAILED(Result), "text %u, buffer %u", (unsigned)Text, (unsigned)Size);
            }
            else
            {
                HOST_CHECK_MSG(Result == (Text <= Size ? S_OK : S_FALSE), "text %u, buffer %u", (unsigned)Text, (unsigned)Size);
                for (Length = 0; Length < Size / sizeof(WCHAR) && Buffer[Length]; Length++)
                    ;
                HOST_CHECK_MSG(Length == min(Text, Size - sizeof(WCHAR)) / sizeof(WCHAR), "text %u, buffer %u", (unsigned)Text, (unsigned)Size);
            }
            free(Buffer);
        }
    }
    return HOST_CHECK_DONE();
}
