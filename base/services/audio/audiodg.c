/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plays a shared render endpoint, or what a capture endpoint records, for the programs of a session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmreg.h>
#include <objbase.h>
#include <ks.h>
#include <ksmedia.h>
#include <libernt/audioenginehost.h>

static BOOL
ReadHex(PCWSTR Text, PBYTE Data, SIZE_T Size)
{
    SIZE_T Index;

    if (wcslen(Text) != Size * 2)
        return FALSE;
    for (Index = 0; Index < Size * 2; Index++)
    {
        WCHAR Digit = Text[Index];
        BYTE Value;

        if (Digit >= L'0' && Digit <= L'9')
            Value = (BYTE)(Digit - L'0');
        else if (Digit >= L'a' && Digit <= L'f')
            Value = (BYTE)(Digit - L'a' + 10);
        else
            return FALSE;
        Data[Index / 2] = (BYTE)((Index & 1) ? (Data[Index / 2] | Value) : (Value << 4));
    }
    return TRUE;
}

static HRESULT
Listen(WCHAR **Arguments)
{
    PAUDIO_LISTEN_ROUTINE Routine;
    HMODULE Module;
    HANDLE Stop[2];
    GUID Endpoint;
    HRESULT hr;

    hr = CLSIDFromString(Arguments[1], &Endpoint);
    if (FAILED(hr))
        return hr;
    Module = LoadLibraryW(L"audioses.dll");
    Routine = Module ? (PAUDIO_LISTEN_ROUTINE)GetProcAddress(Module, AUDIO_LISTEN_ENTRY) : NULL;
    Stop[0] = OpenEventW(SYNCHRONIZE, FALSE, Arguments[0]);
    Stop[1] = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(Arguments[2], NULL, 10));
    hr = Routine && Stop[0] && Stop[1] ? Routine(&Endpoint, Stop) : HRESULT_FROM_WIN32(GetLastError());
    if (Stop[0])
        CloseHandle(Stop[0]);
    if (Stop[1])
        CloseHandle(Stop[1]);
    return hr;
}

int
wmain(int argc, WCHAR **argv)
{
    AUDIO_ENGINE_HOST_REQUEST Request;
    PAUDIO_ENGINE_HOST_ROUTINE Host;
    HMODULE Module;
    HANDLE Ready;
    DWORD SessionId;
    PWSTR End;
    HRESULT hr;

    if (argc == 5 && !wcscmp(argv[1], L"listen"))
        return Listen(argv + 2);
    if (argc != 4)
        return E_INVALIDARG;
    SessionId = wcstoul(argv[1], &End, 10);
    if (*End || !ReadHex(argv[3], (PBYTE)&Request, sizeof(Request)))
        return E_INVALIDARG;

    Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[2]);
    if (!Ready)
        return HRESULT_FROM_WIN32(GetLastError());
    Module = LoadLibraryW(L"audioses.dll");
    Host = Module ? (PAUDIO_ENGINE_HOST_ROUTINE)GetProcAddress(Module, AUDIO_ENGINE_HOST_ENTRY) : NULL;
    if (!Host)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(Ready);
        return hr;
    }

    hr = Host(SessionId, &Request, Ready);
    CloseHandle(Ready);
    return hr;
}
