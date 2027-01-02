/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locks and media types for filters whose connection changes its type while another thread copies it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <pthread.h>
#include <time.h>

#define MAX_LOCKS 64
#define COPY_TIME_MS 300
#define STREAM_TIME_MS 5000

typedef struct
{
    LPCRITICAL_SECTION Section;
    pthread_mutex_t Mutex;
} LOCK;

static LOCK Locks[MAX_LOCKS];
static pthread_mutex_t LocksMutex = PTHREAD_MUTEX_INITIALIZER;
static void (*OnLock)(LPCRITICAL_SECTION Section, BOOL Entered);
static void (*DuringCopy)(void);
static LONG Allocations;
static LONG BadReads;
static LONG StreamDone;
static BOOL DoneDuringCopy;
static HRESULT (*Stream)(void);
static HRESULT StreamResult;
static pthread_t StreamThread;

const char *__asan_default_options(void)
{
    return "halt_on_error=0:suppress_equal_pcs=0";
}

static void
OnBadRead(const char *Report)
{
    BadReads++;
}

static pthread_mutex_t *
FindLock(LPCRITICAL_SECTION Section, BOOL Remove)
{
    pthread_mutexattr_t Attributes;
    LOCK *Lock = NULL;
    UINT Index;

    pthread_mutex_lock(&LocksMutex);
    for (Index = 0; Index < MAX_LOCKS && Lock == NULL; Index++)
    {
        if (Locks[Index].Section == Section)
            Lock = &Locks[Index];
    }
    for (Index = 0; Index < MAX_LOCKS && Lock == NULL; Index++)
    {
        if (Locks[Index].Section != NULL)
            continue;
        Lock = &Locks[Index];
        Lock->Section = Section;
        pthread_mutexattr_init(&Attributes);
        pthread_mutexattr_settype(&Attributes, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&Lock->Mutex, &Attributes);
    }
    if (Remove)
        Lock->Section = NULL;
    pthread_mutex_unlock(&LocksMutex);
    return &Lock->Mutex;
}

BOOL WINAPI InitializeCriticalSectionEx(LPCRITICAL_SECTION Section, DWORD SpinCount, DWORD Flags)
{
    Section->DebugInfo = (PRTL_CRITICAL_SECTION_DEBUG)-1;
    FindLock(Section, FALSE);
    return TRUE;
}

void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    InitializeCriticalSectionEx(Section, 0, 0);
}

void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
    FindLock(Section, TRUE);
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutex_lock(FindLock(Section, FALSE));
    if (OnLock != NULL)
        OnLock(Section, TRUE);
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    if (OnLock != NULL)
        OnLock(Section, FALSE);
    pthread_mutex_unlock(FindLock(Section, FALSE));
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target;

    while ((*Next++ = *Source++))
        continue;
    return Target;
}

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    __atomic_add_fetch(&Allocations, 1, __ATOMIC_SEQ_CST);
    return malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    if (Memory != NULL)
        __atomic_sub_fetch(&Allocations, 1, __ATOMIC_SEQ_CST);
    free(Memory);
}

HRESULT WINAPI CopyMediaType(AM_MEDIA_TYPE *Target, const AM_MEDIA_TYPE *Source)
{
    const BYTE *Format = Source->pbFormat;
    void (*Hook)(void) = DuringCopy;

    *Target = *Source;
    if (Format == NULL)
        return S_OK;
    if (Hook != NULL)
    {
        DuringCopy = NULL;
        Hook();
    }
    Target->pbFormat = CoTaskMemAlloc(Target->cbFormat);
    memcpy(Target->pbFormat, Format, Target->cbFormat);
    return S_OK;
}

void WINAPI FreeMediaType(AM_MEDIA_TYPE *Type)
{
    CoTaskMemFree(Type->pbFormat);
    Type->pbFormat = NULL;
}

void WINAPI DeleteMediaType(AM_MEDIA_TYPE *Type)
{
    FreeMediaType(Type);
    CoTaskMemFree(Type);
}

void strmbase_dump_media_type(const AM_MEDIA_TYPE *Type)
{
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *Format, ...)
{
    return "";
}

static BOOL
WaitForStream(DWORD Milliseconds)
{
    struct timespec Pause = { 0, 1000000 };

    while (Milliseconds-- != 0 && !__atomic_load_n(&StreamDone, __ATOMIC_SEQ_CST))
        nanosleep(&Pause, NULL);
    return __atomic_load_n(&StreamDone, __ATOMIC_SEQ_CST) != 0;
}

static void *
RunStream(void *Context)
{
    StreamResult = Stream();
    __atomic_store_n(&StreamDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void
StartStream(void)
{
    StreamDone = 0;
    pthread_create(&StreamThread, NULL, RunStream, NULL);
}

static void
StartStreamDuringCopy(void)
{
    StartStream();
    DoneDuringCopy = WaitForStream(COPY_TIME_MS);
}

static void
CheckConnectionType(const char *Name, struct strmbase_pin *Pin, const void *Format, ULONG Length)
{
    AM_MEDIA_TYPE Type = { 0 };
    HRESULT Result = IPin_ConnectionMediaType(&Pin->IPin_iface, &Type);

    HOST_CHECK_MSG(Result == S_OK, "%s: the type of the connection returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Type.cbFormat == Length && !memcmp(Type.pbFormat, Format, Length), "%s: another format", Name);
    FreeMediaType(&Type);
}

static void
CheckChangeUnderFilterLock(const char *Name, struct strmbase_pin *Pin, const void *NewFormat, ULONG Length)
{
    EnterCriticalSection(&Pin->filter->filter_cs);
    StartStream();
    HOST_CHECK_MSG(WaitForStream(STREAM_TIME_MS), "%s: the stream waits for the lock of the filter", Name);
    LeaveCriticalSection(&Pin->filter->filter_cs);
    pthread_join(StreamThread, NULL);
    HOST_CHECK_MSG(StreamResult == S_OK, "%s: the sample returned %08x", Name, (unsigned)StreamResult);
    CheckConnectionType(Name, Pin, NewFormat, Length);
}

static void
CheckChangeDuringCopy(const char *Name, struct strmbase_pin *Pin, const void *OldFormat, const void *NewFormat, ULONG Length)
{
    BadReads = 0;
    DuringCopy = StartStreamDuringCopy;
    CheckConnectionType(Name, Pin, OldFormat, Length);
    pthread_join(StreamThread, NULL);
    HOST_CHECK_MSG(StreamResult == S_OK, "%s: the sample returned %08x", Name, (unsigned)StreamResult);
    HOST_CHECK_MSG(!DoneDuringCopy, "%s: the type changed in the middle of the copy", Name);
    HOST_CHECK_MSG(BadReads == 0, "%s: %d reads of a format that is not there", Name, (int)BadReads);
    CheckConnectionType(Name, Pin, NewFormat, Length);
}
