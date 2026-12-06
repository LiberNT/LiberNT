/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that text copied on either side of a Remote Desktop connection can be pasted on the other
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <lm.h>
#include <freerdp/freerdp.h>
#include <freerdp/svc.h>
#include <freerdp/channels/channels.h>
#include <freerdp/channels/cliprdr.h>
#include "rdpclient.h"

#define USER "rdpclip"
#define TEXT_CHARS 128

typedef struct CLIP_CLIENT
{
    CHANNEL_ENTRY_POINTS_FREERDP_EX Entry;
    CHANNEL_DEF Def;
    LPVOID InitHandle;
    DWORD OpenHandle;
    CRITICAL_SECTION Lock;
    BYTE *Incoming;
    UINT32 IncomingSize, IncomingCapacity;
    BOOL LongNames;
    HANDLE Ready, Received;
    WCHAR Offer[TEXT_CHARS];
    WCHAR Text[TEXT_CHARS];
} CLIP_CLIENT;

typedef BOOL (WINAPI *QUERY_USER_TOKEN)(ULONG, PHANDLE);
typedef BOOL (WINAPI *ENUMERATE_SESSIONS)(HANDLE, DWORD, DWORD, PWTS_SESSION_INFOW *, DWORD *);
typedef BOOL (WINAPI *QUERY_SESSION)(HANDLE, DWORD, WTS_INFO_CLASS, LPWSTR *, DWORD *);
typedef VOID (WINAPI *FREE_MEMORY)(PVOID);

static void PutUInt16(BYTE *p, UINT16 value)
{
    p[0] = (BYTE)value;
    p[1] = (BYTE)(value >> 8);
}

static void PutUInt32(BYTE *p, UINT32 value)
{
    PutUInt16(p, (UINT16)value);
    PutUInt16(p + 2, (UINT16)(value >> 16));
}

static UINT16 GetUInt16(const BYTE *p)
{
    return (UINT16)(p[0] | p[1] << 8);
}

static UINT32 GetUInt32(const BYTE *p)
{
    return GetUInt16(p) | (UINT32)GetUInt16(p + 2) << 16;
}

static void Send(CLIP_CLIENT *Clip, UINT16 Type, UINT16 Flags, const void *Data, UINT32 Length)
{
    BYTE *Pdu = malloc(8 + Length);
    if (!Pdu)
        return;
    PutUInt16(Pdu, Type);
    PutUInt16(Pdu + 2, Flags);
    PutUInt32(Pdu + 4, Length);
    if (Length)
        memcpy(Pdu + 8, Data, Length);
    if (Clip->Entry.pVirtualChannelWriteEx(Clip->InitHandle, Clip->OpenHandle, Pdu, 8 + Length, Pdu) != CHANNEL_RC_OK)
        free(Pdu);
}

static void SendFormatList(CLIP_CLIENT *Clip)
{
    BYTE List[4 + 32] = {0};
    UINT32 Length = 0;
    if (Clip->Offer[0])
    {
        PutUInt32(List, CF_UNICODETEXT);
        Length = Clip->LongNames ? 4 + 2 : 4 + 32;
    }
    Send(Clip, CB_FORMAT_LIST, 0, List, Length);
}

static BOOL ListHasText(const CLIP_CLIENT *Clip, const BYTE *Data, UINT32 Length)
{
    UINT32 Offset = 0;
    while (Offset + 4 <= Length)
    {
        UINT32 Id = GetUInt32(Data + Offset);
        Offset += 4;
        if (Clip->LongNames)
        {
            while (Offset + 2 <= Length && GetUInt16(Data + Offset))
                Offset += 2;
            Offset += 2;
        }
        else
            Offset += 32;
        if (Id == CF_UNICODETEXT)
            return TRUE;
    }
    return FALSE;
}

