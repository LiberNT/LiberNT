/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for EnumMonitorsW RPC alignment, buffer sizing, and return semantics
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <string.h>

#define GUARD_SIZE 16
#define GUARD_BYTE 0xA5
#define FILL_BYTE  0xCC

C_ASSERT(sizeof(MONITOR_INFO_1W) == sizeof(LPWSTR));
C_ASSERT(sizeof(MONITOR_INFO_2W) == 3 * sizeof(LPWSTR));
C_ASSERT(FIELD_OFFSET(MONITOR_INFO_1W, pName) == 0);
C_ASSERT(FIELD_OFFSET(MONITOR_INFO_2W, pName) == 0);
C_ASSERT(FIELD_OFFSET(MONITOR_INFO_2W, pEnvironment) == sizeof(LPWSTR));
C_ASSERT(FIELD_OFFSET(MONITOR_INFO_2W, pDLLName) == 2 * sizeof(LPWSTR));

static DWORD
GetRpcAlignSize(void)
{
    BOOL bWow64 = FALSE;
    if (sizeof(ULONG_PTR) == sizeof(DWORD) &&
        IsWow64Process(GetCurrentProcess(), &bWow64) && bWow64)
        return (DWORD)sizeof(ULONG64);
    return (DWORD)sizeof(ULONG_PTR);
}

