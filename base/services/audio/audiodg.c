/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plays a shared render endpoint for the programs of a session that may not open the device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmreg.h>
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
