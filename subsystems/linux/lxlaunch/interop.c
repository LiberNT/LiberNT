/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation policy, path translation and WSLENV transfer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winreg.h>
#include <winioctl.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include "../include/lxioctl.h"
#include "../include/lxlaunch.h"
#include "../include/lxinterop.h"
#include "../include/lxformat.h"

static ULONG
LxInstallationFlags(PCWSTR Root)
{
    DWORD Flags = LX_ENABLE_INTEROP | LX_APPEND_NT_PATH, Size = sizeof(Flags);
    LONG Error;
    PCHAR Data;

    Error = RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Linux\\DistributionFlags", Root,
                         RRF_RT_REG_DWORD, NULL, &Flags, &Size);
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND && Error != ERROR_PATH_NOT_FOUND)
        return 0;
    SetLastError(ERROR_INVALID_DATA);
    Data = LxReadRootFile(Root, L"\\etc\\wsl.conf");
    if (!Data && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
        return 0;
    Flags = LxConfig(Data, Flags);
    free(Data);
    return Flags;
}

static PCSTR
LxFindValue(PCSTR Data, ULONG Size, PCSTR Name)
{
    ULONG Length = (ULONG)strlen(Name), i;
    for (i = 0; i < Size; i += (ULONG)strlen(Data + i) + 1)
        if (!strncmp(Data + i, Name, Length) && Data[i + Length] == '=')
            return Data + i + Length + 1;
    return NULL;
}

static VOID
LxImportEnvironment(PLX_LAUNCH Launch, ULONG Flags, PCHAR Maps, ULONG Bytes)
{
    PWSTR Block = GetEnvironmentStringsW(), Entry;
    PCHAR List = NULL, Assignment = malloc(LX_PACKET_LIMIT);

    if (Block && Assignment)
    {
        for (Entry = Block; *Entry; Entry += wcslen(Entry) + 1)
        {
            if (!_wcsnicmp(Entry, L"WSLENV=", 7))
            {
                List = LxToUtf8(Entry);
                if (List)
                    LxEnvSet(&Launch->Env, List);
                break;
            }
        }
        for (Entry = Block; *Entry; Entry += wcslen(Entry) + 1)
        {
            PCHAR Text = LxToUtf8(Entry), Value = Text ? strchr(Text, '=') : NULL;
            if (Value && Value != Text)
            {
                SIZE_T Length = Value - Text;
                int Bits = LxEnvFlags(List ? List + 7 : NULL, Text, Length, TRUE);
                BOOL Path = (Flags & LX_APPEND_NT_PATH) && Length == 4 && !_strnicmp(Text, "PATH", 4);
                if (Path || Bits)
                {
                    if (Path)
                    {
                        PCSTR Old = LxFindValue(Launch->Env.Buffer, Launch->Env.Length, "PATH");
                        Length = 5;
                        memcpy(Assignment, "PATH=", Length);
                        if (Old && *Old && strlen(Old) < LX_PACKET_LIMIT - 6)
                        {
                            memcpy(Assignment + Length, Old, strlen(Old));
                            Length += strlen(Old);
                            Assignment[Length++] = ':';
                        }
                        Bits = LX_ENV_LIST | LX_ENV_PATH;
                    }
                    else
                    {
                        Length++;
                        memcpy(Assignment, Text, Length);
                    }
                    if (LxMapList(Assignment + Length, LX_PACKET_LIMIT - Length, Value + 1, Maps, Bytes, Bits, TRUE))
                        LxEnvSet(&Launch->Env, Assignment);
                }
            }
            free(Text);
        }
    }
    if (Block)
        FreeEnvironmentStringsW(Block);
    free(Assignment);
    free(List);
}

ULONG
LxLaunchSettings(PLX_LAUNCH Launch, HANDLE Device, PCWSTR Root, PCWSTR NtName, ULONG Length)
{
    PCHAR Maps = malloc(LX_PACKET_LIMIT);
    DWORD Bytes = 0;
    ULONG Flags = LxInstallationFlags(Root);

    if (Maps)
    {
        if ((Launch->Flags & LX_CREATE_NEW_INSTANCE) ||
            !DeviceIoControl(Device, IOCTL_LX_MOUNTS, (PVOID)NtName, Length, Maps, LX_PACKET_LIMIT, &Bytes, NULL))
            Bytes = 0;
        LxImportEnvironment(Launch, Flags, Maps, Bytes);
        free(Maps);
    }
    return Flags;
}

static BOOL
LxExportValue(PWSTR *Environment, PCSTR Name, PCSTR Value)
{
    UNICODE_STRING Key, Data;
    PWSTR Wide = malloc(65534 * sizeof(WCHAR));
    BOOL Ok = FALSE;
    if (Wide && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Name, -1, Wide, 32767) &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Value, -1, Wide + 32767, 32767))
    {
        RtlInitUnicodeString(&Key, Wide);
        RtlInitUnicodeString(&Data, Wide + 32767);
        Ok = RtlSetEnvironmentVariable(Environment, &Key, &Data) >= 0;
    }
    free(Wide);
    return Ok;
}

PWSTR
LxWindowsEnvironment(LX_PACKET *Packet)
{
    PCHAR Data = Packet->Data + Packet->Maps + Packet->Args;
    PCSTR List = LxFindValue(Data, Packet->Env, "WSLENV");
    PWSTR Environment = NULL;
    ULONG i;
    PCHAR Buffer;
    BOOL Ok;

    if (RtlCreateEnvironment(TRUE, &Environment) < 0)
        return NULL;
    if (!List)
        return Environment;
    Buffer = malloc(LX_PACKET_LIMIT);
    Ok = Buffer && LxExportValue(&Environment, "WSLENV", List);
    for (i = 0; Ok && i < Packet->Env; )
    {
        PCHAR Entry = Data + i, Equals = strchr(Entry, '=');
        int Bits;
        i += (ULONG)strlen(Entry) + 1;
        if (!Equals || Equals == Entry || !strncmp(Entry, "WSLENV=", 7))
            continue;
        Bits = LxEnvFlags(List, Entry, Equals - Entry, FALSE);
        if (!Bits)
            continue;
        *Equals = 0;
        if (LxMapList(Buffer, LX_PACKET_LIMIT, Equals + 1, Packet->Data, Packet->Maps, Bits, FALSE))
            Ok = LxExportValue(&Environment, Entry, Buffer);
    }
    free(Buffer);
    if (!Ok)
    {
        RtlDestroyEnvironment(Environment);
        return NULL;
    }
    return Environment;
}
