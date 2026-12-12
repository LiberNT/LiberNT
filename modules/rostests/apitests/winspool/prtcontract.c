/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared printing output-contract helpers implementation
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#include "prtcontract.h"
#include <stdio.h>
#include <string.h>

BOOL
PrtContract_WatchJob(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs,
                     DWORD* pdwLastStatus, long* plElapsedMs,
                     char* pszChain, size_t cbChain)
{
    DWORD dwStart = GetTickCount();
    DWORD dwLastReported = 0xFFFFFFFF;
    BOOL bThere;
    char* pszEnd = pszChain;
    size_t cbLeft = cbChain;

    if (pszChain)
        pszChain[0] = 0;
    *pdwLastStatus = 0;

    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;
        DWORD dwStatus = 0;

        bThere = GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded) != 0;
        if (bThere)
        {
            PJOB_INFO_1W pji = (PJOB_INFO_1W)abJob;
            dwStatus = pji->Status;
        }

        if (bThere && dwStatus != dwLastReported)
        {
            if (pszChain)
            {
                int n = snprintf(pszEnd, cbLeft, "%s%lx", dwLastReported == 0xFFFFFFFF ? "" : ".", (unsigned long)dwStatus);
                if (n > 0 && (size_t)n < cbLeft)
                {
                    pszEnd += n;
                    cbLeft -= n;
                }
            }
            dwLastReported = dwStatus;
        }

        *pdwLastStatus = dwLastReported == 0xFFFFFFFF ? 0 : dwLastReported;

        if (!bThere)
        {
            *plElapsedMs = (long)(GetTickCount() - dwStart);
            return TRUE;
        }

        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
        {
            *plElapsedMs = (long)(GetTickCount() - dwStart);
            return FALSE;
        }

        Sleep(100);
    }
}

