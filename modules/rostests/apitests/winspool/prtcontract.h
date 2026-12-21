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

BOOL PrtContract_WatchJob(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs,
                          DWORD* pdwLastStatus, long* plElapsedMs,
                          char* pszChain, size_t cbChain);

long long PrtContract_FileSize(PCWSTR pwszPath);

PBYTE PrtContract_ReadFile(PCWSTR pwszPath, DWORD* pcb);

BOOL PrtContract_PdfVerifyStructure(const BYTE* pbPdf, DWORD cbPdf,
                                    int* pnPages,
                                    long* plMediaBoxWidthMilliPt,
                                    long* plMediaBoxHeightMilliPt);
