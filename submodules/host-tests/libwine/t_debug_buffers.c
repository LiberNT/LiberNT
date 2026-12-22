/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debug strings of one thread stay valid while other threads format theirs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdlib.h>

static int FailRealloc;
static void *Freed[64];
static unsigned FreedCount;

static void *TestRealloc(void *Block, size_t Size)
{
    void *New;

    if (FailRealloc)
        return NULL;
    New = malloc(Size);
    if (New && Block)
    {
        if (FreedCount < sizeof(Freed) / sizeof(Freed[0]))
            Freed[FreedCount++] = Block;
    }
    return New;
}

#define __WINE_WINE_PORT_H
#define interlocked_xchg_add InterlockedExchangeAdd
#define _strdup strdup
#define realloc TestRealloc
#include "sdk/lib/3rdparty/libwine/debug.c"
#undef realloc
#include <pthread.h>

static int Checks;
static int Failures;

#define CHECK(Condition, Message) \
    do { ++Checks; if (!(Condition)) { printf("%s:%d: check failed: %s: %s\n", __FILE__, __LINE__, #Condition, Message); ++Failures; } } while (0)

static const char LongText[] =
    "0123456789012345678901234567890123456789012345678901234567890123456789"
    "0123456789012345678901234567890123456789012345678901234567890123456789";

static void *FormatOnOtherThread(void *Unused)
{
    int Index;

    (void)Unused;
    for (Index = 0; Index < 32; Index++)
        CHECK(wine_dbgstr_an(LongText, -1) != NULL, "another thread gets a debug string");
    return NULL;
}

static int WasFreed(const void *Block)
{
    unsigned Index;

    for (Index = 0; Index < FreedCount; Index++)
    {
        if (Freed[Index] == Block)
            return 1;
    }
    return 0;
}

int main(void)
{
    const char *Mine;
    const char *Refused;
    pthread_t Thread;

    setvbuf(stdout, NULL, _IONBF, 0);
    Mine = wine_dbgstr_an("first", -1);
    CHECK(Mine != NULL && strcmp(Mine, "\"first\"") == 0, "the first debug string is formatted");
    CHECK(pthread_create(&Thread, NULL, FormatOnOtherThread, NULL) == 0, "the other thread starts");
    CHECK(pthread_join(Thread, NULL) == 0, "the other thread ends");
    CHECK(!WasFreed(Mine), "a string still in use is not freed by another thread's requests");

    FailRealloc = 1;
    Refused = wine_dbgstr_an("second", -1);
    CHECK(Refused != NULL && strcmp(Refused, "\"second\"") == 0, "a debug string is formatted when the heap refuses memory");
    FailRealloc = 0;
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
