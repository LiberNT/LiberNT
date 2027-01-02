/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the number of instances that GetNamedPipeInfo reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(PipeInstances)
{
    static const DWORD Counts[] = { 1, 2, 254, PIPE_UNLIMITED_INSTANCES };
    WCHAR Name[64];
    ULONG i;

    for (i = 0; i < _countof(Counts); i++)
    {
        DWORD Maximum = 0, Current = 0;
        HANDLE Server, Client;

        _snwprintf(Name, _countof(Name), L"\\\\.\\pipe\\LntPipeInstances-%lu-%lu", GetCurrentProcessId(), Counts[i]);
        Server = CreateNamedPipeW(Name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, Counts[i], 512, 512, 0, NULL);
        ok(Server != INVALID_HANDLE_VALUE, "%lu: CreateNamedPipeW error %lu\n", Counts[i], GetLastError());
        if (Server == INVALID_HANDLE_VALUE)
            continue;
        ok(GetNamedPipeInfo(Server, NULL, NULL, NULL, &Maximum), "%lu: error %lu\n", Counts[i], GetLastError());
        ok(Maximum == Counts[i], "%lu: the server end has %lu instances\n", Counts[i], Maximum);
        ok(GetNamedPipeHandleStateW(Server, NULL, &Current, NULL, NULL, NULL, 0), "%lu: error %lu\n", Counts[i], GetLastError());
        ok(Current == 1, "%lu: %lu instances exist\n", Counts[i], Current);

        Client = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        ok(Client != INVALID_HANDLE_VALUE, "%lu: CreateFileW error %lu\n", Counts[i], GetLastError());
        if (Client == INVALID_HANDLE_VALUE)
        {
            CloseHandle(Server);
            continue;
        }
        Maximum = 0;
        ok(GetNamedPipeInfo(Client, NULL, NULL, NULL, &Maximum), "%lu: error %lu\n", Counts[i], GetLastError());
        ok(Maximum == Counts[i], "%lu: the client end has %lu instances\n", Counts[i], Maximum);
        CloseHandle(Client);
        CloseHandle(Server);
    }
}
