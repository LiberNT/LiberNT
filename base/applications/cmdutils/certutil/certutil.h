/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared declarations of the CertUtil verbs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

extern BOOL g_ForceOverwrite;

BOOL encode_file(LPCWSTR InFile, LPCWSTR OutFile);
BOOL decode_file(LPCWSTR InFile, LPCWSTR OutFile);
VOID certutil_report_failure(LPCWSTR Verb, LPCWSTR Step, DWORD Error);
