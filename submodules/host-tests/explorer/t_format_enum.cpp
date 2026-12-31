/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Each format enumerator owns its copy of the formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostshell.h"
#include "dll/win32/shell32/CIDLDataObj.cpp"

extern "C" const IID IID_IEnumFORMATETC = { 0x00000103, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static CComModule Module;
static LONG Blocks;
static BOOL FailAllocation;

extern "C"
{
LPVOID WINAPI SHAlloc(SIZE_T Size)
{
    if (FailAllocation)
        return NULL;
    Blocks++;
    return malloc(Size);
}

void WINAPI SHFree(LPVOID Memory)
{
    if (Memory)
        Blocks--;
    free(Memory);
}
}

int main()
{
    FORMATETC Formats[2] = {}, Output[3] = {};
    IEnumFORMATETC *First, *Second;
    ULONG Fetched = 0;

    Formats[0].cfFormat = 1;
    Formats[1].cfFormat = 2;
    HOST_CHECK(IEnumFORMATETC_Constructor(2, Formats, &First) == S_OK);
    HOST_CHECK(Blocks == 1);

    FailAllocation = TRUE;
    HOST_CHECK(IEnumFORMATETC_Constructor(2, Formats, &Second) == E_OUTOFMEMORY);
    HOST_CHECK(First->Clone(&Second) == E_OUTOFMEMORY);
    FailAllocation = FALSE;
    HOST_CHECK(Blocks == 1);

    Formats[0].cfFormat = 3;
    HOST_CHECK(IEnumFORMATETC_Constructor(2, Formats, &Second) == S_OK);
    HOST_CHECK(Blocks == 2);
    HOST_CHECK(Second->Next(1, Output, NULL) == S_OK && Output[0].cfFormat == 3);
    HOST_CHECK(Second->Release() == 0);
    HOST_CHECK(Blocks == 1);

    HOST_CHECK(First->Clone(&Second) == S_OK);
    HOST_CHECK(Blocks == 2);
    HOST_CHECK(First->Next(3, Output, &Fetched) == S_FALSE && Fetched == 2);
    HOST_CHECK(Output[0].cfFormat == 1 && Output[1].cfFormat == 2);
    HOST_CHECK(First->Release() == 0);
    HOST_CHECK(Blocks == 1);
    ZeroMemory(Output, sizeof(Output));
    HOST_CHECK(Second->Next(2, Output, &Fetched) == S_OK && Fetched == 2);
    HOST_CHECK(Output[0].cfFormat == 1 && Output[1].cfFormat == 2);
    HOST_CHECK(Second->Release() == 0);
    HOST_CHECK(Blocks == 0);
    HOST_CHECK(Formats[0].cfFormat == 3 && Formats[1].cfFormat == 2);
    return HOST_CHECK_DONE();
}