static BOOL
IsValidWideStringInBuf(const BYTE *pBuf, DWORD cbBuf, const WCHAR *pStr, DWORD *pcbWithNul)
{
    const BYTE *pEnd = pBuf + cbBuf;
    const BYTE *pCur = (const BYTE *)pStr;
    DWORD cb = 0;

    if (!pStr || pCur < pBuf || pCur >= pEnd)
        return FALSE;

    while ((SIZE_T)(pEnd - pCur) >= sizeof(WCHAR))
    {
        WCHAR ch;
        CopyMemory(&ch, pCur, sizeof(ch));
        cb += sizeof(WCHAR);
        pCur += sizeof(WCHAR);
        if (ch == L'\0')
        {
            if (pcbWithNul)
                *pcbWithNul = cb;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
CompareUnalignedWideStr(const WCHAR *pUnaligned, const WCHAR *pExpected)
{
    const BYTE *pCur = (const BYTE *)pUnaligned;
    SIZE_T i;

    for (i = 0;; i++)
    {
        WCHAR ch;
        CopyMemory(&ch, pCur + i * sizeof(WCHAR), sizeof(ch));
        if (ch != pExpected[i])
            return FALSE;
        if (ch == L'\0')
            return TRUE;
    }
}

static PBYTE
AllocGuarded(DWORD shift, DWORD cbBuf, PBYTE *ppRaw)
{
    PBYTE pRaw = HeapAlloc(GetProcessHeap(), 0, 8 + GUARD_SIZE + shift + cbBuf + GUARD_SIZE);
    PBYTE pBuf;

    *ppRaw = pRaw;
    if (!pRaw)
        return NULL;

    pBuf = (PBYTE)(((ULONG_PTR)pRaw + GUARD_SIZE + 7) & ~(ULONG_PTR)7) + shift;
    memset(pBuf - GUARD_SIZE, GUARD_BYTE, GUARD_SIZE);
    memset(pBuf, FILL_BYTE, cbBuf);
    memset(pBuf + cbBuf, GUARD_BYTE, GUARD_SIZE);
    return pBuf;
}

static BOOL
CheckGuards(const BYTE *pBuf, DWORD cbBuf)
{
    const BYTE *pPre = pBuf - GUARD_SIZE;
    const BYTE *pPost = pBuf + cbBuf;
    DWORD i;

    for (i = 0; i < GUARD_SIZE; i++)
    {
        if (pPre[i] != GUARD_BYTE || pPost[i] != GUARD_BYTE)
            return FALSE;
    }
    return TRUE;
}

static BOOL
ValidateBaselineEntries(DWORD Level, DWORD cbRpcAlign, const BYTE *pBuf, DWORD cbBuf,
                        DWORD cCount, const char *Tag, DWORD *pcbPackedOut)
{
    const DWORD cFields = (Level == 1) ? 1u : 3u;
    const DWORD cbClientStruct = cFields * (DWORD)sizeof(LPWSTR);
    const DWORD cbWireStruct = cFields * cbRpcAlign;
    DWORD cbPacked = 0, i, f;
    BOOL bAllValid = TRUE;

    for (i = 0; i < cCount; i++)
    {
        LPWSTR apFields[3];
        CopyMemory(apFields, pBuf + (SIZE_T)i * cbClientStruct, cbClientStruct);
        cbPacked += cbWireStruct;
        for (f = 0; f < cFields; f++)
        {
            DWORD cbStr = 0;
            BOOL bValid = IsValidWideStringInBuf(pBuf, cbBuf, apFields[f], &cbStr);
            ok(bValid, "%s L%lu[%lu] field %lu invalid\n", Tag, Level, i, f);
            if (!bValid)
                bAllValid = FALSE;
            else
                cbPacked += cbStr;
        }
    }
    *pcbPackedOut = cbPacked;
    return bAllValid;
}

static void
CompareMonitorArrays(DWORD Level, const BYTE *pBase, const BYTE *pTest, DWORD cbTest,
                     DWORD cCount, const char *Tag, DWORD shift, DWORD extra)
{
    const DWORD cFields = (Level == 1) ? 1u : 3u;
    const DWORD cbStruct = cFields * (DWORD)sizeof(LPWSTR);
    DWORD i, f;

    for (i = 0; i < cCount; i++)
    {
        LPWSTR aBase[3], aTest[3];
        CopyMemory(aBase, pBase + (SIZE_T)i * cbStruct, cbStruct);
        CopyMemory(aTest, pTest + (SIZE_T)i * cbStruct, cbStruct);
        for (f = 0; f < cFields; f++)
        {
            ok(IsValidWideStringInBuf(pTest, cbTest, aTest[f], NULL) &&
               CompareUnalignedWideStr(aTest[f], aBase[f]),
               "%s L%lu(shift=%lu +%lu)[%lu] field %lu mismatch\n",
               Tag, Level, shift, extra, i, f);
        }
    }
}

static void
CheckNullBufCall(DWORD Level, DWORD sz, DWORD expErr, DWORD expNeeded, const char *Tag)
{
    DWORD cbOut = 0xDEADBEEF, cRet = 0xDEADBEEF, err;
    BOOL okRet;

    SetLastError(0xDEADBEEF);
    okRet = EnumMonitorsW(NULL, Level, NULL, sz, &cbOut, &cRet);
    err = GetLastError();
    ok(!okRet && err == expErr && cbOut == expNeeded && cRet == 0,
       "%s L%lu NULL/%lu ret=%d err=%lu/%lu cb=%lu/%lu cRet=%lu\n",
       Tag, Level, sz, okRet, err, expErr, cbOut, expNeeded, cRet);
}

static DWORD
VerifyLevelMatrix(DWORD Level, DWORD MinExpectedCount, const char *Tag)
{
    static const DWORD extraSizes[] = { 0, 1, 3, 4, 7, 8, 64 };
    const DWORD cbRpcAlign = GetRpcAlignSize();
    const DWORD cbWireStruct = ((Level == 1) ? 1u : 3u) * cbRpcAlign;
    DWORD cbNeeded = 0xDEADBEEF, cReturned = 0xDEADBEEF;
    DWORD cbOut, cRet, err, cbPacked, cbAligned, cBaseCount;
    DWORD sz, shift, idx;
    PBYTE pBaseRaw = NULL, pBaseBuf;
    BOOL okRet;

    SetLastError(0xDEADBEEF);
    okRet = EnumMonitorsW(NULL, Level, NULL, 0, &cbNeeded, &cReturned);
    err = GetLastError();
    ok(!okRet && err == ERROR_INSUFFICIENT_BUFFER &&
       cbNeeded > 0 && (cbNeeded % cbRpcAlign) == 0 && cReturned == 0,
       "%s L%lu NULL/0 ret=%d err=%lu cb=%lu align=%lu cRet=%lu\n",
       Tag, Level, okRet, err, cbNeeded, cbRpcAlign, cReturned);
    if (cbNeeded == 0)
        return 0;

    for (sz = 1; sz < cbRpcAlign; sz++)
        CheckNullBufCall(Level, sz, ERROR_INSUFFICIENT_BUFFER, cbNeeded, Tag);
    CheckNullBufCall(Level, cbRpcAlign, ERROR_INVALID_USER_BUFFER, 0, Tag);
    CheckNullBufCall(Level, cbNeeded, ERROR_INVALID_USER_BUFFER, 0, Tag);

    pBaseBuf = AllocGuarded(0, cbNeeded, &pBaseRaw);
    ok(pBaseBuf != NULL, "%s L%lu baseline HeapAlloc(%lu) failed\n", Tag, Level, cbNeeded);
    if (!pBaseBuf)
        return 0;

    cbOut = 0xDEADBEEF;
    cRet = 0xDEADBEEF;
    SetLastError(0xDEADBEEF);
    okRet = EnumMonitorsW(NULL, Level, pBaseBuf, cbNeeded, &cbOut, &cRet);
    err = GetLastError();
    ok(okRet && err == ERROR_SUCCESS && cbOut == cbNeeded &&
       cRet >= MinExpectedCount && cRet <= cbNeeded / cbWireStruct &&
       CheckGuards(pBaseBuf, cbNeeded),
       "%s L%lu baseline ret=%d err=%lu cb=%lu/%lu cRet=%lu [%lu..%lu]\n",
       Tag, Level, okRet, err, cbOut, cbNeeded, cRet, MinExpectedCount, cbNeeded / cbWireStruct);
    if (!okRet || cRet == 0 || cRet > cbNeeded / cbWireStruct)
    {
        HeapFree(GetProcessHeap(), 0, pBaseRaw);
        return 0;
    }

    cBaseCount = cRet;
    if (!ValidateBaselineEntries(Level, cbRpcAlign, pBaseBuf, cbNeeded, cBaseCount, Tag, &cbPacked))
    {
        HeapFree(GetProcessHeap(), 0, pBaseRaw);
        return 0;
    }

    cbAligned = (cbPacked + cbRpcAlign - 1) & ~(cbRpcAlign - 1);
    ok(cbPacked <= cbNeeded && cbAligned == cbNeeded,
       "%s L%lu packed=%lu aligned=%lu cbNeeded=%lu\n", Tag, Level, cbPacked, cbAligned, cbNeeded);

    for (shift = 0; shift < 8; shift++)
    {
        const BOOL bClientAligned = (sizeof(ULONG_PTR) == sizeof(DWORD)) || ((shift % sizeof(DWORD)) == 0);

        if (shift == 0 || shift == 1 || shift == 4)
        {
            DWORD shortSizes[5], nShort = 0;
            shortSizes[nShort++] = 0;
            shortSizes[nShort++] = 1;
            if (cbNeeded > cbRpcAlign)
            {
                shortSizes[nShort++] = cbRpcAlign;
                shortSizes[nShort++] = cbNeeded - cbRpcAlign;
            }
            if (cbNeeded > 1)
                shortSizes[nShort++] = cbNeeded - 1;

            for (idx = 0; idx < nShort; idx++)
            {
                PBYTE pRaw, pTest;
                sz = shortSizes[idx];
                pTest = AllocGuarded(shift, sz, &pRaw);
                ok(pTest != NULL, "%s L%lu short(shift=%lu sz=%lu) HeapAlloc failed\n", Tag, Level, shift, sz);
                if (!pTest)
                    continue;
                cbOut = 0xDEADBEEF;
                cRet = 0xDEADBEEF;
                SetLastError(0xDEADBEEF);
                okRet = EnumMonitorsW(NULL, Level, pTest, sz, &cbOut, &cRet);
                ok(!okRet && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
                   cbOut == cbNeeded && cRet == 0 && CheckGuards(pTest, sz),
                   "%s L%lu short(shift=%lu sz=%lu) ret=%d err=%lu cb=%lu/%lu cRet=%lu\n",
                   Tag, Level, shift, sz, okRet, GetLastError(), cbOut, cbNeeded, cRet);
                HeapFree(GetProcessHeap(), 0, pRaw);
            }
        }

        for (idx = 0; idx < _countof(extraSizes); idx++)
        {
            PBYTE pRaw, pTest;
            sz = cbNeeded + extraSizes[idx];
            pTest = AllocGuarded(shift, sz, &pRaw);
            ok(pTest != NULL, "%s L%lu(shift=%lu +%lu) HeapAlloc failed\n", Tag, Level, shift, extraSizes[idx]);
            if (!pTest)
                continue;

            cbOut = 0xDEADBEEF;
            cRet = 0xDEADBEEF;
            SetLastError(0xDEADBEEF);
            okRet = EnumMonitorsW(NULL, Level, pTest, sz, &cbOut, &cRet);
            err = GetLastError();
            ok(cbOut == cbNeeded && cRet == cBaseCount && CheckGuards(pTest, sz),
               "%s L%lu(shift=%lu +%lu) cb=%lu/%lu cRet=%lu/%lu\n",
               Tag, Level, shift, extraSizes[idx], cbOut, cbNeeded, cRet, cBaseCount);

            if (bClientAligned)
            {
                ok(okRet && err == ERROR_SUCCESS,
                   "%s L%lu(shift=%lu +%lu) ret=%d err=%lu\n", Tag, Level, shift, extraSizes[idx], okRet, err);
                if (okRet && cRet == cBaseCount)
                    CompareMonitorArrays(Level, pBaseBuf, pTest, sz, cBaseCount, Tag, shift, extraSizes[idx]);
            }
            else
            {
                ok(!okRet && err == ERROR_INVALID_DATA,
                   "%s L%lu(shift=%lu +%lu) ret=%d err=%lu expected %u\n",
                   Tag, Level, shift, extraSizes[idx], okRet, err, ERROR_INVALID_DATA);
            }
            HeapFree(GetProcessHeap(), 0, pRaw);
        }
    }

    HeapFree(GetProcessHeap(), 0, pBaseRaw);
    return cBaseCount;
}

START_TEST(EnumMonitors)
{
    static const struct {
        DWORD Level;
        BOOL PassNeeded;
        BOOL PassReturned;
        const char *Name;
    } nullOutCases[] = {
        { 0, FALSE, FALSE, "Level 0 NULL/NULL" },
        { 1, FALSE, TRUE,  "L1 NULL pcbNeeded" },
        { 2, TRUE,  FALSE, "L2 NULL pcReturned" },
    };
    static const DWORD invalidLevels[] = { 0, 3, MAXDWORD };
    DWORD cbNeeded, cbL1Ref = 0, cReturned, cInitial, err, i;
    WCHAR wszServer[2 + MAX_COMPUTERNAME_LENGTH + 1];
    DWORD cchServer = MAX_COMPUTERNAME_LENGTH + 1;
    PCWSTR aServers[2] = { L"", NULL };
    BOOL okRet;

    for (i = 0; i < _countof(nullOutCases); i++)
    {
        cbNeeded = cReturned = 0xDEADBEEF;
        SetLastError(0xDEADBEEF);
        okRet = EnumMonitorsW(NULL, nullOutCases[i].Level, NULL, 0,
                              nullOutCases[i].PassNeeded ? &cbNeeded : NULL,
                              nullOutCases[i].PassReturned ? &cReturned : NULL);
        ok(!okRet && GetLastError() == ERROR_INVALID_PARAMETER,
           "%s ret=%d err=%lu\n", nullOutCases[i].Name, okRet, GetLastError());
    }

    for (i = 0; i < _countof(invalidLevels); i++)
    {
        cbNeeded = cReturned = 0xDEADBEEF;
        SetLastError(0xDEADBEEF);
        okRet = EnumMonitorsW(NULL, invalidLevels[i], NULL, 0, &cbNeeded, &cReturned);
        ok(!okRet && GetLastError() == ERROR_INVALID_LEVEL &&
           cbNeeded == 0xDEADBEEF && cReturned == 0xDEADBEEF,
           "Level %lu ret=%d err=%lu cb=%lu retc=%lu\n",
           invalidLevels[i], okRet, GetLastError(), cbNeeded, cReturned);
    }

    cInitial = VerifyLevelMatrix(1, 1, "default");
    VerifyLevelMatrix(2, 1, "default");

    EnumMonitorsW(NULL, 1, NULL, 0, &cbL1Ref, &cReturned);
    wszServer[0] = L'\\';
    wszServer[1] = L'\\';
    if (GetComputerNameW(&wszServer[2], &cchServer))
        aServers[1] = wszServer;
    for (i = 0; i < _countof(aServers); i++)
    {
        if (!aServers[i])
            continue;
        cbNeeded = cReturned = 0;
        SetLastError(0xDEADBEEF);
        okRet = EnumMonitorsW((PWSTR)aServers[i], 1, NULL, 0, &cbNeeded, &cReturned);
        ok(!okRet && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
           cbNeeded == cbL1Ref && cReturned == 0,
           "pName[%lu] ret=%d err=%lu cb=%lu/%lu cRet=%lu\n",
           i, okRet, GetLastError(), cbNeeded, cbL1Ref, cReturned);
    }

    if (cInitial == 1)
    {
        WCHAR wszMonName[] = L"LiberNT_EnumMon_2";
        WCHAR wszDllName[] = L"localmon.dll";
        MONITOR_INFO_2W mi = { wszMonName, NULL, wszDllName };

        SetLastError(0xDEADBEEF);
        okRet = AddMonitorW(NULL, 2, (PBYTE)&mi);
        err = GetLastError();
        if (!okRet && (err == ERROR_ACCESS_DENIED || err == ERROR_PRIVILEGE_NOT_HELD))
        {
            skip("AddMonitorW denied (err=%lu); skipping multi-monitor pass\n", err);
        }
        else
        {
            ok(okRet, "AddMonitorW(%ls) failed err=%lu\n", wszMonName, err);
            if (okRet)
            {
                DWORD cbAfter = 0, cAfter = 0;
                VerifyLevelMatrix(1, cInitial + 1, "multi");
                VerifyLevelMatrix(2, cInitial + 1, "multi");
                okRet = DeleteMonitorW(NULL, NULL, wszMonName);
                ok(okRet, "DeleteMonitorW(%ls) failed err=%lu\n", wszMonName, GetLastError());
                okRet = EnumMonitorsW(NULL, 1, NULL, 0, &cbAfter, &cAfter);
                ok(!okRet && GetLastError() == ERROR_INSUFFICIENT_BUFFER && cbAfter == cbL1Ref,
                   "cleanup L1 cbAfter=%lu expected %lu err=%lu\n",
                   cbAfter, cbL1Ref, GetLastError());
            }
        }
    }
}
