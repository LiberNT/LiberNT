/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encrypt the password of a domain join request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NET_API_STATUS
EncryptJoinPassword(
    _In_ handle_t Binding,
    _In_ PCWSTR Password,
    _Out_ PJOINPR_ENCRYPTED_USER_PASSWORD Encrypted);
