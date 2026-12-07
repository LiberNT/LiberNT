/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the router information block helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <mprapi.h>
#include <rtinfo.h>

static DWORD (WINAPI *pMprInfoCreate)(DWORD, LPVOID *);
static DWORD (WINAPI *pMprInfoDelete)(LPVOID);
static DWORD (WINAPI *pMprInfoRemoveAll)(LPVOID, LPVOID *);
static DWORD (WINAPI *pMprInfoDuplicate)(LPVOID, LPVOID *);
static DWORD (WINAPI *pMprInfoBlockAdd)(LPVOID, DWORD, DWORD, DWORD, LPBYTE, LPVOID *);
static DWORD (WINAPI *pMprInfoBlockSet)(LPVOID, DWORD, DWORD, DWORD, LPBYTE, LPVOID *);
static DWORD (WINAPI *pMprInfoBlockRemove)(LPVOID, DWORD, LPVOID *);
static DWORD (WINAPI *pMprInfoBlockFind)(LPVOID, DWORD, LPDWORD, LPDWORD, LPBYTE *);
static DWORD (WINAPI *pMprInfoBlockQuerySize)(LPVOID);

#define CheckBlock(Header, Expected) CheckBlockLine(__LINE__, Header, Expected, ARRAYSIZE(Expected))

static VOID CheckBlockLine(int Line, LPVOID Header, const DWORD *Expected, DWORD Count)
{
    DWORD Size, Index;

    ok_(__FILE__, Line)(Header != NULL, "no header\n");
    if (!Header)
        return;
    Size = pMprInfoBlockQuerySize(Header);
    ok_(__FILE__, Line)(Size == Count * sizeof(DWORD), "size %lu, %lu expected\n", Size, Count * (DWORD)sizeof(DWORD));
    for (Index = 0; Index < Count && Index * sizeof(DWORD) < Size; Index++)
    {
        ok_(__FILE__, Line)(((DWORD *)Header)[Index] == Expected[Index], "dword %lu: %08lx, %08lx expected\n", Index,
                            ((DWORD *)Header)[Index], Expected[Index]);
    }
}

