/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of the shell format enumerator's private copy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int32_t HRESULT;
typedef uint32_t DWORD, ULONG, UINT;
#define WINAPI
#define TRACE(...)
#define S_OK 0
#define S_FALSE 1
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define E_INVALIDARG ((HRESULT)0x80070057)

struct DVTARGETDEVICE;
struct FORMATETC
{
    uint16_t cfFormat;
    DVTARGETDEVICE *ptd;
    DWORD dwAspect;
    int32_t lindex;
    DWORD tymed;
};
typedef FORMATETC *LPFORMATETC;

static FORMATETC Storage[2][2];
static bool Live[2], FailAllocation;

static void *SHAlloc(size_t Bytes)
{
    if (FailAllocation)
        return NULL;
    if (Bytes != sizeof(Storage[0]))
        abort();
    for (UINT i = 0; i < 2; ++i)
    {
        if (!Live[i])
        {
            Live[i] = true;
            return Storage[i];
        }
    }
    abort();
}

void SHFree(void *Block)
{
    if (!Block)
        return;
    for (UINT i = 0; i < 2; ++i)
    {
        if (Block == Storage[i] && Live[i])
        {
            Live[i] = false;
            return;
        }
    }
    abort();
}

struct IEnumFORMATETCImpl
{
    UINT posFmt, countFmt;
    LPFORMATETC pFmt;
    IEnumFORMATETCImpl();
    ~IEnumFORMATETCImpl();
    HRESULT Initialize(UINT Count, const FORMATETC Formats[]);
    HRESULT Next(ULONG Count, FORMATETC *Formats, ULONG *Fetched);
};

#include "format_enum.inc"

int main()
{
    FORMATETC Formats[2] = {}, Output[2] = {};
    Formats[0].cfFormat = 1;
    Formats[1].cfFormat = 2;
    {
        IEnumFORMATETCImpl First;
        HRESULT Result = First.Initialize(2, Formats);
        HOST_CHECK(Result == S_OK);
        HOST_CHECK(Live[0] && !Live[1]);
        {
            IEnumFORMATETCImpl Failed;
            FailAllocation = true;
            Result = Failed.Initialize(2, Formats);
            FailAllocation = false;
            HOST_CHECK(Result == E_OUTOFMEMORY);
        }
        HOST_CHECK(Live[0] && !Live[1]);
        Formats[0].cfFormat = 3;
        {
            IEnumFORMATETCImpl Second;
            Result = Second.Initialize(2, Formats);
            HOST_CHECK(Result == S_OK);
            HOST_CHECK(Live[0] && Live[1]);
        }
        HOST_CHECK(Live[0] && !Live[1]);
        ULONG Fetched = 0;
        Result = First.Next(2, Output, &Fetched);
        HOST_CHECK(Result == S_OK);
        HOST_CHECK(Fetched == 2);
        HOST_CHECK(Output[0].cfFormat == 1);
        HOST_CHECK(Output[1].cfFormat == 2);
    }
    HOST_CHECK(!Live[0] && !Live[1]);
    HOST_CHECK(Formats[0].cfFormat == 3);
    HOST_CHECK(Formats[1].cfFormat == 2);
    return HOST_CHECK_DONE();
}
