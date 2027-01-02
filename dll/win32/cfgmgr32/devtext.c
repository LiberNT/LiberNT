/*
 * PROJECT:     LiberNT device installation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resolve a device property in the caller's UI language
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winnls.h>
#include <winerror.h>
#include <winuser.h>
#include <devpropdef.h>
#include <libernt/devtext.h>
#include "devtext.h"

static HMODULE
OpenMessageFile(const LNT_DEVICE_TEXT *Ref)
{
    static const WCHAR Root[] = L"\\SystemRoot\\";
    static const WCHAR Variable[] = L"%SystemRoot%\\";
    PCWSTR File = Ref->File;
    ULONG Length = Ref->FileLength, Offset = 0;
    WCHAR Path[MAX_PATH * 2];

    if (Length >= ARRAYSIZE(Root) - 1 && !_wcsnicmp(File, Root, ARRAYSIZE(Root) - 1))
        Offset = ARRAYSIZE(Root) - 1;
    else if (Length >= ARRAYSIZE(Variable) - 1 && !_wcsnicmp(File, Variable, ARRAYSIZE(Variable) - 1))
        Offset = ARRAYSIZE(Variable) - 1;
    File += Offset;
    Length -= Offset;
    if (!Length || File[0] == L'\\' || File[0] == L'/')
        return NULL;
    Offset = 0;
    if (Length < 3 || File[1] != L':' || File[2] != L'\\')
    {
        Offset = GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
        if (!Offset || Offset >= ARRAYSIZE(Path))
            return NULL;
        Path[Offset++] = L'\\';
    }
    if (Length >= ARRAYSIZE(Path) - Offset)
        return NULL;
    memcpy(Path + Offset, File, Length * sizeof(WCHAR));
    Path[Offset + Length] = 0;
    return LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
}

static PWSTR
ReadMessage(LNT_DEVICE_TEXT *Ref)
{
    DWORD Flags = FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS;
    PWSTR Message = NULL;
    ULONG Id, Length = 0;
    HMODULE Module;

    if (Ref->Token[0] == L'%' || !LntTextNumber(Ref->Token + 1, Ref->TokenLength - 1, &Id))
        return NULL;
    Module = OpenMessageFile(Ref);
    if (!Module)
        return NULL;
    if (Ref->Token[0] == L'#')
    {
        Length = FormatMessageW(Flags, Module, Id, GetThreadUILanguage(), (PWSTR)&Message, 0, NULL);
        if (!Length)
            Length = FormatMessageW(Flags, Module, Id, 0, (PWSTR)&Message, 0, NULL);
        while (Length && (Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n'))
            --Length;
    }
    else if (Id <= 0xffff)
    {
        PCWSTR String;
        int Count = LoadStringW(Module, Id, (PWSTR)&String, 0);

        if (Count > 0)
        {
            Message = LocalAlloc(LMEM_FIXED, Count * sizeof(WCHAR));
            if (Message)
            {
                Length = Count;
                memcpy(Message, String, Length * sizeof(WCHAR));
            }
        }
    }
    FreeLibrary(Module);
    if (Message)
    {
        Ref->Fallback = Message;
        Ref->Length = Length;
    }
    return Message;
}

static LSTATUS
CopyText(PCWSTR Text, BOOL Ansi, void *Buffer, DWORD *Size)
{
    DWORD Capacity = *Size;

    if (Ansi)
    {
        *Size = WideCharToMultiByte(CP_ACP, 0, Text, -1, NULL, 0, NULL, NULL);
        if (!*Size)
            return GetLastError();
        if (!Buffer || Capacity < *Size)
            return ERROR_MORE_DATA;
        if (!WideCharToMultiByte(CP_ACP, 0, Text, -1, Buffer, *Size, NULL, NULL))
            return GetLastError();
    }
    else
    {
        *Size = LntTextBytes(wcslen(Text), MAXDWORD);
        if (!*Size)
            return ERROR_ARITHMETIC_OVERFLOW;
        if (!Buffer || Capacity < *Size)
            return ERROR_MORE_DATA;
        memcpy(Buffer, Text, *Size);
    }
    return ERROR_SUCCESS;
}

static LSTATUS
ResolveText(PCWSTR Raw, BOOL Ansi, void *Buffer, DWORD *Size)
{
    LNT_DEVICE_TEXT Ref;
    PWSTR Message, Text;
    DWORD Bytes;
    LSTATUS Error;

    if (!LntParseText(Raw, (ULONG)wcslen(Raw), &Ref))
        return CopyText(Raw, Ansi, Buffer, Size);
    Message = ReadMessage(&Ref);
    if (!Ref.Fallback)
        return CopyText(Raw, Ansi, Buffer, Size);
    Bytes = LntFormatText(&Ref, TRUE, NULL, 0);
    Text = Bytes ? HeapAlloc(GetProcessHeap(), 0, Bytes) : NULL;
    if (!Text)
        Error = Bytes ? ERROR_NOT_ENOUGH_MEMORY : ERROR_ARITHMETIC_OVERFLOW;
    else
    {
        if (LntFormatText(&Ref, TRUE, Text, Bytes))
            Error = CopyText(Text, Ansi, Buffer, Size);
        else
            Error = ERROR_INVALID_DATA;
        HeapFree(GetProcessHeap(), 0, Text);
    }
    LocalFree(Message);
    return Error;
}

LSTATUS
LntQueryDeviceText(HKEY Key, PCWSTR Name, BOOL Ansi, DWORD *Type, void *Buffer, DWORD *Size)
{
    DWORD Bytes = 0, ValueType;
    LSTATUS Error;
    PWSTR Raw;

    Error = RegQueryValueExW(Key, Name, NULL, NULL, NULL, &Bytes);
    if (Error)
        return Error;
    if (Bytes > MAXDWORD - sizeof(WCHAR))
        return ERROR_ARITHMETIC_OVERFLOW;
    Raw = HeapAlloc(GetProcessHeap(), 0, Bytes + sizeof(WCHAR));
    if (!Raw)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = RegQueryValueExW(Key, Name, NULL, &ValueType, (BYTE *)Raw, &Bytes);
    if (!Error)
    {
        if ((Name && ValueType != REG_SZ && ValueType != REG_EXPAND_SZ) ||
            (!Name && (ValueType & 0xffff) != DEVPROP_TYPE_STRING && (ValueType & 0xffff) != DEVPROP_TYPE_STRING_INDIRECT))
            Error = RegQueryValueExW(Key, Name, NULL, Type, Buffer, Size);
        else
        {
            Raw[Bytes / sizeof(WCHAR)] = 0;
            if (Type)
                *Type = Name ? REG_SZ : DEVPROP_TYPE_STRING;
            Error = ResolveText(Raw, Ansi, Buffer, Size);
        }
    }
    HeapFree(GetProcessHeap(), 0, Raw);
    return Error;
}