START_TEST(InfoBlock)
{
    static const DWORD Empty[] = { 1, 12, 0 };
    static const DWORD EmptyVersion2[] = { 2, 12, 0 };
    static const DWORD One[] = { 1, 0x30, 1, 0x10, 6, 2, 0x20, 0, 0x04030201, 0x08070605, 0x0c0b0a09, 0 };
    static const DWORD Two[] = { 1, 0x48, 2, 0x10, 6, 2, 0x30, 0x20, 4, 1, 0x40, 0,
                                 0x04030201, 0x08070605, 0x0c0b0a09, 0, 0xa4a3a2a1, 0 };
    static const DWORD Three[] = { 1, 0x60, 3, 0x10, 6, 2, 0x40, 0x20, 4, 1, 0x50, 5, 3, 1, 0x58, 0,
                                   0x04030201, 0x08070605, 0x0c0b0a09, 0, 0xa4a3a2a1, 0, 0x00030201, 0 };
    static const DWORD NoItems[] = { 1, 0x58, 3, 0x10, 6, 2, 0x40, 0x20, 4, 1, 0x50, 0x30, 4, 0, 0x58, 0,
                                     0x04030201, 0x08070605, 0x0c0b0a09, 0, 0xa4a3a2a1, 0 };
    static const DWORD NoSize[] = { 1, 0x58, 3, 0x10, 6, 2, 0x40, 0x20, 4, 1, 0x50, 0x31, 0, 1, 0x58, 0,
                                    0x04030201, 0x08070605, 0x0c0b0a09, 0, 0xa4a3a2a1, 0 };
    static const DWORD Replaced[] = { 1, 0x40, 2, 0x20, 4, 1, 0x30, 0x10, 3, 1, 0x38, 0, 0xa4a3a2a1, 0, 0x00a3a2a1, 0 };
    static const DWORD Emptied[] = { 1, 0x38, 2, 0x20, 4, 1, 0x30, 0x10, 4, 0, 0x38, 0, 0xa4a3a2a1, 0 };
    static const DWORD Removed[] = { 1, 0x28, 1, 0x20, 4, 1, 0x20, 0, 0xa4a3a2a1, 0 };
    static const DWORD Version2[] = { 2, 0x28, 1, 0x20, 4, 1, 0x20, 0, 0xa4a3a2a1, 0 };
    static const DWORD Sparse[] = { 1, 0x40, 1, 0x10, 4, 1, 0x38, 0, 0, 0, 0, 0, 0, 0, 0xa4a3a2a1, 0 };
    BYTE Data[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, Data2[] = { 0xa1, 0xa2, 0xa3, 0xa4 }, *Found;
    LPVOID Header0 = NULL, Header1 = NULL, Header2 = NULL, Header3 = NULL, Result;
    DWORD Size, Count;
    HMODULE Module;

    Module = LoadLibraryW(L"mprapi.dll");
    ok(Module != NULL, "mprapi: %lu\n", GetLastError());
    if (!Module)
        return;
    pMprInfoCreate = (PVOID)GetProcAddress(Module, "MprInfoCreate");
    pMprInfoDelete = (PVOID)GetProcAddress(Module, "MprInfoDelete");
    pMprInfoRemoveAll = (PVOID)GetProcAddress(Module, "MprInfoRemoveAll");
    pMprInfoDuplicate = (PVOID)GetProcAddress(Module, "MprInfoDuplicate");
    pMprInfoBlockAdd = (PVOID)GetProcAddress(Module, "MprInfoBlockAdd");
    pMprInfoBlockSet = (PVOID)GetProcAddress(Module, "MprInfoBlockSet");
    pMprInfoBlockRemove = (PVOID)GetProcAddress(Module, "MprInfoBlockRemove");
    pMprInfoBlockFind = (PVOID)GetProcAddress(Module, "MprInfoBlockFind");
    pMprInfoBlockQuerySize = (PVOID)GetProcAddress(Module, "MprInfoBlockQuerySize");

    ok(pMprInfoCreate(RTR_INFO_BLOCK_VERSION, &Header0) == NO_ERROR, "create\n");
    CheckBlock(Header0, Empty);
    ok(pMprInfoBlockAdd(Header0, 0x10, 6, 2, Data, &Header1) == NO_ERROR, "add first\n");
    CheckBlock(Header1, One);
    ok(pMprInfoBlockAdd(Header1, 0x20, 4, 1, Data2, &Header2) == NO_ERROR, "add second\n");
    CheckBlock(Header2, Two);
    Result = NULL;
    ok(pMprInfoBlockAdd(Header2, 0x05, 3, 1, Data, &Result) == NO_ERROR, "add third\n");
    CheckBlock(Result, Three);
    pMprInfoDelete(Result);

    Result = (LPVOID)0x77;
    ok(pMprInfoBlockAdd(Header2, 0x10, 4, 1, Data2, &Result) == ERROR_INVALID_PARAMETER && Result == (LPVOID)0x77,
       "existing type: %p\n", Result);
    Result = NULL;
    ok(pMprInfoBlockAdd(Header2, 0x30, 4, 0, NULL, &Result) == NO_ERROR, "no items\n");
    CheckBlock(Result, NoItems);
    pMprInfoDelete(Result);
    Result = NULL;
    ok(pMprInfoBlockAdd(Header2, 0x31, 0, 1, Data, &Result) == NO_ERROR, "no size\n");
    CheckBlock(Result, NoSize);
    pMprInfoDelete(Result);
    Result = (LPVOID)0x77;
    ok(pMprInfoBlockAdd(Header2, 0x32, 4, 1, NULL, &Result) == ERROR_INVALID_PARAMETER && Result == (LPVOID)0x77,
       "no data: %p\n", Result);

    Size = Count = 0x77;
    Found = NULL;
    ok(pMprInfoBlockFind(Header2, 0x10, &Size, &Count, &Found) == NO_ERROR && Size == 6 && Count == 2 &&
       Found == (LPBYTE)Header2 + 0x30, "find: %lu %lu %p\n", Size, Count, Found);
    Size = Count = 0x77;
    Found = (LPBYTE)0x77;
    ok(pMprInfoBlockFind(Header2, 0x99, &Size, &Count, &Found) == ERROR_NOT_FOUND && Size == 0x77 && Count == 0x77 &&
       Found == (LPBYTE)0x77, "find missing\n");
    ok(pMprInfoBlockFind(Header2, 0x20, NULL, NULL, NULL) == NO_ERROR, "find without outputs\n");

    Result = NULL;
    ok(pMprInfoBlockSet(Header2, 0x10, 3, 1, Data2, &Result) == NO_ERROR, "set\n");
    CheckBlock(Result, Replaced);
    pMprInfoDelete(Result);
    Result = (LPVOID)0x77;
    ok(pMprInfoBlockSet(Header2, 0x40, 4, 1, Data2, &Result) == ERROR_INVALID_PARAMETER && !Result, "set missing: %p\n",
       Result);
    Result = NULL;
    ok(pMprInfoBlockSet(Header2, 0x10, 4, 0, NULL, &Result) == NO_ERROR, "set no items\n");
    CheckBlock(Result, Emptied);
    pMprInfoDelete(Result);

    Result = NULL;
    ok(pMprInfoBlockRemove(Header2, 0x10, &Result) == NO_ERROR, "remove\n");
    CheckBlock(Result, Removed);
    pMprInfoDelete(Result);
    Result = (LPVOID)0x77;
    ok(pMprInfoBlockRemove(Header2, 0x99, &Result) == ERROR_INVALID_PARAMETER && !Result, "remove missing: %p\n", Result);

    Result = NULL;
    ok(pMprInfoRemoveAll(Header2, &Result) == NO_ERROR, "remove all\n");
    CheckBlock(Result, Empty);
    pMprInfoDelete(Result);
    Result = NULL;
    ok(pMprInfoDuplicate(Header2, &Result) == NO_ERROR, "duplicate\n");
    CheckBlock(Result, Two);
    pMprInfoDelete(Result);

    ok(pMprInfoCreate(2, &Header3) == NO_ERROR, "create version 2\n");
    CheckBlock(Header3, EmptyVersion2);
    Result = NULL;
    ok(pMprInfoBlockAdd(Header3, 0x20, 4, 1, Data2, &Result) == NO_ERROR, "add version 2\n");
    CheckBlock(Result, Version2);
    pMprInfoDelete(Header3);
    Header3 = Result;
    Result = NULL;
    ok(pMprInfoRemoveAll(Header3, &Result) == NO_ERROR, "remove all version 2\n");
    CheckBlock(Result, EmptyVersion2);
    pMprInfoDelete(Result);
    pMprInfoDelete(Header3);

    {
        DWORD Block[16] = { 1, 0x40, 1, 0x10, 4, 1, 0x38 };

        Block[14] = 0xa4a3a2a1;
        Result = NULL;
        ok(pMprInfoDuplicate(Block, &Result) == NO_ERROR, "duplicate sparse\n");
        CheckBlock(Result, Sparse);
        pMprInfoDelete(Result);
        Result = NULL;
        ok(pMprInfoBlockAdd(Block, 0x20, 4, 1, Data2, &Result) == NO_ERROR, "add to sparse\n");
        if (Result)
        {
            static const DWORD Packed[] = { 1, 0x40, 2, 0x10, 4, 1, 0x30, 0x20, 4, 1, 0x38, 0, 0xa4a3a2a1, 0, 0xa4a3a2a1, 0 };

            CheckBlock(Result, Packed);
            pMprInfoDelete(Result);
        }
    }

    ok(pMprInfoBlockQuerySize(NULL) == 0, "size of nothing\n");
    ok(pMprInfoDelete(NULL) == ERROR_INVALID_PARAMETER, "delete nothing\n");
    ok(pMprInfoCreate(RTR_INFO_BLOCK_VERSION, NULL) == ERROR_INVALID_PARAMETER, "create without output\n");
    Result = (LPVOID)0x77;
    ok(pMprInfoBlockAdd(NULL, 0x10, 4, 1, Data2, &Result) == ERROR_INVALID_PARAMETER && Result == (LPVOID)0x77,
       "add without header\n");
    ok(pMprInfoBlockFind(NULL, 0x10, NULL, NULL, NULL) == ERROR_INVALID_PARAMETER, "find without header\n");

    ok(pMprInfoDelete(Header2) == NO_ERROR, "delete\n");
    pMprInfoDelete(Header1);
    pMprInfoDelete(Header0);
    FreeLibrary(Module);
}
