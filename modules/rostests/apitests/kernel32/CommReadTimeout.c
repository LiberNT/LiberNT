/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A serial read with ReadIntervalTimeout and ReadTotalTimeoutMultiplier at MAXDWORD ends after ReadTotalTimeoutConstant
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define READ_TIMEOUT_MS 100
#define READ_BOUND_MS 1000

static BOOL
FirstSerialPort(WCHAR *Name, DWORD Capacity)
{
    WCHAR Value[64];
    DWORD Index, ValueLength, DataLength, Type;
    HKEY Key;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        WCHAR Port[16];

        ValueLength = ARRAYSIZE(Value);
        DataLength = sizeof(Port) - sizeof(WCHAR);
        ZeroMemory(Port, sizeof(Port));
        if (RegEnumValueW(Key, Index, Value, &ValueLength, NULL, &Type, (BYTE *)Port, &DataLength) != ERROR_SUCCESS)
            break;
        if (Type != REG_SZ || Port[0] == 0)
            continue;
        Found = SUCCEEDED(StringCchPrintfW(Name, Capacity, L"\\\\.\\%s", Port));
    }
    RegCloseKey(Key);
    return Found;
}

START_TEST(CommReadTimeout)
{
    COMMTIMEOUTS Timeouts = {0};
    OVERLAPPED Overlapped = {0};
    WCHAR Name[32];
    BYTE Buffer[16];
    DWORD Read = 0, Start, Elapsed, Wait;
    HANDLE Port;
    BOOL Result;

    if (!FirstSerialPort(Name, ARRAYSIZE(Name)))
    {
        skip("No serial port\n");
        return;
    }
    Port = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (Port == INVALID_HANDLE_VALUE)
    {
        skip("%ls cannot be opened: %lu\n", Name, GetLastError());
        return;
    }
    ok(PurgeComm(Port, PURGE_RXCLEAR | PURGE_RXABORT), "PurgeComm failed: %lu\n", GetLastError());
    Timeouts.ReadIntervalTimeout = MAXDWORD;
    Timeouts.ReadTotalTimeoutMultiplier = MAXDWORD;
    Timeouts.ReadTotalTimeoutConstant = READ_TIMEOUT_MS;
    ok(SetCommTimeouts(Port, &Timeouts), "SetCommTimeouts failed: %lu\n", GetLastError());

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Start = GetTickCount();
    Result = ReadFile(Port, Buffer, sizeof(Buffer), &Read, &Overlapped);
    if (!Result && GetLastError() == ERROR_IO_PENDING)
    {
        Wait = WaitForSingleObject(Overlapped.hEvent, READ_BOUND_MS);
        ok(Wait == WAIT_OBJECT_0, "%ls: a read with no input did not end after %u ms\n", Name, READ_TIMEOUT_MS);
        if (Wait != WAIT_OBJECT_0)
            CancelIo(Port);
        Result = GetOverlappedResult(Port, &Overlapped, &Read, TRUE);
    }
    Elapsed = GetTickCount() - Start;
    ok(Result, "%ls: the read failed: %lu\n", Name, GetLastError());
    if (Read == 0)
        ok(Elapsed + 20 >= READ_TIMEOUT_MS, "%ls: the read ended after %lu ms, before its %u ms timeout\n",
           Name, Elapsed, READ_TIMEOUT_MS);

    CloseHandle(Overlapped.hEvent);
    CloseHandle(Port);
}
