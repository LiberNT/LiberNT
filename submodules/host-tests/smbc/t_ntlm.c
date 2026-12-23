/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A logon that runs out of memory gives back all the memory that it took
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int Blocks, Left;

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
    Blocks -= Block != NULL;
    free(Block);
}

#undef strdup
#define malloc(Size) Take(Size, 1)
#define calloc(Count, Size) Take(Count, Size)
#define strdup(Text) TakeCopy(Text)
#define free(Block) Give(Block)
#include "sdk/lib/3rdparty/libsmb2/lib/ntlmssp.c"
#undef malloc
#undef calloc
#undef strdup
#undef free
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;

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
    return HOST_CHECK_DONE();
}
