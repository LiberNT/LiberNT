/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server's shares arrive complete, whatever their number, and failures have the codes of Windows 11
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <lmcons.h>
#include <lmerr.h>
#include <lmshare.h>
#include <lmapibuf.h>
#include <stdint.h>
#include "base/services/smbc/mapping_control.h"
#include "base/services/smbc/mapping_record.h"
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-share-enum.h>
#include <hostcheck.h>

#define SMBC_MAX_NAME 255
#include "base/services/smbc/shares_page.h"

static DWORD SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs);
#include "dll/win32/netapi32/engineshares.c"

#define SHARES 700
static struct smb2_share_info_1 Shares[SHARES];
static char Names[SHARES][24], Remarks[SHARES][40];
static ULONG ShareCount, Calls, Buffers;
static DWORD ServerError, ChannelError;

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Text, int TextLength, LPWSTR Wide, int WideChars)
{
    int i;

    HOST_CHECK(CodePage == CP_UTF8 && TextLength == -1);
    for (i = 0; i < WideChars; i++)
        if ((Wide[i] = (WCHAR)(UCHAR)Text[i]) == 0)
            return i + 1;
    return 0;
}

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Bytes) { Buffers++; return malloc(Bytes); }
HLOCAL WINAPI LocalFree(HLOCAL Memory) { if (Memory) Buffers--; free(Memory); return NULL; }
NET_API_STATUS WINAPI NetApiBufferAllocate(DWORD Bytes, LPVOID *Buffer) { Buffers++; *Buffer = malloc(Bytes); return NERR_Success; }
NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Buffer) { Buffers--; free(Buffer); return NERR_Success; }

static DWORD SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs)
{
    WCHAR Text[SMBC_CTL_PAYLOAD_CHARS], *Fields[4];
    ULONG Start = 0;

    Calls++;
    if (ChannelError != NO_ERROR)
        return ChannelError;
    wcscpy(Text, Request);
    HOST_CHECK(SmbcCtlSplit(Text, Fields, 4) == 3 && !wcscmp(Fields[0], L"SHARES") && !wcscmp(Fields[1], L"nas"));
    HOST_CHECK(SmbcMappingGetDecimal(Fields[2], &Start));
    *ReplyChars = SmbcSharesPage(Shares, ShareCount, Start, ServerError, Reply, ReplySize);
    HOST_CHECK(*ReplyChars == wcslen(Reply) + 1 && *ReplyChars <= ReplySize);
    return NO_ERROR;
}

static void CheckAll(ULONG Count)
{
    DWORD Read = 0, Total = 0, Resume = 0, Error, i;
    LPBYTE Buffer = NULL;
    ULONG Wrong = 0;

    ShareCount = Count;
    Error = NetShareEnumFromEngine(L"nas", 1, &Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, &Resume);
    HOST_CHECK_MSG(Error == NERR_Success && Read == Count && Total == Count && Resume == 0, "%u shares: error %u, %u read of %u",
                   (unsigned)Count, (unsigned)Error, (unsigned)Read, (unsigned)Total);
    for (i = 0; i < Read; i++)
    {
        SHARE_INFO_1 *Info = &((SHARE_INFO_1 *)Buffer)[i];
        WCHAR Name[24], Remark[40];

        MultiByteToWideChar(CP_UTF8, 0, Names[i], -1, Name, ARRAYSIZE(Name));
        MultiByteToWideChar(CP_UTF8, 0, Remarks[i], -1, Remark, ARRAYSIZE(Remark));
        if (wcscmp(Info->shi1_netname, Name) || wcscmp(Info->shi1_remark, Remark) ||
            Info->shi1_type != (i % 5 == 4 ? STYPE_PRINTQ : STYPE_DISKTREE))
        {
            Wrong++;
        }
    }
    HOST_CHECK_MSG(Wrong == 0, "%u of %u records are wrong", (unsigned)Wrong, (unsigned)Read);
    if (Buffer)
        NetApiBufferFree(Buffer);
    HOST_CHECK_MSG(Buffers == 0, "%u buffers are left", (unsigned)Buffers);
}

/* The size that a caller prefers changes nothing: Windows 11 has the whole list for 0 and 1 byte as well */
static void CheckPreferred(ULONG Count, DWORD Level, DWORD Preferred)
{
    DWORD Read = 0, Total = 0, Resume = 0, Error, i;
    LPBYTE Buffer = NULL;
    WCHAR Name[24];

    ShareCount = Count;
    Error = NetShareEnumFromEngine(L"nas", Level, &Buffer, Preferred, &Read, &Total, &Resume);
    HOST_CHECK_MSG(Error == NERR_Success && Read == Count && Total == Count && Resume == 0,
                   "%u bytes: error %u, %u of %u shares, resume %u", (unsigned)Preferred, (unsigned)Error, (unsigned)Read,
                   (unsigned)Total, (unsigned)Resume);
    for (i = 0; Error == NERR_Success && i < Read; i++)
    {
        MultiByteToWideChar(CP_UTF8, 0, Names[i], -1, Name, ARRAYSIZE(Name));
        HOST_CHECK(!wcscmp(Level == 0 ? ((SHARE_INFO_0 *)Buffer)[i].shi0_netname
                                      : ((SHARE_INFO_1 *)Buffer)[i].shi1_netname, Name));
    }
    if (Error == NERR_Success)
        NetApiBufferFree(Buffer);
    HOST_CHECK(Buffers == 0);
}

