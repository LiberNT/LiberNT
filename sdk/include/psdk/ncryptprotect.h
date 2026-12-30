/*
 * PROJECT:     LiberNT PSDK Headers
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CNG DPAPI protection descriptors and secrets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ncrypt.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NCRYPT_DESCR_DELIMITER_OR  L"OR"
#define NCRYPT_DESCR_DELIMITER_AND L"AND"
#define NCRYPT_DESCR_EQUAL         L"="

#define MS_KEY_PROTECTION_PROVIDER L"Microsoft Key Protection Provider"

#define NCRYPT_KEY_PROTECTION_ALGORITHM_SID               L"SID"
#define NCRYPT_KEY_PROTECTION_ALGORITHM_LOCAL             L"LOCAL"
#define NCRYPT_KEY_PROTECTION_LOCAL_LOGON                 L"logon"
#define NCRYPT_KEY_PROTECTION_LOCAL_USER                  L"user"
#define NCRYPT_KEY_PROTECTION_LOCAL_MACHINE               L"machine"
#define NCRYPT_KEY_PROTECTION_ALGORITHM_SDDL              L"SDDL"
#define NCRYPT_KEY_PROTECTION_ALGORITHM_WEBCREDENTIALS    L"WEBCREDENTIALS"
#define NCRYPT_KEY_PROTECTION_ALGORITHM_LOCKEDCREDENTIALS L"LOCKEDCREDENTIALS"
#define NCRYPT_KEY_PROTECTION_ALGORITHM_CERTIFICATE       L"CERTIFICATE"
#define NCRYPT_KEY_PROTECTION_CERT_HASHID                 L"HashId"
#define NCRYPT_KEY_PROTECTION_CERT_CERTBLOB               L"CertBlob"

DECLARE_HANDLE(NCRYPT_DESCRIPTOR_HANDLE);

#define NCRYPT_NAMED_DESCRIPTOR_FLAG                  0x00000001
#define NCRYPT_PROTECTION_INFO_TYPE_DESCRIPTOR_STRING 0x00000001
#define NCRYPT_UNPROTECT_NO_DECRYPT                   0x00000001

SECURITY_STATUS WINAPI NCryptRegisterProtectionDescriptorName(LPCWSTR pwszName, LPCWSTR pwszDescriptorString,
                                                              DWORD dwFlags);
SECURITY_STATUS WINAPI NCryptQueryProtectionDescriptorName(LPCWSTR pwszName, LPWSTR pwszDescriptorString,
                                                           SIZE_T *pcDescriptorString, DWORD dwFlags);
SECURITY_STATUS WINAPI NCryptCreateProtectionDescriptor(LPCWSTR pwszDescriptorString, DWORD dwFlags,
                                                        NCRYPT_DESCRIPTOR_HANDLE *phDescriptor);
SECURITY_STATUS WINAPI NCryptCloseProtectionDescriptor(NCRYPT_DESCRIPTOR_HANDLE hDescriptor);
SECURITY_STATUS WINAPI NCryptGetProtectionDescriptorInfo(NCRYPT_DESCRIPTOR_HANDLE hDescriptor,
                                                         const NCRYPT_ALLOC_PARA *pMemPara, DWORD dwInfoType,
                                                         void **ppvInfo);
SECURITY_STATUS WINAPI NCryptProtectSecret(NCRYPT_DESCRIPTOR_HANDLE hDescriptor, DWORD dwFlags, const BYTE *pbData,
                                           ULONG cbData, const NCRYPT_ALLOC_PARA *pMemPara, HWND hWnd,
                                           BYTE **ppbProtectedBlob, ULONG *pcbProtectedBlob);
SECURITY_STATUS WINAPI NCryptUnprotectSecret(NCRYPT_DESCRIPTOR_HANDLE *phDescriptor, DWORD dwFlags,
                                             const BYTE *pbProtectedBlob, ULONG cbProtectedBlob,
                                             const NCRYPT_ALLOC_PARA *pMemPara, HWND hWnd, BYTE **ppbData,
                                             ULONG *pcbData);

/* TODO: the NCryptStream* protection API is not declared */

#ifdef __cplusplus
}
#endif