static void ProcessPdu(CLIP_CLIENT *Clip, const BYTE *Pdu, UINT32 Length)
{
    UINT16 Type, Flags;
    UINT32 DataLength;
    const BYTE *Data = Pdu + 8;
    BYTE Caps[16] = {0}, Request[4];
    if (Length < 8)
        return;
    Type = GetUInt16(Pdu);
    Flags = GetUInt16(Pdu + 2);
    DataLength = GetUInt32(Pdu + 4);
    if (DataLength > Length - 8)
        return;
    switch (Type)
    {
    case CB_CLIP_CAPS:
        if (DataLength >= 16 && GetUInt16(Data + 4) == CB_CAPSTYPE_GENERAL)
            Clip->LongNames = (GetUInt32(Data + 12) & CB_USE_LONG_FORMAT_NAMES) != 0;
        break;
    case CB_MONITOR_READY:
        PutUInt16(Caps, 1);
        PutUInt16(Caps + 4, CB_CAPSTYPE_GENERAL);
        PutUInt16(Caps + 6, 12);
        PutUInt32(Caps + 8, CB_CAPS_VERSION_2);
        PutUInt32(Caps + 12, Clip->LongNames ? CB_USE_LONG_FORMAT_NAMES : 0);
        Send(Clip, CB_CLIP_CAPS, 0, Caps, sizeof(Caps));
        SendFormatList(Clip);
        SetEvent(Clip->Ready);
        break;
    case CB_FORMAT_LIST:
        Send(Clip, CB_FORMAT_LIST_RESPONSE, CB_RESPONSE_OK, NULL, 0);
        if (ListHasText(Clip, Data, DataLength))
        {
            PutUInt32(Request, CF_UNICODETEXT);
            Send(Clip, CB_FORMAT_DATA_REQUEST, 0, Request, sizeof(Request));
        }
        break;
    case CB_FORMAT_DATA_REQUEST:
        if (DataLength >= 4 && GetUInt32(Data) == CF_UNICODETEXT && Clip->Offer[0])
            Send(Clip, CB_FORMAT_DATA_RESPONSE, CB_RESPONSE_OK, Clip->Offer, (UINT32)(wcslen(Clip->Offer) + 1) * sizeof(WCHAR));
        else
            Send(Clip, CB_FORMAT_DATA_RESPONSE, CB_RESPONSE_FAIL, NULL, 0);
        break;
    case CB_FORMAT_DATA_RESPONSE:
        if (Flags & CB_RESPONSE_OK)
        {
            EnterCriticalSection(&Clip->Lock);
            memset(Clip->Text, 0, sizeof(Clip->Text));
            memcpy(Clip->Text, Data, min(DataLength, sizeof(Clip->Text) - sizeof(WCHAR)));
            LeaveCriticalSection(&Clip->Lock);
            SetEvent(Clip->Received);
        }
        break;
    }
}

static VOID VCAPITYPE ClipOpenEvent(LPVOID UserParam, DWORD OpenHandle, UINT Event, LPVOID Data, UINT32 DataLength,
                                UINT32 TotalLength, UINT32 DataFlags)
{
    CLIP_CLIENT *Clip = UserParam;
    if (Event == CHANNEL_EVENT_WRITE_COMPLETE || Event == CHANNEL_EVENT_WRITE_CANCELLED)
    {
        free(Data);
        return;
    }
    if (Event != CHANNEL_EVENT_DATA_RECEIVED)
        return;
    if (DataFlags & CHANNEL_FLAG_FIRST)
    {
        BYTE *Buffer = TotalLength > Clip->IncomingCapacity ? realloc(Clip->Incoming, TotalLength) : Clip->Incoming;
        if (!Buffer)
            return;
        if (TotalLength > Clip->IncomingCapacity)
            Clip->IncomingCapacity = TotalLength;
        Clip->Incoming = Buffer;
        Clip->IncomingSize = 0;
    }
    if (Clip->IncomingSize + DataLength > Clip->IncomingCapacity)
        return;
    memcpy(Clip->Incoming + Clip->IncomingSize, Data, DataLength);
    Clip->IncomingSize += DataLength;
    if (DataFlags & CHANNEL_FLAG_LAST)
        ProcessPdu(Clip, Clip->Incoming, Clip->IncomingSize);
}

static VOID VCAPITYPE ClipInitEvent(LPVOID UserParam, LPVOID InitHandle, UINT Event, LPVOID Data, UINT DataLength)
{
    CLIP_CLIENT *Clip = UserParam;
    if (Event == CHANNEL_EVENT_CONNECTED)
        Clip->Entry.pVirtualChannelOpenEx(Clip->InitHandle, &Clip->OpenHandle, Clip->Def.name, ClipOpenEvent);
}

