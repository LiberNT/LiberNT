/*
 * PROJECT:     LiberNT system libraries
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     File encryption entry points of advapi32
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>

#include <winefs.h>

static
BOOL
WideName(
    _In_ LPCSTR Name,
    _Out_ PUNICODE_STRING Wide)
{
    if (!RtlCreateUnicodeStringFromAsciiz(Wide, Name))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    return TRUE;
}

DWORD
WINAPI
AddUsersToEncryptedFile(
    _In_ LPCWSTR FileName,
    _In_ PENCRYPTION_CERTIFICATE_LIST Certificates)
{
    UNREFERENCED_PARAMETER(FileName);
    UNREFERENCED_PARAMETER(Certificates);
    /* TODO: an encrypting file system to hold the users of a file */
    return ERROR_CALL_NOT_IMPLEMENTED;
}

BOOL
WINAPI
DecryptFileW(
    _In_ LPCWSTR FileName,
    _Reserved_ DWORD Reserved)
{
    DWORD Attributes;

    UNREFERENCED_PARAMETER(Reserved);

    Attributes = GetFileAttributesW(FileName);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    if (!(Attributes & FILE_ATTRIBUTE_ENCRYPTED))
        return TRUE;
    if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY) && (Attributes & FILE_ATTRIBUTE_READONLY))
    {
        SetLastError(ERROR_FILE_READ_ONLY);
        return FALSE;
    }
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
WINAPI
DecryptFileA(
    _In_ LPCSTR FileName,
    _Reserved_ DWORD Reserved)
{
    UNICODE_STRING Wide;
    BOOL Ret;

    if (!WideName(FileName, &Wide))
        return FALSE;
    Ret = DecryptFileW(Wide.Buffer, Reserved);
    RtlFreeUnicodeString(&Wide);
    return Ret;
}

BOOL
WINAPI
EncryptFileW(
    _In_ LPCWSTR FileName)
{
    DWORD Attributes;

    Attributes = GetFileAttributesW(FileName);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    if (Attributes & FILE_ATTRIBUTE_ENCRYPTED)
        return TRUE;
    /* TODO: an encrypting file system; until then no file becomes encrypted */
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
WINAPI
EncryptFileA(
    _In_ LPCSTR FileName)
{
    UNICODE_STRING Wide;
    BOOL Ret;

    if (!WideName(FileName, &Wide))
        return FALSE;
    Ret = EncryptFileW(Wide.Buffer);
    RtlFreeUnicodeString(&Wide);
    return Ret;
}

BOOL
WINAPI
EncryptionDisable(
    _In_ LPCWSTR DirPath,
    _In_ BOOL Disable)
{
    UNREFERENCED_PARAMETER(DirPath);
    UNREFERENCED_PARAMETER(Disable);
    /* TODO: the Desktop.ini switch of an encrypting file system */
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

BOOL
WINAPI
FileEncryptionStatusW(
    _In_ LPCWSTR FileName,
    _Out_ LPDWORD Status)
{
    DWORD Attributes;

    if (!Status)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Attributes = GetFileAttributesW(FileName);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    *Status = (Attributes & FILE_ATTRIBUTE_ENCRYPTED) ? FILE_IS_ENCRYPTED : FILE_SYSTEM_NOT_SUPPORT;
    return TRUE;
}

BOOL
WINAPI
FileEncryptionStatusA(
    _In_ LPCSTR FileName,
    _Out_ LPDWORD Status)
{
    UNICODE_STRING Wide;
    BOOL Ret;

    if (!WideName(FileName, &Wide))
        return FALSE;
    Ret = FileEncryptionStatusW(Wide.Buffer, Status);
    RtlFreeUnicodeString(&Wide);
    return Ret;
}

VOID
WINAPI
FreeEncryptionCertificateHashList(
    _In_ PENCRYPTION_CERTIFICATE_HASH_LIST List)
{
    UNREFERENCED_PARAMETER(List);
}

DWORD
WINAPI
QueryRecoveryAgentsOnEncryptedFile(
    _In_ LPCWSTR FileName,
    _Out_ PENCRYPTION_CERTIFICATE_HASH_LIST *Agents)
{
    UNREFERENCED_PARAMETER(FileName);
    if (Agents)
        *Agents = NULL;
    /* TODO: an encrypting file system to hold the recovery agents of a file */
    return ERROR_CALL_NOT_IMPLEMENTED;
}

DWORD
WINAPI
QueryUsersOnEncryptedFile(
    _In_ LPCWSTR FileName,
    _Out_ PENCRYPTION_CERTIFICATE_HASH_LIST *Users)
{
    UNREFERENCED_PARAMETER(FileName);
    if (Users)
        *Users = NULL;
    /* TODO: an encrypting file system to hold the users of a file */
    return ERROR_CALL_NOT_IMPLEMENTED;
}

DWORD
WINAPI
RemoveUsersFromEncryptedFile(
    _In_ LPCWSTR FileName,
    _In_ PENCRYPTION_CERTIFICATE_HASH_LIST Hashes)
{
    UNREFERENCED_PARAMETER(FileName);
    UNREFERENCED_PARAMETER(Hashes);
    /* TODO: an encrypting file system to hold the users of a file */
    return ERROR_CALL_NOT_IMPLEMENTED;
}
