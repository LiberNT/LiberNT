/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encryption of the password in the domain join requests, [MS-WKST] 2.2.5.18
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define JOIN_PASSWORD_SEED 0x43
#define JOIN_MAX_PASSWORD_LENGTH RTL_NUMBER_OF_FIELD(JOINPR_USER_PASSWORD, Buffer)
#define JOIN_MAX_PASSWORD_CHARS (JOIN_MAX_PASSWORD_LENGTH - 2)

typedef struct _JOIN_MD5_CONTEXT
{
    ULONG Count[2];
    ULONG State[4];
    UCHAR Input[64];
    UCHAR Digest[16];
} JOIN_MD5_CONTEXT;

typedef struct _JOIN_CRYPT_BUFFER
{
    ULONG Length;
    ULONG MaximumLength;
    PUCHAR Buffer;
} JOIN_CRYPT_BUFFER;

typedef union _JOIN_PASSWORD_BUFFER
{
    JOINPR_USER_PASSWORD Plain;
    JOINPR_ENCRYPTED_USER_PASSWORD Encrypted;
} JOIN_PASSWORD_BUFFER, *PJOIN_PASSWORD_BUFFER;

C_ASSERT(sizeof(JOINPR_USER_PASSWORD) == sizeof(JOINPR_ENCRYPTED_USER_PASSWORD));

VOID WINAPI MD5Init(JOIN_MD5_CONTEXT *Context);
VOID WINAPI MD5Update(JOIN_MD5_CONTEXT *Context, const UCHAR *Data, ULONG Size);
VOID WINAPI MD5Final(JOIN_MD5_CONTEXT *Context);
NTSTATUS WINAPI SystemFunction028(PVOID ContextHandle, PUCHAR SessionKey);
NTSTATUS WINAPI SystemFunction032(JOIN_CRYPT_BUFFER *Data, const JOIN_CRYPT_BUFFER *Key);

static inline
NTSTATUS
CryptJoinPassword(
    _In_ handle_t Binding,
    _Inout_ PJOIN_PASSWORD_BUFFER Password)
{
    JOIN_CRYPT_BUFFER Data, Key;
    JOIN_MD5_CONTEXT Context;
    UCHAR SessionKey[16];
    NTSTATUS Status;

    Status = SystemFunction028(Binding, SessionKey);
    if (NT_SUCCESS(Status))
    {
        MD5Init(&Context);
        MD5Update(&Context, SessionKey, sizeof(SessionKey));
        MD5Update(&Context, Password->Plain.Obfuscator, sizeof(Password->Plain.Obfuscator));
        MD5Final(&Context);

        Key.Length = Key.MaximumLength = sizeof(Context.Digest);
        Key.Buffer = Context.Digest;
        Data.Length = Data.MaximumLength = sizeof(Password->Plain) - FIELD_OFFSET(JOINPR_USER_PASSWORD, Buffer);
        Data.Buffer = (PUCHAR)Password->Plain.Buffer;
        Status = SystemFunction032(&Data, &Key);
        SecureZeroMemory(&Context, sizeof(Context));
    }
    SecureZeroMemory(SessionKey, sizeof(SessionKey));
    return Status;
}