static BOOL VCAPITYPE ClipEntry(PCHANNEL_ENTRY_POINTS_EX EntryPoints, PVOID InitHandle)
{
    PCHANNEL_ENTRY_POINTS_FREERDP_EX Entry = (PCHANNEL_ENTRY_POINTS_FREERDP_EX)EntryPoints;
    CLIP_CLIENT *Clip = Entry->pExtendedData;
    Clip->Entry = *Entry;
    Clip->InitHandle = InitHandle;
    strcpy(Clip->Def.name, CLIPRDR_SVC_CHANNEL_NAME);
    Clip->Def.options = CHANNEL_OPTION_INITIALIZED | CHANNEL_OPTION_ENCRYPT_RDP | CHANNEL_OPTION_COMPRESS_RDP |
                        CHANNEL_OPTION_SHOW_PROTOCOL;
    return Entry->pVirtualChannelInitEx(Clip, NULL, InitHandle, &Clip->Def, 1, VIRTUAL_CHANNEL_VERSION_WIN2000,
                                        ClipInitEvent) == CHANNEL_RC_OK;
}

static BOOL LoadClipboard(void *Context, void *Data)
{
    rdpContext *Rdp = Context;
    return freerdp_channels_client_load_ex(Rdp->channels, Rdp->settings, ClipEntry, Data) == 0;
}

static int SessionHelper(char **Arguments)
{
    WCHAR Text[TEXT_CHARS];
    DWORD Start = GetTickCount(), Written;
    HANDLE Output;
    if (!strcmp(Arguments[2], "set"))
    {
        HGLOBAL Memory;
        MultiByteToWideChar(CP_ACP, 0, Arguments[3], -1, Text, ARRAYSIZE(Text));
        Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(Text));
        if (!Memory)
            return 2;
        memcpy(GlobalLock(Memory), Text, sizeof(Text));
        GlobalUnlock(Memory);
        while (!OpenClipboard(NULL))
        {
            if (GetTickCount() - Start > 10000)
                return 3;
            Sleep(100);
        }
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, Memory);
        CloseClipboard();
        return 0;
    }
    Output = (HANDLE)(ULONG_PTR)strtoul(Arguments[3], NULL, 10);
    while (!OpenClipboard(NULL))
    {
        if (GetTickCount() - Start > 10000)
            return 3;
        Sleep(100);
    }
    Text[0] = 0;
    if (IsClipboardFormatAvailable(CF_UNICODETEXT))
    {
        HANDLE Memory = GetClipboardData(CF_UNICODETEXT);
        const WCHAR *Data = Memory ? GlobalLock(Memory) : NULL;
        if (Data)
        {
            lstrcpynW(Text, Data, ARRAYSIZE(Text));
            GlobalUnlock(Memory);
        }
    }
    CloseClipboard();
    WriteFile(Output, Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR), &Written, NULL);
    return 0;
}