long long
PrtContract_FileSize(PCWSTR pwszPath)
{
    WIN32_FILE_ATTRIBUTE_DATA data;

    if (!GetFileAttributesExW(pwszPath, GetFileExInfoStandard, &data))
        return -1;
    return ((long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}

PBYTE
PrtContract_ReadFile(PCWSTR pwszPath, DWORD* pcb)
{
    HANDLE hFile;
    LARGE_INTEGER liSize;
    PBYTE pb;
    DWORD cbRead = 0;

    *pcb = 0;
    hFile = CreateFileW(pwszPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return NULL;

    if (!GetFileSizeEx(hFile, &liSize) || liSize.QuadPart > 64 * 1024 * 1024)
    {
        CloseHandle(hFile);
        return NULL;
    }

    pb = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)liSize.QuadPart + 1);
    if (!pb)
    {
        CloseHandle(hFile);
        return NULL;
    }

    if (!ReadFile(hFile, pb, (DWORD)liSize.QuadPart, &cbRead, NULL) || cbRead != (DWORD)liSize.QuadPart)
    {
        HeapFree(GetProcessHeap(), 0, pb);
        CloseHandle(hFile);
        return NULL;
    }

    CloseHandle(hFile);
    pb[cbRead] = 0;
    *pcb = cbRead;
    return pb;
}

/* The structural verifier is deliberately simple and independent: it does not
 * use any PDF library. It tokenizes raw bytes for object markers, so it is a
 * smoke check at guest level; host-side rasterization performs the geometric
 * verification. */
static const BYTE*
PrtContract_MemMem(const BYTE* pbHay, DWORD cbHay, const char* pszNeedle, DWORD cbNeedle)
{
    DWORD i;

    if (cbNeedle > cbHay)
        return NULL;
    for (i = 0; i + cbNeedle <= cbHay; i++)
    {
        if (!memcmp(pbHay + i, pszNeedle, cbNeedle))
            return pbHay + i;
    }
    return NULL;
}

static DWORD
PrtContract_CountOccurrences(const BYTE* pbHay, DWORD cbHay, const char* pszNeedle)
{
    DWORD cbNeedle = (DWORD)strlen(pszNeedle);
    DWORD cFound = 0;
    const BYTE* pbPos = pbHay;
    DWORD cbLeft = cbHay;

    while (cbLeft >= cbNeedle)
    {
        const BYTE* pbHit = PrtContract_MemMem(pbPos, cbLeft, pszNeedle, cbNeedle);
        if (!pbHit)
            break;
        cFound++;
        cbLeft -= (DWORD)(pbHit - pbPos) + 1;
        pbPos = pbHit + 1;
    }
    return cFound;
}

BOOL
PrtContract_PdfVerifyStructure(const BYTE* pbPdf, DWORD cbPdf,
                               int* pnPages,
                               long* plMediaBoxWidthMilliPt,
                               long* plMediaBoxHeightMilliPt)
{
    DWORD cTypePage;
    DWORD cTypePages;
    const BYTE* pbMediaBox;
    double adBox[4] = { 0, 0, 0, 0 };
    int nBox = 0;

    *pnPages = 0;
    *plMediaBoxWidthMilliPt = 0;
    *plMediaBoxHeightMilliPt = 0;

    if (!pbPdf || cbPdf < 16 || memcmp(pbPdf, "%PDF-", 5))
        return FALSE;

    /* Count "/Type /Page" occurrences not followed by an 's' — object-type
     * markers, not page references. Tolerant of whitespace variants. */
    {
        DWORD i;
        DWORD cMarker = 0;

        for (i = 0; i + 11 < cbPdf; i++)
        {
            if (!memcmp(pbPdf + i, "/Type", 5))
            {
                DWORD j = i + 5;

                while (j < cbPdf && (pbPdf[j] == ' ' || pbPdf[j] == '\t' || pbPdf[j] == '\r' || pbPdf[j] == '\n'))
                    j++;
                if (j + 5 <= cbPdf && !memcmp(pbPdf + j, "/Page", 5))
                {
                    /* "/Pages" is the page tree, not a page */
                    if (j + 6 <= cbPdf && pbPdf[j + 5] != 's')
                        cMarker++;
                }
            }
        }
        cTypePage = cMarker;
    }

    cTypePages = PrtContract_CountOccurrences(pbPdf, cbPdf, "/Type /Pages") +
                 PrtContract_CountOccurrences(pbPdf, cbPdf, "/Type/Pages");

    *pnPages = (int)cTypePage;

    /* Lexical validation with stream skipping: outside stream data, the
     * keywords obj/endobj/endstream/stream must be followed by whitespace, a
     * delimiter or EOF — never immediately by a letter or digit. A writer
     * that drops the terminator of its output lines fuses keywords with the
     * following object numbers ("endobj1 0 obj"), which no PDF reader can
     * parse; binary stream content is excluded so random image bytes cannot
     * produce false positives. */
    {
        static const char* const apszKeywords[] = { " obj", "endobj", "endstream" };
        DWORD i;
        DWORD j;
        BOOL bInStream = FALSE;

        for (i = 0; i + 8 < cbPdf; i++)
        {
            /* Track stream boundaries first: everything between the newline
             * after a stream keyword and the endstream keyword is binary data. */
            if (!bInStream && i + 7 <= cbPdf && !memcmp(pbPdf + i, "stream\n", 7) &&
                !(i >= 3 && !memcmp(pbPdf + i - 3, "end", 3)))
            {
                bInStream = TRUE;
                i += 6;
                continue;
            }
            if (bInStream)
            {
                if (i + 9 <= cbPdf && !memcmp(pbPdf + i, "endstream", 9))
                    bInStream = FALSE;
                continue;
            }

            for (j = 0; j < sizeof(apszKeywords) / sizeof(apszKeywords[0]); j++)
            {
                size_t cbKeyword = strlen(apszKeywords[j]);
                BYTE bNext;

                if (i + cbKeyword >= cbPdf || memcmp(pbPdf + i, apszKeywords[j], cbKeyword))
                    continue;

                bNext = pbPdf[i + cbKeyword];
                if ((bNext >= '0' && bNext <= '9') || (bNext >= 'a' && bNext <= 'z') || (bNext >= 'A' && bNext <= 'Z'))
                    return FALSE;
            }
        }

        /* The document must end at the EOF marker with nothing but whitespace
         * behind it. */
        {
            const BYTE* pbTail = pbPdf + cbPdf - (cbPdf < 1024 ? cbPdf : 1024);
            DWORD cbTail = cbPdf < 1024 ? cbPdf : 1024;
            const BYTE* pbEof = NULL;
            DWORD k;

            for (k = cbTail - 5; k > 0; k--)
            {
                if (!memcmp(pbTail + k, "%%EOF", 5))
                {
                    pbEof = pbTail + k + 5;
                    break;
                }
            }
            if (!pbEof)
                return FALSE;
            while (pbEof < pbPdf + cbPdf)
            {
                if (*pbEof != ' ' && *pbEof != '\r' && *pbEof != '\n' && *pbEof != '\t')
                    return FALSE;
                pbEof++;
            }
        }
    }

    /* First MediaBox */
    pbMediaBox = PrtContract_MemMem(pbPdf, cbPdf, "/MediaBox", 9);
    if (pbMediaBox)
    {
        const BYTE* pbEnd = pbPdf + (cbPdf < (DWORD)(pbMediaBox - pbPdf) + 200 ? cbPdf : (DWORD)(pbMediaBox - pbPdf) + 200);
        const BYTE* p = pbMediaBox + 9;

        while (p < pbEnd && nBox < 4)
        {
            if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.')
            {
                char szNum[32];
                int nLen = 0;
                double dSign = 1.0;
                double dVal = 0.0;
                double dFrac = 0.1;
                BOOL bFrac = FALSE;

                if (*p == '-')
                {
                    dSign = -1.0;
                    p++;
                }
                else if (*p == '+')
                    p++;

                while (p < pbEnd && ((*p >= '0' && *p <= '9') || *p == '.') && nLen < 24)
                {
                    if (*p == '.')
                        bFrac = TRUE;
                    else if (!bFrac)
                        dVal = dVal * 10.0 + (*p - '0');
                    else
                    {
                        dVal += (*p - '0') * dFrac;
                        dFrac /= 10.0;
                    }
                    szNum[nLen++] = (char)*p;
                    p++;
                }
                adBox[nBox++] = dSign * dVal;
            }
            else
                p++;
        }
    }

    if (nBox == 4)
    {
        *plMediaBoxWidthMilliPt = (long)((adBox[2] - adBox[0]) * 1000.0 + 0.5);
        *plMediaBoxHeightMilliPt = (long)((adBox[3] - adBox[1]) * 1000.0 + 0.5);
    }

    /* A structurally parseable PDF has at least one page object and a trailer */
    if (!cTypePage || !PrtContract_MemMem(pbPdf, cbPdf, "trailer", 7))
        return FALSE;
    (void)cTypePages;
    return TRUE;
}
