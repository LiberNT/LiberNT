/*
 * PROJECT:     LiberNT net command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NET VIEW: list the servers of the network and the shared resources of one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "net.h"

static ULONG ListServers(LPNETRESOURCEW Container, ULONG Depth, BOOL *Header)
{
    DWORD Count, Size = 0x10000, Index;
    LPNETRESOURCEW Buffer;
    ULONG Servers = 0;
    HANDLE Enum;

    if (Depth == 3 || WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, 0, Container, &Enum) != NO_ERROR)
        return 0;
    Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
    while (Buffer != NULL)
    {
        Count = (DWORD)-1;
        Size = 0x10000;
        if (WNetEnumResourceW(Enum, &Count, Buffer, &Size) != NO_ERROR)
            break;
        for (Index = 0; Index < Count; Index++)
        {
            if (Buffer[Index].dwDisplayType != RESOURCEDISPLAYTYPE_SERVER)
            {
                if (Buffer[Index].dwUsage & RESOURCEUSAGE_CONTAINER)
                    Servers += ListServers(&Buffer[Index], Depth + 1, Header);
                continue;
            }
            if (!*Header)
            {
                PrintMessageString(4700);
                ConPuts(StdOut, L"\n");
                PrintPadding(L'-', 79);
                ConPuts(StdOut, L"\n");
                *Header = TRUE;
            }
            ConPrintf(StdOut, L"%-23s%s\n", Buffer[Index].lpRemoteName,
                      Buffer[Index].lpComment != NULL ? Buffer[Index].lpComment : L"");
            Servers++;
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    WNetCloseEnum(Enum);
    return Servers;
}

static int __cdecl CompareShares(const void *Left, const void *Right)
{
    return _wcsicmp(((const SHARE_INFO_1 *)Left)->shi1_netname, ((const SHARE_INFO_1 *)Right)->shi1_netname);
}

static BOOL IsHidden(const SHARE_INFO_1 *Share)
{
    size_t Length = wcslen(Share->shi1_netname);

    return (Share->shi1_type & STYPE_SPECIAL) || (Length != 0 && Share->shi1_netname[Length - 1] == L'$');
}

static PCWSTR UsedAs(PUSE_LIST List, PCWSTR Server, PCWSTR Share)
{
    WCHAR Remote[MAX_PATH];
    DWORD Index;

    StringCchPrintfW(Remote, ARRAYSIZE(Remote), L"%s\\%s", Server, Share);
    for (Index = 0; List != NULL && Index < List->Count; Index++)
    {
        if (List->Entries[Index].Connected && _wcsicmp(List->Entries[Index].Remote, Remote) == 0)
            return List->Entries[Index].Local[0] != 0 ? List->Entries[Index].Local : NULL;
    }
    return L"";
}

static DWORD PrintColumn(DWORD Message, DWORD Width)
{
    WCHAR Title[64] = L"";
    DWORD Length;

    Length = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, hModuleNetMsg, Message,
                            LANG_USER_DEFAULT, Title, ARRAYSIZE(Title), NULL);
    Width = max(Width, Length) + 2;
    ConPrintf(StdOut, L"%-*s", Width, Title);
    return Width;
}

static DWORD TypeMessage(const SHARE_INFO_1 *Share)
{
    switch (Share->shi1_type & STYPE_MASK)
    {
        case STYPE_PRINTQ:
            return 4711;
        case STYPE_DEVICE:
            return 4712;
        case STYPE_IPC:
            return 4713;
        default:
            return 4710;
    }
}

static INT ListShares(PWSTR Server, BOOL All)
{
    DWORD Read = 0, Total = 0, Error, Index, Shown = 0, Names = 0, Comments = 0, Types = 0, Used;
    PSHARE_INFO_1 Shares = NULL;
    PSERVER_INFO_101 Info = NULL;
    PUSE_LIST List = NULL;

    Error = NetShareEnum(Server, 1, (LPBYTE *)&Shares, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    if (Error != NERR_Success)
    {
        PrintErrorMessage(Error);
        return 2;
    }
    for (Index = 0; Index < Read; Index++)
    {
        if (!All && IsHidden(&Shares[Index]))
            continue;
        Shares[Shown] = Shares[Index];
        Names = max(Names, (DWORD)wcslen(Shares[Shown].shi1_netname));
        if (Shares[Shown].shi1_remark != NULL)
            Comments = max(Comments, (DWORD)wcslen(Shares[Shown].shi1_remark));
        if ((Shares[Shown].shi1_type & STYPE_MASK) == STYPE_PRINTQ)
            Types = 5;
        Shown++;
    }
    if (Shown == 0)
    {
        PrintMessageString(3683);
        ConPuts(StdOut, L"\n");
        NetApiBufferFree(Shares);
        return 0;
    }
    qsort(Shares, Shown, sizeof(*Shares), CompareShares);
    GetConnections(&List, FALSE);
    PrintMessageStringV(4377, Server);
    ConPuts(StdOut, L"\n");
    if (NetServerGetInfo(Server, 101, (LPBYTE *)&Info) != NERR_Success)
        Info = NULL;
    ConPrintf(StdOut, L"%s\n\n", Info != NULL && Info->sv101_comment != NULL ? Info->sv101_comment : L"");
    if (Info != NULL)
        NetApiBufferFree(Info);

    Names = PrintColumn(4744, Names);
    Types = PrintColumn(4745, Types);
    Used = PrintColumn(4746, 0);
    Comments = PrintColumn(4747, Comments);
    ConPuts(StdOut, L"\n\n");
    PrintPadding(L'-', 79);
    ConPuts(StdOut, L"\n");
    for (Index = 0; Index < Shown; Index++)
    {
        PCWSTR As = UsedAs(List, Server, Shares[Index].shi1_netname);

        ConPrintf(StdOut, L"%-*s", Names, Shares[Index].shi1_netname);
        PrintPaddedMessageString(TypeMessage(&Shares[Index]), Types);
        if (As == NULL)
            PrintPaddedMessageString(4702, Used);
        else
            ConPrintf(StdOut, L"%-*s", Used, As);
        ConPrintf(StdOut, L"%-*s\n", Comments, Shares[Index].shi1_remark != NULL ? Shares[Index].shi1_remark : L"");
    }
    HeapFree(GetProcessHeap(), 0, List);
    NetApiBufferFree(Shares);
    PrintErrorMessage(NO_ERROR);
    return 0;
}

INT cmdView(INT argc, WCHAR **argv)
{
    PWSTR Server = NULL;
    BOOL All = FALSE, Header = FALSE;
    INT Index;

    for (Index = 2; Index < argc; Index++)
    {
        if (_wcsicmp(argv[Index], L"/all") == 0)
            All = TRUE;
        else if (argv[Index][0] == L'\\' && argv[Index][1] == L'\\' && argv[Index][2] != 0 && Server == NULL)
            Server = argv[Index];
        else
        {
            PrintMessageString(4381);
            ConPuts(StdOut, L"\n");
            PrintNetMessage(MSG_VIEW_SYNTAX);
            return 1;
        }
    }
    if (Server != NULL)
        return ListShares(Server, All);
    if (ListServers(NULL, 0, &Header) == 0)
    {
        PrintErrorMessage(ERROR_NO_BROWSER_SERVERS_FOUND);
        return 2;
    }
    PrintErrorMessage(NO_ERROR);
    return 0;
}
