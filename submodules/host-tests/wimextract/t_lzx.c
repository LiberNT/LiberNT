/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     LZX chunks ending in an odd uncompressed block decode, and E8 calls in the last 10 bytes stay as stored
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lzx.h"

#define RAW_BYTES 16

static int Failures;

#define CHECK(Condition, ...) do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static void PutLe16(unsigned char* Out, unsigned Value)
{
    Out[0] = (unsigned char)Value;
    Out[1] = (unsigned char)(Value >> 8);
}

static void PutLe32(unsigned char* Out, unsigned long Value)
{
    PutLe16(Out, (unsigned)(Value & 0xFFFF));
    PutLe16(Out + 2, (unsigned)(Value >> 16));
}

/* One uncompressed block of Size bytes with no realignment byte after it: type 3, explicit 16-bit size, R0..R2 = 1 */
static size_t BuildChunk(unsigned char* Chunk, const unsigned char* Raw, unsigned Size)
{
    unsigned long Bits = (3ul << 17) | (0ul << 16) | Size;

    PutLe16(Chunk, (unsigned)((Bits >> 4) & 0xFFFF));
    PutLe16(Chunk + 2, (unsigned)((Bits & 0xF) << 12));
    PutLe32(Chunk + 4, 1);
    PutLe32(Chunk + 8, 1);
    PutLe32(Chunk + 12, 1);
    memcpy(Chunk + 16, Raw, Size);
    return 16 + Size;
}

static int Decode(const unsigned char* Raw, unsigned char* Out, unsigned Size)
{
    unsigned char Chunk[64];
    void* Workspace = malloc(LZX_DECOMPRESS_WORKSPACE_SIZE);
    size_t ChunkSize = BuildChunk(Chunk, Raw, Size);
    int Status = lzx_decompress_static(Chunk, (uint32_t)ChunkSize, Out, Size, Workspace);

    free(Workspace);
    return Status;
}

int main(void)
{
    unsigned char Raw[RAW_BYTES], Out[RAW_BYTES], Expected[RAW_BYTES];

    memset(Raw, 0x90, sizeof(Raw));
    CHECK(Decode(Raw, Out, RAW_BYTES - 1) == LZX_OK, "a chunk ending in an odd uncompressed block was refused");
    CHECK(memcmp(Out, Raw, RAW_BYTES - 1) == 0, "an odd uncompressed block decoded wrong");

    Raw[8] = 0xE8;
    PutLe32(Raw + 9, 0x20);
    CHECK(Decode(Raw, Out, RAW_BYTES) == LZX_OK, "a chunk ending in an even uncompressed block was refused");
    CHECK(memcmp(Out, Raw, RAW_BYTES) == 0, "an E8 call 8 bytes before the end of the chunk was translated");

    memset(Raw, 0x90, sizeof(Raw));
    Raw[3] = 0xE8;
    PutLe32(Raw + 4, 0x20);
    memcpy(Expected, Raw, sizeof(Expected));
    PutLe32(Expected + 4, 0x20 - 3);
    CHECK(Decode(Raw, Out, RAW_BYTES) == LZX_OK, "a chunk ending in an even uncompressed block was refused");
    CHECK(memcmp(Out, Expected, RAW_BYTES) == 0, "an E8 call 13 bytes before the end of the chunk was not translated back");

    printf("lzx chunk tail: %d failure(s)\n", Failures);
    return Failures != 0;
}
