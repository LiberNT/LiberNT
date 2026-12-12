/*
 * PROJECT:     LiberNT DNS Client API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Answers queries from the hosts file when the DNS Client service does not run
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <winreg.h>
#include <strsafe.h>

#define NDEBUG
#include <debug.h>

#define HOSTS_TTL 86400

static BOOL HostsGetPath(PWSTR Path, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);
    size_t Length;

    if (RegGetValueW(HKEY_LOCAL_MACHINE,
                     L"System\\CurrentControlSet\\Services\\Tcpip\\Parameters",
                     L"DatabasePath",
                     RRF_RT_REG_SZ,
                     NULL,
                     Path,
                     &Size) != ERROR_SUCCESS || !Path[0])
    {
        Length = GetSystemDirectoryW(Path, Count);
        if (!Length || Length >= Count || FAILED(StringCchCatW(Path, Count, L"\\drivers\\etc")))
            return FALSE;
    }

    if (FAILED(StringCchLengthW(Path, Count, &Length)))
        return FALSE;
    if (Path[Length - 1] != L'\\' && FAILED(StringCchCatW(Path, Count, L"\\")))
        return FALSE;
    return SUCCEEDED(StringCchCatW(Path, Count, L"hosts"));
}

static PSTR HostsRead(VOID)
{
    WCHAR Path[MAX_PATH];
    LARGE_INTEGER Size;
    HANDLE File;
    PSTR Contents = NULL;
    DWORD Done = 0, Chunk;

    if (!HostsGetPath(Path, ARRAYSIZE(Path)))
        return NULL;
    File = CreateFileW(Path,
                       GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;

    if (GetFileSizeEx(File, &Size) && Size.QuadPart < MAXDWORD)
        Contents = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size.LowPart + 1);
    if (Contents)
    {
        while (Done < Size.LowPart && ReadFile(File, Contents + Done, Size.LowPart - Done, &Chunk, NULL) && Chunk)
            Done += Chunk;
        Contents[Done] = '\0';
    }
    CloseHandle(File);
    return Contents;
}

static BOOL HostsSameName(LPCWSTR Left, LPCWSTR Right)
{
    size_t LeftLength = wcslen(Left), RightLength = wcslen(Right);

    if (LeftLength && Left[LeftLength - 1] == L'.')
        LeftLength--;
    if (RightLength && Right[RightLength - 1] == L'.')
        RightLength--;
    return LeftLength && LeftLength == RightLength && !_wcsnicmp(Left, Right, LeftLength);
}

static BOOL HostsParseAddress(PCSTR Text, WORD *Type, PVOID Address)
{
    PCSTR End;

    if (NT_SUCCESS(RtlIpv4StringToAddressA(Text, TRUE, &End, Address)) && !*End)
        *Type = DNS_TYPE_A;
    else if (NT_SUCCESS(RtlIpv6StringToAddressA(Text, &End, Address)) && !*End)
        *Type = DNS_TYPE_AAAA;
    else
        return FALSE;
    return TRUE;
}

static VOID HostsReverseName(WORD Type, const BYTE *Address, PWSTR Name, DWORD Count)
{
    static const WCHAR Hex[] = L"0123456789abcdef";
    int i;

    if (Type == DNS_TYPE_A)
    {
        StringCchPrintfW(Name, Count, L"%u.%u.%u.%u.in-addr.arpa", Address[3], Address[2], Address[1], Address[0]);
        return;
    }
    ASSERT(Count >= sizeof(IN6_ADDR) * 4 + ARRAYSIZE(L"ip6.arpa"));
    for (i = sizeof(IN6_ADDR) - 1; i >= 0; i--)
    {
        *Name++ = Hex[Address[i] & 0xF];
        *Name++ = L'.';
        *Name++ = Hex[Address[i] >> 4];
        *Name++ = L'.';
    }
    wcscpy(Name, L"ip6.arpa");
}

static PDNS_RECORDW HostsCreateRecord(LPCWSTR Name, WORD Type, const VOID *Address, LPCWSTR Host)
{
    PDNS_RECORDW Record = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(DNS_RECORDW));

    if (!Record)
        return NULL;
    Record->wType = Type;
    Record->Flags.S.Section = DnsSectionAnswer;
    Record->Flags.S.CharSet = DnsCharSetUnicode;
    Record->dwTtl = HOSTS_TTL;
    Record->pName = xstrsave(Name);
    if (Type == DNS_TYPE_PTR)
    {
        Record->wDataLength = sizeof(DNS_PTR_DATAW);
        Record->Data.PTR.pNameHost = xstrsave(Host);
    }
    else if (Type == DNS_TYPE_A)
    {
        Record->wDataLength = sizeof(DNS_A_DATA);
        CopyMemory(&Record->Data.A.IpAddress, Address, sizeof(IP4_ADDRESS));
    }
    else
    {
        Record->wDataLength = sizeof(DNS_AAAA_DATA);
        CopyMemory(&Record->Data.AAAA.Ip6Address, Address, sizeof(IP6_ADDRESS));
    }

    if (!Record->pName || (Type == DNS_TYPE_PTR && !Record->Data.PTR.pNameHost))
    {
        DnsIntFreeRecordList((PDNS_RECORD)Record);
        return NULL;
    }
    return Record;
}

/* Returns ERROR_FILE_NOT_FOUND when the hosts file has no answer */
DNS_STATUS
DnsIntQueryHosts(LPCWSTR Name, WORD Type, DWORD Options, PDNS_RECORDW *Result)
{
    static const CHAR Blank[] = " \t";
    WCHAR Host[DNS_MAX_NAME_BUFFER_LENGTH], Reverse[sizeof(IN6_ADDR) * 4 + ARRAYSIZE(L"ip6.arpa")];
    PDNS_RECORDW *Tail = Result;
    DNS_STATUS Status = ERROR_FILE_NOT_FOUND;
    PSTR Contents, Line, Next, Word, Context;
    IN6_ADDR Address;
    WORD LineType;

    *Result = NULL;
    if ((Options & (DNS_QUERY_NO_HOSTS_FILE | DNS_QUERY_WIRE_ONLY)) ||
        (Type != DNS_TYPE_A && Type != DNS_TYPE_AAAA && Type != DNS_TYPE_PTR))
    {
        return ERROR_FILE_NOT_FOUND;
    }

    Contents = HostsRead();
    if (!Contents)
        return ERROR_FILE_NOT_FOUND;

    for (Line = Contents; *Line; Line = Next)
    {
        Next = Line + strcspn(Line, "\r\n");
        if (*Next)
            *Next++ = '\0';
        Line[strcspn(Line, "#")] = '\0';

        Word = strtok_s(Line, Blank, &Context);
        if (!Word || !HostsParseAddress(Word, &LineType, &Address) || (Type != DNS_TYPE_PTR && Type != LineType))
            continue;
        if (Type == DNS_TYPE_PTR)
        {
            HostsReverseName(LineType, (const BYTE *)&Address, Reverse, ARRAYSIZE(Reverse));
            if (!HostsSameName(Name, Reverse))
                continue;
        }

        while ((Word = strtok_s(NULL, Blank, &Context)) != NULL)
        {
            if (!MultiByteToWideChar(CP_ACP, 0, Word, -1, Host, ARRAYSIZE(Host)))
                continue;
            if (Type != DNS_TYPE_PTR && !HostsSameName(Name, Host))
                continue;
            *Tail = HostsCreateRecord(Name, Type, &Address, Host);
            if (!*Tail)
            {
                DnsIntFreeRecordList((PDNS_RECORD)*Result);
                *Result = NULL;
                Status = ERROR_OUTOFMEMORY;
                goto Done;
            }
            Tail = &(*Tail)->pNext;
            Status = ERROR_SUCCESS;
            break;
        }
    }

Done:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Contents);
    return Status;
}
