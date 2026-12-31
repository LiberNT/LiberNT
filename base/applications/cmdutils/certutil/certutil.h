/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared declarations of the CertUtil verbs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

extern BOOL g_ForceOverwrite;
extern BOOL g_Split;

BOOL encode_file(LPCWSTR InFile, LPCWSTR OutFile);
BOOL decode_file(LPCWSTR InFile, LPCWSTR OutFile);
BOOL read_file(LPCWSTR Path, BYTE **Data, DWORD *Length);
BOOL write_file(LPCWSTR Path, const void *Data, DWORD Length, DWORD Disposition);
DWORD fetch_url(LPCWSTR Url, BYTE **Data, DWORD *Length);
BOOL url_cache(LPCWSTR Url, LPCWSTR Second);
VOID certutil_report_failure(LPCWSTR Verb, LPCWSTR Step, DWORD Error);
