/*
 * PROJECT:     LiberNT PSDK Headers
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Directory service name parsing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(_DSPARSE_)
#define DSPARSE DECLSPEC_IMPORT
#else
#define DSPARSE
#endif

DSPARSE DWORD WINAPI DsCrackSpnA(LPCSTR pszSpn, LPDWORD pcServiceClass, LPSTR ServiceClass, LPDWORD pcServiceName,
                                 LPSTR ServiceName, LPDWORD pcInstanceName, LPSTR InstanceName, USHORT *pInstancePort);
DSPARSE DWORD WINAPI DsCrackSpnW(LPCWSTR pszSpn, DWORD *pcServiceClass, LPWSTR ServiceClass, DWORD *pcServiceName,
                                 LPWSTR ServiceName, DWORD *pcInstanceName, LPWSTR InstanceName, USHORT *pInstancePort);
DSPARSE DWORD WINAPI DsCrackSpn2A(LPCSTR pszSpn, DWORD cSpn, LPDWORD pcServiceClass, LPSTR ServiceClass,
                                  LPDWORD pcServiceName, LPSTR ServiceName, LPDWORD pcInstanceName, LPSTR InstanceName,
                                  USHORT *pInstancePort);
DSPARSE DWORD WINAPI DsCrackSpn2W(LPCWSTR pszSpn, DWORD cSpn, DWORD *pcServiceClass, LPWSTR ServiceClass,
                                  DWORD *pcServiceName, LPWSTR ServiceName, DWORD *pcInstanceName, LPWSTR InstanceName,
                                  USHORT *pInstancePort);

#ifdef UNICODE
#define DsCrackSpn DsCrackSpnW
#define DsCrackSpn2 DsCrackSpn2W
#else
#define DsCrackSpn DsCrackSpnA
#define DsCrackSpn2 DsCrackSpn2A
#endif

/* TODO: DsCrackSpn3W, DsCrackSpn4W, DsQuoteRdnValue, DsUnquoteRdnValue, DsGetRdnW, DsCrackUnquotedMangledRdn and
   DsIsMangledRdnValue are not declared */

#ifdef __cplusplus
}
#endif
