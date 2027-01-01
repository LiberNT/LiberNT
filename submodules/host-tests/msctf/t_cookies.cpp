/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two threads use the cookies and the GUID atoms of msctf while one of them changes the table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/ctf/msctf/msctf.cpp"
#define __wine_dbch___default CategoryChannel
#define __wine_dbch_msctf CategoryNamedChannel
#include "base/ctf/msctf/categorymgr.cpp"
#include <hostcheck.h>
#include <hostwine.h>
#include <pthread.h>

#define MAGIC 0x1234
#define FIRST_SIZE 10

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static bool OtherWaits, OtherDone;

#define HELD ((PVOID)(LONG_PTR)-1)

static void Acquire(PSRWLOCK Lock, bool Exclusive)
{
    pthread_mutex_lock(&State);
    while (Lock->Ptr == HELD || (Exclusive && Lock->Ptr))
    {
        OtherWaits = true;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &State);
    }
    Lock->Ptr = Exclusive ? HELD : (PVOID)((ULONG_PTR)Lock->Ptr + 1);
    pthread_mutex_unlock(&State);
}

static void Release(PSRWLOCK Lock, bool Exclusive)
{
    pthread_mutex_lock(&State);
    HOST_CHECK(Exclusive ? Lock->Ptr == HELD : Lock->Ptr && Lock->Ptr != HELD);
    Lock->Ptr = Exclusive ? NULL : (PVOID)((ULONG_PTR)Lock->Ptr - 1);
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { Acquire(Lock, true); }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { Release(Lock, true); }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { Acquire(Lock, false); }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { Release(Lock, false); }

static void *(*Other)(void *);
static pthread_t OtherThread;
static void *Current;
static int StaleBlocks;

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

/* Only the table of cookies is allocated cleared */
HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size)
{
    if (Flags & LMEM_ZEROINIT)
        return Current = calloc(1, Size);
    RunOtherNow();
    return malloc(Size);
}

HLOCAL WINAPI LocalFree(HLOCAL Block)
{
    free(Block);
    return NULL;
}

LPVOID cicMemReCalloc(LPVOID Old, SIZE_T Count, SIZE_T Size) noexcept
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

static int Data[2 * FIRST_SIZE];
static DWORD Ids[2 * FIRST_SIZE];
static DWORD OtherId, OtherMagic, OtherIndex;
static LPVOID OtherData;
static const GUID Guids[] = { { 1, 2 }, { 3, 4 } };
static HRESULT OtherResult;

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
    HOST_CHECK(StaleBlocks == 0);
    HOST_CHECK(Ids[FIRST_SIZE] == FIRST_SIZE + 1);
    HOST_CHECK(get_Cookie_data(Ids[FIRST_SIZE]) == &Data[FIRST_SIZE]);
}

static void RegisterAtoms(void)
{
    DWORD Index = 0, Count = 0;
    TfGuidAtom First = 0, Atom = 0, Again = 0;

    Reset();
    HOST_CHECK(CCategoryMgr().RegisterGUID(Guids[0], &First) == S_OK);
    Other = RegisterSame;
    HOST_CHECK(CCategoryMgr().RegisterGUID(Guids[1], &Atom) == S_OK);
    pthread_join(OtherThread, NULL);
    HOST_CHECK(OtherResult == S_OK);
    HOST_CHECK(Atom != First);
    HOST_CHECK(OtherId == Atom);
    HOST_CHECK(CCategoryMgr().RegisterGUID(Guids[1], &Again) == S_OK);
    HOST_CHECK(Again == Atom);
    while (enumerate_Cookie(COOKIE_MAGIC_GUIDATOM, &Index))
        Count++;
    HOST_CHECK(Count == 2);
}

int main(void)
{
    Grow(AddOne);
    HOST_CHECK(OtherId != 0);
    HOST_CHECK(OtherId != Ids[FIRST_SIZE]);
    HOST_CHECK(get_Cookie_data(OtherId) == &Data[FIRST_SIZE + 1]);

    Grow(ReadMagic);
    HOST_CHECK(OtherMagic == MAGIC);

    Grow(ReadData);
    HOST_CHECK(OtherData == &Data[3]);

    Grow(RemoveOne);
    HOST_CHECK(OtherData == &Data[3]);
    HOST_CHECK(get_Cookie_data(Ids[3]) == NULL);
    HOST_CHECK(remove_Cookie(Ids[3]) == NULL);

    Grow(Enumerate);
    HOST_CHECK(OtherId == Ids[3]);
    HOST_CHECK(OtherIndex == 4);

    RegisterAtoms();

    return HOST_CHECK_DONE();
}
