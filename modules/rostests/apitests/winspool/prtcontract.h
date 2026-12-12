/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared printing output-contract helpers for prtprobe and the
 *              winspool apitest: job watching, output file inspection, minimal
 *              independent PDF structure verification.
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */
#pragma once

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

/* Watch a print job until it leaves the queue or the timeout expires.
 * Returns TRUE when the job vanished (the spooler deletes finished jobs in the
 * default configuration). *pdwLastStatus receives the last JOB_STATUS bits seen,
 * *plElapsedMs the watch duration. When pszChain is non-NULL it receives the
 * dot-separated hex sequence of distinct statuses observed. */
BOOL PrtContract_WatchJob(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs,
                          DWORD* pdwLastStatus, long* plElapsedMs,
                          char* pszChain, size_t cbChain);

/* File size or -1 when the file does not exist / cannot be queried. */
long long PrtContract_FileSize(PCWSTR pwszPath);

/* Read an entire file into a heap buffer (HeapFree by the caller). */
PBYTE PrtContract_ReadFile(PCWSTR pwszPath, DWORD* pcb);

/* Minimal independent PDF structural verification, independent of any producer
 * library: scans the document bytes for object markers.
 * Fills *pnPages with the page count deduced from page object type markers
 * (excluding the page-tree node), and the two output box parameters with
 * the first MediaBox dimensions found (in PDF points, scaled x1000).
 * Returns FALSE when the bytes do not look like a parseable PDF at all. */
BOOL PrtContract_PdfVerifyStructure(const BYTE* pbPdf, DWORD cbPdf,
                                    int* pnPages,
                                    long* plMediaBoxWidthMilliPt,
                                    long* plMediaBoxHeightMilliPt);
