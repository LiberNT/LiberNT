/*
 * PROJECT:     LiberNT Clipboard Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Publish redirected text as Unicode clipboard data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <libernt/lntcmd.h>
#include "resource.h"

static HGLOBAL
DecodeInput(const BYTE *Bytes, int Length)
{
    UINT Page = GetConsoleOutputCP();
    BOOL Wide = Length >= 2 && !(Length % sizeof(WCHAR)) && IsTextUnicode(Bytes, Length, NULL);
    HGLOBAL Data;
    PWSTR Text;
    int Count;

    if (!Page)
        Page = CP_ACP;
    if (Wide)
        Count = Length / sizeof(WCHAR);
    else if (Length)
    {
        Count = MultiByteToWideChar(Page, 0, (PCSTR)Bytes, Length, NULL, 0);
        if (!Count)
            return NULL;
    }
    else
        Count = 0;

    if ((SIZE_T)Count >= (SIZE_T)-1 / sizeof(WCHAR))
        return NULL;
    Data = GlobalAlloc(GMEM_MOVEABLE, ((SIZE_T)Count + 1) * sizeof(WCHAR));
    if (!Data)
        return NULL;
    Text = GlobalLock(Data);
    if (!Text)
    {
        GlobalFree(Data);
        return NULL;
    }
    if (Wide)
        memcpy(Text, Bytes, Length);
    else if (Count && MultiByteToWideChar(Page, 0, (PCSTR)Bytes, Length, Text, Count) != Count)
    {
        GlobalUnlock(Data);
        GlobalFree(Data);
        return NULL;
    }
    Text[Count] = UNICODE_NULL;
    GlobalUnlock(Data);
    return Data;
}

static HGLOBAL
ReadInput(HANDLE Input)
{
    BYTE *Buffer = NULL;
    DWORD Used = 0, Capacity = 0, Read;
    HGLOBAL Data = NULL;

    for (;;)
    {
        if (Used == Capacity)
        {
            BYTE *Larger;

            if (Capacity == INT_MAX)
                break;
            Capacity = Capacity ? min(Capacity * 2, (DWORD)INT_MAX) : 4096;
            Larger = realloc(Buffer, Capacity);
            if (!Larger)
                break;
            Buffer = Larger;
        }
        if (!ReadFile(Input, Buffer + Used, Capacity - Used, &Read, NULL))
        {
            DWORD Error = GetLastError();

            if (Error != ERROR_BROKEN_PIPE && Error != ERROR_HANDLE_EOF)
                break;
            Read = 0;
        }
        if (!Read)
        {
            Data = DecodeInput(Buffer, (int)Used);
            break;
        }
        Used += Read;
    }
    free(Buffer);
    return Data;
}

static BOOL
PublishText(HGLOBAL Data)
{
    HWND Owner;
    BOOL Published = FALSE;

    Owner = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (!Owner)
        return FALSE;
    if (OpenClipboard(Owner))
    {
        Published = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, Data) != NULL;
        CloseClipboard();
    }
    DestroyWindow(Owner);
    return Published;
}

int
wmain(int Count, PWSTR *Arguments)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD Mode;
    HGLOBAL Data;
    CMD_OPTION Help = { L"/?", CmdOptionSwitch };

    if (!CmdParseOptions(L"CLIP", Count, Arguments, &Help, 1, NULL))
        return 1;
    if (Help.Present)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_HELP);
        return 0;
    }
    if (GetConsoleMode(Input, &Mode))
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_USAGE);
        return 1;
    }
    Data = ReadInput(Input);
    if (!Data)
        return 1;
    if (PublishText(Data))
        return 0;
    GlobalFree(Data);
    return 1;
}
