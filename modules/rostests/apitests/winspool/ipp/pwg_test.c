/*
 * PROJECT:     LiberNT printing tests
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     Host PWG conversion probe for LntFile jobs
 */
#include "pwg.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    PRINT_BUFFER In = {0}, Out = {0};
    PWG_PROFILE Profile = {0};
    unsigned char Chunk[4093];
    size_t N;
    int Status = 1;
    if (argc != 5)
        return 2;
    Profile.MediaMask = atoi(argv[1]);
    Profile.Channels = atoi(argv[2]);
    Profile.Sides = atoi(argv[3]);
    Profile.Back = atoi(argv[4]);
    while ((N = fread(Chunk, 1, sizeof(Chunk), stdin)))
        if (!PrintAppend(&In, Chunk, N))
            goto Done;
    if (ferror(stdin) || !PwgConvert(&In, &Out, &Profile))
    {
        if (Out.Length || Profile.Media)
            abort();
        goto Done;
    }
    fprintf(stderr, "%s\n", Profile.Media);
    if (fwrite(Out.Data, 1, Out.Length, stdout) == Out.Length)
        Status = 0;
Done:
    free(In.Data);
    free(Out.Data);
    return Status;
}
