/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Deterministic reference PDF generator for RAW passthrough tests
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 *
 * Builds a small but valid PDF 1.4 file with two distinguishable vector
 * pages. Byte-exact determinism matters: the output contract for RAW
 * passthrough is that the bytes come back unchanged, so the reference must
 * not embed timestamps or other run-dependent data.
 */

#include "rawpdf.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct _RAWPDF_WRITER
{
    PBYTE pbBuf;
    DWORD cbUsed;
    DWORD cbAlloc;
    DWORD adwOffsets[16];
    DWORD cObjects;
} RAWPDF_WRITER;

static BOOL
RawPdf_Write(RAWPDF_WRITER* pw, const void* pv, DWORD cb)
{
    if (pw->cbUsed + cb > pw->cbAlloc)
        return FALSE;
    memcpy(pw->pbBuf + pw->cbUsed, pv, cb);
    pw->cbUsed += cb;
    return TRUE;
}

static BOOL
RawPdf_WriteStr(RAWPDF_WRITER* pw, const char* psz)
{
    return RawPdf_Write(pw, psz, (DWORD)strlen(psz));
}

static BOOL
RawPdf_WriteFmt(RAWPDF_WRITER* pw, const char* pszFmt, ...)
{
    char szBuf[256];
    va_list args;

    va_start(args, pszFmt);
    vsnprintf(szBuf, sizeof(szBuf), pszFmt, args);
    va_end(args);
    szBuf[sizeof(szBuf) - 1] = 0;
    return RawPdf_WriteStr(pw, szBuf);
}

static BOOL
RawPdf_BeginObject(RAWPDF_WRITER* pw, DWORD iObject)
{
    pw->adwOffsets[iObject] = pw->cbUsed;
    if (iObject >= pw->cObjects)
        pw->cObjects = iObject + 1;
    return RawPdf_WriteFmt(pw, "%lu 0 obj\n", iObject);
}

DWORD
RawPdf_Build(PBYTE* ppBuf)
{
    static const char szContent1[] =
        "1 0 0 rg 100 100 350 250 re f\n"
        "0 0 0 RG 2 w 50 50 500 700 re S\n"
        "BT /F1 24 Tf 100 600 Td (RAWFIXTURE-PAGE1-STATIC) Tj ET\n";
    static const char szContent2[] =
        "0 0 1 rg 150 400 250 200 re f\n"
        "0 0 0 RG 2 w 50 700 m 550 50 l S\n"
        "BT /F1 24 Tf 100 620 Td (RAWFIXTURE-PAGE2-STATIC) Tj ET\n";
    RAWPDF_WRITER w;
    DWORD cbXref;
    DWORD i;
    BOOL bOk = TRUE;

    w.cbAlloc = 8192;
    w.pbBuf = HeapAlloc(GetProcessHeap(), 0, w.cbAlloc);
    w.cbUsed = 0;
    w.cObjects = 0;
    if (!w.pbBuf)
        return 0;

    /* Object layout: 1 catalog, 2 pages, 3 page1, 4 content1, 5 page2,
     * 6 content2, 7 font */
    bOk &= RawPdf_WriteStr(&w, "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");

    bOk &= RawPdf_BeginObject(&w, 1);
    bOk &= RawPdf_WriteStr(&w, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 2);
    bOk &= RawPdf_WriteStr(&w, "<< /Type /Pages /Kids [ 3 0 R 5 0 R ] /Count 2 >>\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 3);
    bOk &= RawPdf_WriteStr(&w, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
                              "/Resources << /Font << /F1 7 0 R >> >> /Contents 4 0 R >>\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 4);
    bOk &= RawPdf_WriteFmt(&w, "<< /Length %lu >>\nstream\n", (unsigned long)strlen(szContent1));
    bOk &= RawPdf_WriteStr(&w, szContent1);
    bOk &= RawPdf_WriteStr(&w, "endstream\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 5);
    bOk &= RawPdf_WriteStr(&w, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
                              "/Resources << /Font << /F1 7 0 R >> >> /Contents 6 0 R >>\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 6);
    bOk &= RawPdf_WriteFmt(&w, "<< /Length %lu >>\nstream\n", (unsigned long)strlen(szContent2));
    bOk &= RawPdf_WriteStr(&w, szContent2);
    bOk &= RawPdf_WriteStr(&w, "endstream\nendobj\n");

    bOk &= RawPdf_BeginObject(&w, 7);
    bOk &= RawPdf_WriteStr(&w, "<< /Type /Font /Subtype /Type1 /BaseFont /Courier >>\nendobj\n");

    cbXref = w.cbUsed;
    bOk &= RawPdf_WriteFmt(&w, "xref\n0 %lu\n0000000000 65535 f \n", w.cObjects);
    for (i = 1; i < w.cObjects; i++)
        bOk &= RawPdf_WriteFmt(&w, "%010lu 00000 n \n", w.adwOffsets[i]);
    bOk &= RawPdf_WriteFmt(&w, "trailer\n<< /Size %lu /Root 1 0 R >>\nstartxref\n%lu\n%%%%EOF\n",
                           w.cObjects, cbXref);

    if (!bOk)
    {
        HeapFree(GetProcessHeap(), 0, w.pbBuf);
        return 0;
    }

    *ppBuf = w.pbBuf;
    return w.cbUsed;
}
