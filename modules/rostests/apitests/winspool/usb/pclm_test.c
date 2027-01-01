/*
 * PROJECT:     LiberNT printing tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host conversion and rejection checks using LntFile output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "pclm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    unsigned int StripHeight = 0;
    PRINT_BUFFER Input = {0}, Result = {0};
    unsigned char Chunk[4093];
    size_t N;
    int Status = 1;
    if (argc == 2 && strcmp(argv[1], "--pclms") == 0)
        StripHeight = 64;
    else if (argc == 2 && strcmp(argv[1], "--pclms-128") == 0)
        StripHeight = 128;
    else if (argc != 1)
        return 2;
    while ((N = fread(Chunk, 1, sizeof(Chunk), stdin)))
        if (!PrintAppend(&Input, Chunk, N))
            goto Done;
    if (ferror(stdin) || PclmConvert(&Input, &Result, 63) ||
        !PclmConvert(&Input, &Result, StripHeight) || Result.Length < 19 ||
        memcmp(Result.Data, StripHeight ? "%PDF-1.7\n%PCLm 1.0\n" : "%PDF-1.3\n%PCLm 1.0\n", 19) != 0 ||
        fwrite(Result.Data, 1, Result.Length, stdout) != Result.Length)
        goto Done;
    Result.Length = 0;
    --Input.Length;
    if (PclmConvert(&Input, &Result, StripHeight) || Result.Length)
        goto Done;
    ++Input.Length;
    Input.Data[0] = 0;
    if (!PclmConvert(&Input, &Result, StripHeight) && !Result.Length)
        Status = 0;
Done:
    free(Input.Data);
    free(Result.Data);
    return Status;
}
