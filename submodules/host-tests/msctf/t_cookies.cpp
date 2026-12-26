/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two threads use the cookies and the GUID atoms of msctf while one of them changes the table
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
#define STDMETHODIMP HRESULT
#define _In_
#define _Out_
#define S_OK ((HRESULT)0)
#define E_FAIL ((HRESULT)0x80004005)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_OUTOFMEMORY ((HRESULT)0x8007000E)
#define COOKIE_MAGIC_GUIDATOM 0x0030

typedef uint32_t DWORD;
typedef unsigned int UINT;
typedef size_t SIZE_T;
typedef void *LPVOID;
typedef int32_t HRESULT;
typedef DWORD TfGuidAtom;

struct GUID
{
    uint64_t Low, High;
    bool operator==(const GUID &Guid) const { return Low == Guid.Low && High == Guid.High; }
};
typedef const GUID &REFGUID;

struct CCategoryMgr
{
    STDMETHODIMP RegisterGUID(REFGUID rguid, TfGuidAtom *pguidatom);
};

#define MAGIC 0x1234
#define FIRST_SIZE 10

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static bool OtherWaits, OtherDone;

struct SRWLOCK
{
    bool Held;
    int Readers;
};
#define SRWLOCK_INIT {}

static void Acquire(SRWLOCK *Lock, bool Exclusive)
{
    pthread_mutex_lock(&State);
    while (Lock->Held || (Exclusive && Lock->Readers))
    {
        OtherWaits = true;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &State);
    }
    if (Exclusive)
        Lock->Held = true;
    else
        Lock->Readers++;
    pthread_mutex_unlock(&State);
}

static void Release(SRWLOCK *Lock, bool Exclusive)
{
    pthread_mutex_lock(&State);
    if (Exclusive)
        Lock->Held = false;
    else
        Lock->Readers--;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

#define AcquireSRWLockExclusive(Lock) Acquire(Lock, true)
#define ReleaseSRWLockExclusive(Lock) Release(Lock, true)
#define AcquireSRWLockShared(Lock) Acquire(Lock, false)
#define ReleaseSRWLockShared(Lock) Release(Lock, false)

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

static void RunOtherNow(void)
{
    if (!Other || OtherThread)
        return;
    pthread_create(&OtherThread, NULL, RunOther, NULL);
    pthread_mutex_lock(&State);
    while (!OtherWaits && !OtherDone)
        pthread_cond_wait(&Changed, &State);
    pthread_mutex_unlock(&State);
}

static LPVOID cicMemAlloc(SIZE_T Size)
{
    RunOtherNow();
    return malloc(Size);
}

static void cicMemFree(LPVOID Block)
{
    free(Block);
}

static LPVOID cicMemReCalloc(LPVOID Old, SIZE_T Count, SIZE_T Size)
{
    void *New = calloc(Count, Size);

    if (Old != Current)
        StaleBlocks++;
    Current = New;
    memcpy(New, Old, Count / 2 * Size);
    memset(Old, 0xdd, Count / 2 * Size);
    RunOtherNow();
    return New;
}

#include "cookies_code.h"
#include "guidatoms_code.h"

static int Checks, Failures, Data[2 * FIRST_SIZE];
static DWORD Ids[2 * FIRST_SIZE];
static DWORD OtherId, OtherMagic, OtherIndex;
static LPVOID OtherData;
static const GUID Guids[] = { { 1, 2 }, { 3, 4 } };
static HRESULT OtherResult;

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

static void *RegisterSame(void *)
{
    OtherResult = CCategoryMgr().RegisterGUID(Guids[1], &OtherId);
    return NULL;
}

static void Reset(void)
{
    cookies = NULL;
    id_last = array_size = 0;
    Other = NULL;
    OtherThread = 0;
    OtherWaits = OtherDone = false;
    StaleBlocks = 0;
    OtherId = OtherMagic = OtherIndex = 0;
    OtherData = NULL;
}

static void Grow(void *(*Function)(void *))
{
    Reset();
    for (int i = 0; i < FIRST_SIZE; i++)
        Ids[i] = generate_Cookie(MAGIC, &Data[i]);
    Other = Function;
    Ids[FIRST_SIZE] = generate_Cookie(MAGIC, &Data[FIRST_SIZE]);
    pthread_join(OtherThread, NULL);
    CHECK(StaleBlocks == 0);
    CHECK(Ids[FIRST_SIZE] == FIRST_SIZE + 1);
    CHECK(get_Cookie_data(Ids[FIRST_SIZE]) == &Data[FIRST_SIZE]);
}

static void RegisterAtoms(void)
{
    DWORD Index = 0, Count = 0;
    TfGuidAtom First = 0, Atom = 0, Again = 0;

    Reset();
    CHECK(CCategoryMgr().RegisterGUID(Guids[0], &First) == S_OK);
    Other = RegisterSame;
    CHECK(CCategoryMgr().RegisterGUID(Guids[1], &Atom) == S_OK);
    pthread_join(OtherThread, NULL);
    CHECK(OtherResult == S_OK);
    CHECK(Atom != First);
    CHECK(OtherId == Atom);
    CHECK(CCategoryMgr().RegisterGUID(Guids[1], &Again) == S_OK);
    CHECK(Again == Atom);
    while (enumerate_Cookie(COOKIE_MAGIC_GUIDATOM, &Index))
        Count++;
    CHECK(Count == 2);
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

    RegisterAtoms();

    printf("%d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
