/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encrypt the password of a domain join request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "netapi32.h"
#include <wkssvc_c.h>
#include <ntsecapi.h>
#include <libernt/joinpassword.h>
#include "joinpassword.h"

NET_API_STATUS
EncryptJoinPassword(
    _In_ handle_t Binding,
    _In_ PCWSTR Password,
    _Out_ PJOINPR_ENCRYPTED_USER_PASSWORD Encrypted)
{
    SIZE_T Length = wcslen(Password);
    JOIN_PASSWORD_BUFFER Buffer;
    ULONG Index, Size;
    NTSTATUS Status;
    PUCHAR Encoded;
    UCHAR Seed;

    if (Length > JOIN_MAX_PASSWORD_CHARS)
        return ERROR_PASSWORD_RESTRICTION;

    if (!RtlGenRandom(&Buffer, sizeof(Buffer)))
        return ERROR_GEN_FAILURE;

    Seed = *(PUCHAR)Buffer.Plain.Buffer | 1;
    Size = (ULONG)(Length + 2) * sizeof(WCHAR);
    Encoded = (PUCHAR)Buffer.Plain.Buffer + sizeof(Buffer.Plain.Buffer) - Size;
    ZeroMemory(Encoded, Size);
    CopyMemory(Encoded + sizeof(WCHAR), Password, Length * sizeof(WCHAR));
    if (Length)
        Encoded[2] ^= Seed | JOIN_PASSWORD_SEED;
    for (Index = 3; Index < Size - 2; Index++)
        Encoded[Index] ^= Encoded[Index - 1] ^ Seed;
    Encoded[0] = Seed;
    Buffer.Plain.Length = Size;

    Status = CryptJoinPassword(Binding, &Buffer);
    if (NT_SUCCESS(Status))
        *Encrypted = Buffer.Encrypted;
    SecureZeroMemory(&Buffer, sizeof(Buffer));
    return RtlNtStatusToDosError(Status);
}
