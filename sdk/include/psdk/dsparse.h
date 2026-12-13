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

typedef enum _DS_MANGLE_FOR
{
    DS_MANGLE_UNKNOWN = 0,
    DS_MANGLE_OBJECT_RDN_FOR_DELETION,
    DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT,
} DS_MANGLE_FOR;

DSPARSE DWORD WINAPI DsQuoteRdnValueW(DWORD cUnquotedRdnValueLength, LPCWCH psUnquotedRdnValue,
                                      DWORD *pcQuotedRdnValueLength, LPWCH psQuotedRdnValue);
DSPARSE DWORD WINAPI DsQuoteRdnValueA(DWORD cUnquotedRdnValueLength, LPCCH psUnquotedRdnValue,
                                      DWORD *pcQuotedRdnValueLength, LPCH psQuotedRdnValue);
DSPARSE DWORD WINAPI DsUnquoteRdnValueW(DWORD cQuotedRdnValueLength, LPCWCH psQuotedRdnValue,
                                        DWORD *pcUnquotedRdnValueLength, LPWCH psUnquotedRdnValue);
DSPARSE DWORD WINAPI DsUnquoteRdnValueA(DWORD cQuotedRdnValueLength, LPCCH psQuotedRdnValue,
                                        DWORD *pcUnquotedRdnValueLength, LPCH psUnquotedRdnValue);
DSPARSE DWORD WINAPI DsGetRdnW(LPCWCH *ppDN, DWORD *pcDN, LPCWCH *ppKey, DWORD *pcKey, LPCWCH *ppVal, DWORD *pcVal);
DSPARSE BOOL WINAPI DsCrackUnquotedMangledRdnW(LPCWSTR pszRDN, DWORD cchRDN, GUID *pGuid, DS_MANGLE_FOR *peDsMangleFor);
DSPARSE BOOL WINAPI DsCrackUnquotedMangledRdnA(LPCSTR pszRDN, DWORD cchRDN, GUID *pGuid, DS_MANGLE_FOR *peDsMangleFor);
DSPARSE BOOL WINAPI DsIsMangledRdnValueW(LPCWSTR pszRdn, DWORD cRdn, DS_MANGLE_FOR eDsMangleForDesired);
DSPARSE BOOL WINAPI DsIsMangledRdnValueA(LPCSTR pszRdn, DWORD cRdn, DS_MANGLE_FOR eDsMangleForDesired);
DSPARSE BOOL WINAPI DsIsMangledDnA(LPCSTR pszDn, DS_MANGLE_FOR eDsMangleFor);
DSPARSE BOOL WINAPI DsIsMangledDnW(LPCWSTR pszDn, DS_MANGLE_FOR eDsMangleFor);

#ifdef UNICODE
#define DsQuoteRdnValue DsQuoteRdnValueW
#define DsUnquoteRdnValue DsUnquoteRdnValueW
#define DsCrackUnquotedMangledRdn DsCrackUnquotedMangledRdnW
#define DsIsMangledRdnValue DsIsMangledRdnValueW
#define DsIsMangledDn DsIsMangledDnW
#else
#define DsQuoteRdnValue DsQuoteRdnValueA
#define DsUnquoteRdnValue DsUnquoteRdnValueA
#define DsCrackUnquotedMangledRdn DsCrackUnquotedMangledRdnA
#define DsIsMangledRdnValue DsIsMangledRdnValueA
#define DsIsMangledDn DsIsMangledDnA
#endif

/* TODO: DsCrackSpn3W and DsCrackSpn4W are not declared */

#ifdef __cplusplus
}
#endif
