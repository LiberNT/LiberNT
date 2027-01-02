/*
 * PROJECT:     LiberNT Winsock helper for TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Questions about the IPv4 interfaces of this machine
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* Both answer with a Winsock error */

INT
ListInterfaces(
    _Out_writes_bytes_to_opt_(Room, *Written) PVOID Output,
    _In_ DWORD Room,
    _Out_ PDWORD Written);

INT
SelectInterface(
    _In_ ULONG Choice,
    _Out_ PULONG Index);
