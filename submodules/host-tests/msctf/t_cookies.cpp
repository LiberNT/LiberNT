/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two threads use the cookies of msctf while one of them makes the table larger
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXTERN_C extern "C"
#define TRACE(...)
#define ERR(...)

typedef uint32_t DWORD;
typedef unsigned int UINT;
typedef size_t SIZE_T;
typedef void *LPVOID;

#define MAGIC 0x1234
#define FIRST_SIZE 10

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static bool Held, OtherWaits, OtherDone;
static int Readers;

typedef int SRWLOCK;
#define SRWLOCK_INIT 0

static void Acquire(bool Exclusive)
{
    pthread_mutex_lock(&State);
    while (Held || (Exclusive && Readers))
    {
        OtherWaits = true;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &State);
    }
    if (Exclusive)
        Held = true;
    else
        Readers++;
    pthread_mutex_unlock(&State);
}

static void Release(bool Exclusive)
{
    pthread_mutex_lock(&State);
    if (Exclusive)
        Held = false;
    else
        Readers--;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

#define AcquireSRWLockExclusive(Lock) ((void)(Lock), Acquire(true))
#define ReleaseSRWLockExclusive(Lock) ((void)(Lock), Release(true))
#define AcquireSRWLockShared(Lock) ((void)(Lock), Acquire(false))
#define ReleaseSRWLockShared(Lock) ((void)(Lock), Release(false))

static void *(*Other)(void *);
static pthread_t OtherThread;
static void *Current;
static int StaleBlocks;

static LPVOID cicMemAllocClear(SIZE_T Size)
{
    Current = calloc(1, Size);
    return Current;
}

static void *RunOther(void *Context)
{
    Other(Context);
    pthread_mutex_lock(&State);
    OtherDone = true;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

static LPVOID cicMemReCalloc(LPVOID Old, SIZE_T Count, SIZE_T Size)
{
    void *New = calloc(Count, Size);

    if (Old != Current)
        StaleBlocks++;
    Current = New;
    memcpy(New, Old, Count / 2 * Size);
    memset(Old, 0xdd, Count / 2 * Size);
    if (Other && !OtherThread)
    {
        pthread_create(&OtherThread, NULL, RunOther, NULL);
        pthread_mutex_lock(&State);
        while (!OtherWaits && !OtherDone)
            pthread_cond_wait(&Changed, &State);
        pthread_mutex_unlock(&State);
    }
    return New;
}

#include "cookies_code.h"

static int Checks, Failures, Data[2 * FIRST_SIZE];
static DWORD Ids[2 * FIRST_SIZE];
static DWORD OtherId, OtherMagic, OtherIndex;
static LPVOID OtherData;

#define CHECK(x) Check((x), #x, __LINE__)

static void Check(bool Passed, const char *What, int Line)
{
    Checks++;
    if (Passed)
        return;
    Failures++;
    printf("FAIL %d: %s\n", Line, What);
}

static void *AddOne(void *)
{
    OtherId = generate_Cookie(MAGIC, &Data[FIRST_SIZE + 1]);
    return NULL;
}

static void *ReadMagic(void *)
{
    OtherMagic = get_Cookie_magic(Ids[3]);
    return NULL;
}

static void *ReadData(void *)
{
    OtherData = get_Cookie_data(Ids[3]);
    return NULL;
}

static void *RemoveOne(void *)
{
    OtherData = remove_Cookie(Ids[3]);
    return NULL;
}

static void *Enumerate(void *)
{
    OtherIndex = 3;
    OtherId = enumerate_Cookie(MAGIC, &OtherIndex);
    return NULL;
}

static void Grow(void *(*Function)(void *))
{
    cookies = NULL;
    id_last = array_size = 0;
    Other = NULL;
    OtherThread = 0;
    OtherWaits = OtherDone = false;
    StaleBlocks = 0;
    OtherId = OtherMagic = OtherIndex = 0;
    OtherData = NULL;
    for (int i = 0; i < FIRST_SIZE; i++)
        Ids[i] = generate_Cookie(MAGIC, &Data[i]);
    Other = Function;
    Ids[FIRST_SIZE] = generate_Cookie(MAGIC, &Data[FIRST_SIZE]);
    pthread_join(OtherThread, NULL);
    CHECK(StaleBlocks == 0);
    CHECK(Ids[FIRST_SIZE] == FIRST_SIZE + 1);
    CHECK(get_Cookie_data(Ids[FIRST_SIZE]) == &Data[FIRST_SIZE]);
}

int main(void)
{
    Grow(AddOne);
    CHECK(OtherId != 0);
    CHECK(OtherId != Ids[FIRST_SIZE]);
    CHECK(get_Cookie_data(OtherId) == &Data[FIRST_SIZE + 1]);

    Grow(ReadMagic);
    CHECK(OtherMagic == MAGIC);

    Grow(ReadData);
    CHECK(OtherData == &Data[3]);

    Grow(RemoveOne);
    CHECK(OtherData == &Data[3]);
    CHECK(get_Cookie_data(Ids[3]) == NULL);
    CHECK(remove_Cookie(Ids[3]) == NULL);

    Grow(Enumerate);
    CHECK(OtherId == Ids[3]);
    CHECK(OtherIndex == 4);

    printf("%d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
