/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Addresses as strings and back: what is accepted, and the lengths that are asked for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

static VOID
Strings(VOID)
{
    struct sockaddr_in Name = { 0 };
    WCHAR Text[64];
    DWORD Length = 0;
    int Error;

    Name.sin_family = AF_INET;
    Name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Name.sin_port = htons(80);
    Error = WSAAddressToStringW((struct sockaddr *)&Name, sizeof(Name), NULL, NULL, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "No buffer: error %d\n", Error);
    ok(Length == 13, "No buffer: length %lu\n", Length);
    Length = 12;
    Error = WSAAddressToStringW((struct sockaddr *)&Name, sizeof(Name), NULL, Text, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT && Length == 13, "Short buffer: error %d, length %lu\n", Error, Length);
    Length = ARRAYSIZE(Text);
    Error = WSAAddressToStringW((struct sockaddr *)&Name, sizeof(Name) - 1, NULL, Text, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Short address: error %d\n", Error);
    Length = 13;
    Error = WSAAddressToStringW((struct sockaddr *)&Name, sizeof(Name), NULL, Text, &Length) ? WSAGetLastError() : 0;
    ok(!Error && Length == 13 && !wcscmp(Text, L"127.0.0.1:80"), "error %d, length %lu\n", Error, Length);
}

static VOID
Addresses(VOID)
{
    static const struct { PCWSTR Text; int Error; ULONG Address; USHORT Port; } Tests[] =
    {
        { L"127.0.0.1", 0, 0x7F000001, 0 }, { L"1.2.3.4:65535", 0, 0x01020304, 65535 }, { L"127.1", 0, 0x7F000001, 0 },
        { L"0x7f.0.0.1", 0, 0x7F000001, 0 }, { L"16909060", 0, 0x01020304, 0 }, { L"1.2.3.4:65536", WSAEINVAL },
        { L"1.2.3.256", WSAEINVAL }, { L"1.2.3.4.5", WSAEINVAL }, { L"x", WSAEINVAL },
    };
    struct sockaddr_in Name;
    int Error, Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Length = sizeof(Name);
        ZeroMemory(&Name, sizeof(Name));
        Error = WSAStringToAddressW((PWSTR)Tests[i].Text, AF_INET, NULL, (struct sockaddr *)&Name, &Length) ? WSAGetLastError() : 0;
        ok(Error == Tests[i].Error, "%S: error %d\n", Tests[i].Text, Error);
        if (!Error && !Tests[i].Error)
            ok(ntohl(Name.sin_addr.s_addr) == Tests[i].Address && ntohs(Name.sin_port) == Tests[i].Port && Length == sizeof(Name),
               "%S: %#lx, port %u, length %d\n", Tests[i].Text, ntohl(Name.sin_addr.s_addr), ntohs(Name.sin_port), Length);
    }
    Length = sizeof(Name) - 1;
    Error = WSAStringToAddressW((PWSTR)L"1.2.3.4", AF_INET, NULL, (struct sockaddr *)&Name, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT && Length == sizeof(Name), "Short buffer: error %d, length %d\n", Error, Length);
}

START_TEST(AddressStringErrors)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Strings();
    Addresses();
    WSACleanup();
}
