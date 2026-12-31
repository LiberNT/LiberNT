/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decrypt the password of a domain join request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "joindomain.h"

NET_API_STATUS
DecryptJoinPassword(
    _In_ handle_t Binding,
    _In_ const JOINPR_ENCRYPTED_USER_PASSWORD *Encrypted,
    _Out_writes_z_(JOIN_MAX_PASSWORD_LENGTH) PWSTR Password)
{
    NET_API_STATUS Error = ERROR_INVALID_PASSWORD;
    JOIN_PASSWORD_BUFFER Buffer;
    ULONG Index, Size;
    NTSTATUS Status;
    PUCHAR Encoded;
    UCHAR Seed;

    Password[0] = UNICODE_NULL;
    Buffer.Encrypted = *Encrypted;
    Status = CryptJoinPassword(Binding, &Buffer);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    Size = Buffer.Plain.Length;
    if (Size >= 2 * sizeof(WCHAR) && Size <= sizeof(Buffer.Plain.Buffer) && Size % sizeof(WCHAR) == 0)
    {
        Encoded = (PUCHAR)Buffer.Plain.Buffer + sizeof(Buffer.Plain.Buffer) - Size;
        Seed = Encoded[0];
        for (Index = Size - 3; Index > 2; Index--)
            Encoded[Index] ^= Encoded[Index - 1] ^ Seed;
        if (Size > 2 * sizeof(WCHAR))
            Encoded[2] ^= Seed | JOIN_PASSWORD_SEED;
        if (Encoded[Size - 1] == 0 && Encoded[Size - 2] == 0)
        {
            CopyMemory(Password, Encoded + sizeof(WCHAR), Size - sizeof(WCHAR));
            Error = NERR_Success;
        }
    }
    SecureZeroMemory(&Buffer, sizeof(Buffer));
    return Error;
}