static DWORD FindSession(void)
{
    HMODULE Wts = LoadLibraryW(L"wtsapi32.dll");
    ENUMERATE_SESSIONS Enumerate = (ENUMERATE_SESSIONS)(void *)GetProcAddress(Wts, "WTSEnumerateSessionsW");
    QUERY_SESSION Query = (QUERY_SESSION)(void *)GetProcAddress(Wts, "WTSQuerySessionInformationW");
    FREE_MEMORY Free = (FREE_MEMORY)(void *)GetProcAddress(Wts, "WTSFreeMemory");
    PWTS_SESSION_INFOW Sessions;
    DWORD Count, i, Found = (DWORD)-1;
    if (!Enumerate || !Query || !Free || !Enumerate(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
        return Found;
    for (i = 0; i < Count && Found == (DWORD)-1; ++i)
    {
        LPWSTR Name;
        DWORD Bytes;
        if (Query(WTS_CURRENT_SERVER_HANDLE, Sessions[i].SessionId, WTSUserName, &Name, &Bytes))
        {
            if (!_wcsicmp(Name, L"" USER))
                Found = Sessions[i].SessionId;
            Free(Name);
        }
    }
    Free(Sessions);
    return Found;
}

static BOOL RunInSession(DWORD Session, const char *Text, WCHAR *Result)
{
    QUERY_USER_TOKEN QueryUserToken = (QUERY_USER_TOKEN)(void *)GetProcAddress(LoadLibraryW(L"wtsapi32.dll"), "WTSQueryUserToken");
    SECURITY_ATTRIBUTES Inherit = {sizeof(Inherit), NULL, TRUE};
    STARTUPINFOA Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    char Path[MAX_PATH], Command[MAX_PATH + TEXT_CHARS + 64], Temp[MAX_PATH], File[MAX_PATH];
    HANDLE Token, Output = INVALID_HANDLE_VALUE;
    DWORD Exit = 1, Read = 0;
    BOOL Started;
    if (!QueryUserToken || !QueryUserToken(Session, &Token))
        return FALSE;
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    if (Result)
    {
        GetTempPathA(ARRAYSIZE(Temp), Temp);
        GetTempFileNameA(Temp, "clp", 0, File);
        Output = CreateFileA(File, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (Output == INVALID_HANDLE_VALUE)
        {
            CloseHandle(Token);
            return FALSE;
        }
        _snprintf(Command, sizeof(Command), "\"%s\" Clipboard get %lu", Path, (ULONG)(ULONG_PTR)Output);
    }
    else
        _snprintf(Command, sizeof(Command), "\"%s\" Clipboard set \"%s\"", Path, Text);
    Command[sizeof(Command) - 1] = 0;
    Startup.lpDesktop = "winsta0\\default";
    Started = CreateProcessAsUserA(Token, NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    CloseHandle(Token);
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, 30000);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    if (Result)
    {
        Result[0] = 0;
        SetFilePointer(Output, 0, NULL, FILE_BEGIN);
        ReadFile(Output, Result, (TEXT_CHARS - 1) * sizeof(WCHAR), &Read, NULL);
        Result[min(Read / sizeof(WCHAR), TEXT_CHARS - 1)] = 0;
        CloseHandle(Output);
    }
    return Started && Exit == 0;
}

/* Needs SYSTEM outside the console session; the client copies text before it connects, then the session copies other text */
START_TEST(Clipboard)
{
    static CLIP_CLIENT Clip;
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char **Arguments, FromSession[64];
    WCHAR Pasted[TEXT_CHARS], Expected[64];
    DWORD Session = (DWORD)-1, Start;
    BOOL Matched = FALSE;

    if (winetest_get_mainargs(&Arguments) >= 4 && (!strcmp(Arguments[2], "set") || !strcmp(Arguments[2], "get")))
    {
        ExitProcess(SessionHelper(Arguments));
        return;
    }
    if (!RdpTestStart(&Setup))
        return;
    InitializeCriticalSection(&Clip.Lock);
    Clip.LongNames = TRUE;
    Clip.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Clip.Received = CreateEventW(NULL, FALSE, FALSE, NULL);
    swprintf(Clip.Offer, ARRAYSIZE(Clip.Offer), L"copied on the client %lu", GetTickCount());
    if (RdpTestAddUser(L"" USER))
    {
        RdpClientStartWithChannel(&Client, USER, LoadClipboard, &Clip);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", USER, Client.Error);
        ok(WaitForSingleObject(Clip.Ready, 60000) == WAIT_OBJECT_0, "the server never sent the clipboard monitor ready\n");
        for (Start = GetTickCount(); GetTickCount() - Start < 60000 && Session == (DWORD)-1; Sleep(1000))
            Session = FindSession();
        ok(Session != (DWORD)-1, "no session of %s\n", USER);
        if (Session != (DWORD)-1 && Client.Alive)
        {
            for (Start = GetTickCount(); GetTickCount() - Start < 60000 && !Matched; Sleep(2000))
                Matched = RunInSession(Session, NULL, Pasted) && !wcscmp(Pasted, Clip.Offer);
            ok(Matched, "the session pasted \"%ls\", not the client's \"%ls\"\n", Pasted, Clip.Offer);

            _snprintf(FromSession, sizeof(FromSession), "copied in the session %lu", GetTickCount());
            FromSession[sizeof(FromSession) - 1] = 0;
            MultiByteToWideChar(CP_ACP, 0, FromSession, -1, Expected, ARRAYSIZE(Expected));
            ok(RunInSession(Session, FromSession, NULL), "the session could not copy text\n");
            Matched = FALSE;
            for (Start = GetTickCount(); GetTickCount() - Start < 30000 && !Matched;)
            {
                if (WaitForSingleObject(Clip.Received, 1000) != WAIT_OBJECT_0)
                    continue;
                EnterCriticalSection(&Clip.Lock);
                Matched = !wcscmp(Clip.Text, Expected);
                LeaveCriticalSection(&Clip.Lock);
            }
            ok(Matched, "the client never received \"%ls\" from the session\n", Expected);
            ok(Client.Alive, "%s was disconnected: 0x%08x\n", USER, Client.Error);
        }
        RdpClientStop(&Client);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
    CloseHandle(Clip.Ready);
    CloseHandle(Clip.Received);
    free(Clip.Incoming);
    DeleteCriticalSection(&Clip.Lock);
}