static void CheckError(DWORD Channel, DWORD Server, NET_API_STATUS Expected)
{
    DWORD Read = 0, Total = 0;
    LPBYTE Buffer = NULL;
    NET_API_STATUS Status;

    ChannelError = Channel;
    ServerError = Server;
    Status = NetShareEnumFromEngine(L"nas", 1, &Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    HOST_CHECK_MSG(Status == Expected && Buffer == NULL && Read == 0 && Buffers == 0, "channel %u, server %u: %u, expected %u",
                   (unsigned)Channel, (unsigned)Server, (unsigned)Status, (unsigned)Expected);
    ChannelError = ServerError = NO_ERROR;
}

static ULONG CountOf(const WCHAR *Text)
{
    ULONG Count = 0;

    while (Text[Count] == L'r')
        Count++;
    return Count;
}

/* What a server says may be longer than what the page has room for: it is cut, and the next field is not read along */
static void CheckLong(void)
{
    static char Long[400];
    struct smb2_share_info_1 One = { 0 };
    WCHAR Reply[1024], *Remark;
    ULONG Length, Size;

    for (Size = 254; Size < 400; Size += 29)
    {
        memset(Long, 'r', Size);
        Long[Size] = 0;
        One.netname = "data";
        One.remark = Long;
        Length = SmbcSharesPage(&One, 1, 0, 0, Reply, ARRAYSIZE(Reply));
        HOST_CHECK(Length == wcslen(Reply) + 1);
        Remark = wcsrchr(Reply, L'\t') + 1;
        HOST_CHECK_MSG(CountOf(Remark) == min(Size, SMBC_MAX_NAME) && !wcscmp(Remark + CountOf(Remark), L"\n"),
                       "a remark of %u characters: %u are left", (unsigned)Size, (unsigned)wcslen(Remark));
        One.netname = Long;
        One.remark = "remark";
        Length = SmbcSharesPage(&One, 1, 0, 0, Reply, ARRAYSIZE(Reply));
        HOST_CHECK(Length == wcslen(Reply) + 1);
        HOST_CHECK_MSG(CountOf(Reply + 2) == min(Size, SMBC_MAX_NAME) && Reply[2 + CountOf(Reply + 2)] == L'\t',
                       "a name of %u characters: %u, then %x", (unsigned)Size,
                       (unsigned)CountOf(Reply + 2), Reply[2 + CountOf(Reply + 2)]);
    }
}

int main(void)
{
    ULONG i;

    for (i = 0; i < SHARES; i++)
    {
        snprintf(Names[i], sizeof(Names[i]), "share-%u", (unsigned)i);
        snprintf(Remarks[i], sizeof(Remarks[i]), i % 3 ? "remark of %u" : "", (unsigned)i);
        Shares[i].netname = Names[i];
        Shares[i].remark = Remarks[i];
        Shares[i].type = i % 5 == 4 ? SMB2_SHARE_TYPE_PRINTQ : SMB2_SHARE_TYPE_DISKTREE;
    }
    for (i = 0; i < 160; i++)
        CheckAll(i);
    CheckAll(SHARES);
    Calls = 0;
    CheckAll(3);
    HOST_CHECK(Calls == 1);
    CheckPreferred(20, 1, 400);
    CheckPreferred(20, 0, 200);
    CheckPreferred(20, 0, 0);
    CheckPreferred(20, 1, 1);
    CheckPreferred(1, 0, 1);
    CheckError(ERROR_NO_NETWORK, NO_ERROR, ERROR_GEN_FAILURE);
    CheckError(NO_ERROR, ERROR_LOGON_FAILURE, ERROR_ACCESS_DENIED);
    CheckError(NO_ERROR, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED);
    CheckError(NO_ERROR, ERROR_SMB_GUEST_LOGON_BLOCKED, ERROR_BAD_NETPATH);
    CheckError(NO_ERROR, ERROR_NETNAME_DELETED, ERROR_BAD_NETPATH);
    CheckError(NO_ERROR, ERROR_BAD_NET_NAME, ERROR_BAD_NETPATH);
    CheckError(NO_ERROR, ERROR_BAD_NETPATH, ERROR_BAD_NETPATH);
    CheckLong();
    return HOST_CHECK_DONE();
}
