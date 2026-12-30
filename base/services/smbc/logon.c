/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which account a session logs on with, and what its caller is told when the server refuses it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine never asks anybody: a refused logon is the answer of the open that needed it. Whoever has a user in
 * front of it (the network provider, the shell) asks and offers the account with the LOGON command.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "smbc.h"
#include "servers.h"
#include "logon.h"
#include "mappings.h"

#define SMBC_REFUSED_MS 30000
#define SMBC_IDLE_MS    10000
/* RDBSS lets an open wait while other users connect to the same server, one after the other */
#define SMBC_AWAITED_MS (3 * SMB2_RDR_BUDGET_MS)
#define SMBC_AWAKE_MS   30000

BOOL
SmbcLogonRefused(NTSTATUS Status)
{
    switch ((ULONG)Status)
    {
    case SMBC_STATUS_ACCESS_DENIED:
    case SMBC_STATUS_LOGON_FAILURE:
    case SMBC_STATUS_GUEST_BLOCKED:
    case SMBC_STATUS_GUEST_BLOCKED_SIGNING:
    case 0xC0000064: /* STATUS_NO_SUCH_USER */
    case 0xC000006A: /* STATUS_WRONG_PASSWORD */
    case 0xC000006E: /* STATUS_ACCOUNT_RESTRICTION */
    case 0xC000006F: /* STATUS_INVALID_LOGON_HOURS */
    case 0xC0000070: /* STATUS_INVALID_WORKSTATION */
    case 0xC0000071: /* STATUS_PASSWORD_EXPIRED */
    case 0xC0000072: /* STATUS_ACCOUNT_DISABLED */
    case 0xC000015B: /* STATUS_LOGON_TYPE_NOT_GRANTED */
    case 0xC0000193: /* STATUS_ACCOUNT_EXPIRED */
    case 0xC0000224: /* STATUS_PASSWORD_MUST_CHANGE */
    case 0xC0000234: /* STATUS_ACCOUNT_LOCKED_OUT */
        return TRUE;
    default:
        return FALSE;
    }
}

static BOOL
SmbcLogonSameUser(const SMBC_CRED_RECORD *First, const SMBC_CRED_RECORD *Second)
{
    return _stricmp(First->User, Second->User) == 0 && _stricmp(First->Domain, Second->Domain) == 0;
}

static BOOL
SmbcLogonSameAccount(const SMBC_CRED_RECORD *First, const SMBC_CRED_RECORD *Second)
{
    return SmbcLogonSameUser(First, Second) &&
           strcmp((const char *)First->Password, (const char *)Second->Password) == 0;
}

static NTSTATUS
SmbcLogonAt(PSMBC_SESSION Session, PCSTR Target, const SMBC_CRED_RECORD *Account, DWORD WaitMs, DWORD ReachMs)
{
    WCHAR Peer[INET6_ADDRSTRLEN];
    SMBC_POLICY Policy;
    BOOL Sign;
    NTSTATUS Status;

    SmbcPolicyLoad(Session->Server, &Policy);
    Sign = Policy.Sign;
    Status = SmbcConnectionOpen(Session, Target, Account, Sign, WaitMs, ReachMs);
    if (Status == (NTSTATUS)SMBC_STATUS_GUEST_BLOCKED && Policy.Guest)
    {
        if (!Policy.GuestUnsigned)
            return SMBC_STATUS_GUEST_BLOCKED_SIGNING;
        Sign = FALSE;
        Status = SmbcConnectionOpen(Session, Target, Account, Sign, WaitMs, ReachMs);
    }
    if (Status == SMBC_STATUS_SUCCESS && Session->Guest && !Policy.Guest)
    {
        SmbcConnectionDrop(Session, "the server took the logon as a guest");
        Status = SMBC_STATUS_GUEST_BLOCKED;
    }
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    if (Account != &Session->Cred)
        Session->Cred = *Account;
    Session->HaveCred = TRUE;
    SecureZeroMemory(&Session->Lent, sizeof(Session->Lent));
    Session->LentUntil = 0;
    Session->UsedAt = GetTickCount64();
    Session->Sign = Sign;
    SmbcConnectionPeer(Session, Peer, ARRAYSIZE(Peer));
    SmbcServersRemember(Session->Server, Peer[0] ? Peer : NULL, L"connect", NULL);
    SmbcLog("smbc: %S: logged on as %s%s, signing %s\n", Session->Server,
            Account->User[0] ? Account->User : "anonymous", Session->Guest ? " (guest)" : "", Sign ? "on" : "off");
    return Status;
}

/* No computer took the connection. One that did, and then fails or falls silent, is the server or stands in its place. */
static BOOL
SmbcLogonUnreached(PSMBC_SESSION Session, NTSTATUS Status)
{
    if (Session->Reached)
        return FALSE;
    switch ((ULONG)Status)
    {
    case SMBC_STATUS_IO_TIMEOUT:
    case SMBC_STATUS_CONNECTION_REFUSED:
    case SMBC_STATUS_NETWORK_UNREACHABLE:
    case SMBC_STATUS_BAD_NETWORK_PATH:
        return TRUE;
    default:
        return FALSE;
    }
}

/* Anybody in the network can announce an address, so the account goes there only when the known one cannot be reached.
 * That one gets half of the time then: a computer that is switched off uses up all it gets. */
static NTSTATUS
SmbcLogonTry(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Account, DWORD WaitMs)
{
    CHAR Target[SMBC_MAX_NAME * 3 + 1], Announced[SMBC_MAX_NAME * 3 + 1];
    ULONGLONG Started = GetTickCount64(), Spent;
    NTSTATUS Status;
    DWORD Left;
    BOOL Moved;

    if (!SmbcResolveServer(Session->Server, Target, sizeof(Target)))
        return SMBC_STATUS_BAD_NETWORK_PATH;
    Moved = SmbcResolveMoved(Session->Server, Target, Announced, sizeof(Announced));
    Session->Reached = FALSE;
    Status = SmbcLogonAt(Session, Target, Account, WaitMs, Moved ? WaitMs / 2 : WaitMs);
    Spent = GetTickCount64() - Started;
    if (!Moved || !SmbcLogonUnreached(Session, Status) || Spent >= WaitMs || SmbcCallOver())
        return Status;
    Left = WaitMs - (DWORD)Spent;
    SmbcLog("smbc: %S: not at its last address, tried at %s\n", Session->Server, Announced);
    return SmbcLogonAt(Session, Announced, Account, Left, Left);
}

static VOID
SmbcLogonForget(PSMBC_SESSION Session)
{
    SecureZeroMemory(&Session->Cred, sizeof(Session->Cred));
    Session->HaveCred = FALSE;
    Session->AwaitedUntil = 0;
}

/* The caller holds Session->Lock. A logon lasts as long as a mapped share or an open file uses it, and a little
 * longer; after that the next open logs on anew, with an account of its own. The files that the server still has to
 * close are closed with the account that opened them. */
BOOL
SmbcLogonExpire(PSMBC_SESSION Session)
{
    if (Session->OpenCount != 0 || Session->Commands != 0 || Session->Held != NULL || Session->Restorer ||
        GetTickCount64() - Session->UsedAt < SMBC_IDLE_MS || GetTickCount64() < Session->AwaitedUntil ||
        SmbcMappingsUseServer(Session->Server, &Session->LogonId))
    {
        return FALSE;
    }
    SmbcConnectionDrop(Session, "nobody uses it");
    SmbcLogonForget(Session);
    return TRUE;
}

/* An open has reached the server. The caller holds Session->Lock. */
VOID
SmbcLogonArrived(PSMBC_SESSION Session)
{
    if (Session->AwaitedUntil == 0)
        return;
    Session->AwaitedUntil = 0;
    Session->UsedAt = GetTickCount64();
}

/* The mapped shares of a logon that has ended go away, and with them what is known of its accounts. A server that nobody
 * uses is not remembered: a program may ask for as many names as it likes. */
VOID
SmbcLogonTend(VOID)
{
    PSMBC_SESSION *Sessions;
    ULONGLONG Now;
    ULONG Count, i;

    SmbcMappingsTend();
    Count = SmbcSessionsSnapshot(&Sessions);
    for (i = 0; i < Count; i++)
    {
        PSMBC_SESSION Session = Sessions[i];
        BOOL Unused = FALSE;

        /* whoever has the lock is using the session */
        if (TryEnterCriticalSection(&Session->Lock))
        {
            Now = GetTickCount64();
            if (Session->AwaitedUntil != 0 && SmbcStoreLogonEnded(&Session->LogonId))
                Session->AwaitedUntil = 0;
            if (Session->HaveCred)
                SmbcLogonExpire(Session);
            if (Now >= Session->LentUntil)
                SecureZeroMemory(&Session->Lent, sizeof(Session->Lent));
            if (Now >= Session->RefusedUntil)
                SecureZeroMemory(&Session->Refused, sizeof(Session->Refused));
            /* a lock or a notice may take days, but not once the server is gone */
            if (Session->Watches != 0)
                SmbcConnectionAwake(Session, SMBC_AWAKE_MS);
            Now = GetTickCount64();
            Unused = !Session->Connected && !Session->HaveCred && Session->OpenCount == 0 && Session->Commands == 0 &&
                     Session->Lost == NULL && !Session->Restorer && !Session->LostBusy && Now >= Session->LentUntil &&
                     Now >= Session->RefusedUntil && Now >= Session->RetryAt;
            LeaveCriticalSection(&Session->Lock);
        }
        if (Unused)
            SmbcSessionUnlist(Session);
        SmbcSessionRelease(Session);
    }
    free(Sessions);
}

/* Offered is the account of a LOGON command, NULL for every other connect: then the account the session had, the
 * one the user saved for the server, the one of the link that led here, or the user's own name decides. An account that was just refused is not sent
 * again and again: a server locks an account after a few wrong passwords. */
NTSTATUS
SmbcLogonConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs)
{
    SMBC_CRED_RECORD Account;
    NTSTATUS Status;

    assert(!Session->Connected);
    if (Offered != NULL)
        return SmbcLogonTry(Session, Offered, WaitMs);
    if (Session->HaveCred && !SmbcLogonExpire(Session))
    {
        Status = SmbcLogonTry(Session, &Session->Cred, WaitMs);
        if (!SmbcLogonRefused(Status))
            return Status;
        SmbcLogonForget(Session);
    }
    if (!SmbcStoreFind(&Session->LogonId, Session->Server, &Account))
    {
        if (GetTickCount64() < Session->LentUntil)
            Account = Session->Lent;
        else
            SmbcStoreOwnAccount(&Session->LogonId, Session->Server, &Account);
    }
    if (GetTickCount64() < Session->RefusedUntil && SmbcLogonSameAccount(&Account, &Session->Refused))
        Status = Session->RefusedStatus;
    else
    {
        Status = SmbcLogonTry(Session, &Account, WaitMs);
        Session->RefusedUntil = 0;
        if (SmbcLogonRefused(Status))
        {
            Session->Refused = Account;
            Session->RefusedStatus = Status;
            Session->RefusedUntil = GetTickCount64() + SMBC_REFUSED_MS;
        }
    }
    SecureZeroMemory(&Account, sizeof(Account));
    return Status;
}

/* An open goes on at Server, where a link of another server sent it: it logs on with the account that server knows. */
VOID
SmbcLogonLend(PCWSTR Server, const LUID *LogonId, const SMBC_CRED_RECORD *Account)
{
    PSMBC_SESSION Session = SmbcSessionAcquire(Server, LogonId);

    if (Session == NULL)
        return;
    EnterCriticalSection(&Session->Lock);
    if (!Session->HaveCred || SmbcLogonExpire(Session))
    {
        Session->Lent = *Account;
        if (WideCharToMultiByte(CP_UTF8, 0, Server, -1, Session->Lent.Server, sizeof(Session->Lent.Server), NULL, NULL) != 0)
            Session->LentUntil = GetTickCount64() + SMBC_IDLE_MS;
    }
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
}

/* The account the command names; the caller holds Session->Lock. What it leaves out comes from the user's own name, and
 * from the same account's logon that lasts or its saved password. */
static NTSTATUS
SmbcLogonAccount(const SMBC_LOGON *Logon, PSMBC_SESSION Session, SMBC_CRED_RECORD *Account)
{
    SMBC_CRED_RECORD Known;
    NTSTATUS Status = SMBC_STATUS_SUCCESS;

    if (!SmbcStoreSetRecord(Logon->Server, Logon->HaveUser ? Logon->User : L"-", Logon->Password,
                            (int)wcslen(Logon->Password), Account))
        return SMBC_STATUS_BAD_USER_NAME;
    if (!Logon->HaveUser)
    {
        SmbcStoreOwnAccount(&Session->LogonId, Logon->Server, &Known);
        strcpy(Account->User, Known.User);
    }
    if (!Logon->HavePassword)
    {
        if (Session->HaveCred && !SmbcLogonExpire(Session) && SmbcLogonSameUser(&Session->Cred, Account))
            memcpy(Account->Password, Session->Cred.Password, sizeof(Account->Password));
        else if (SmbcStoreFind(&Session->LogonId, Logon->Server, &Known) && SmbcLogonSameUser(&Known, Account))
            memcpy(Account->Password, Known.Password, sizeof(Account->Password));
        else
            Status = SMBC_STATUS_LOGON_FAILURE;
    }
    SecureZeroMemory(&Known, sizeof(Known));
    return Status;
}

/* The logon goes over a connection of its own, which nobody else uses */
static NTSTATUS
SmbcLogonCheck(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Account)
{
    PSMBC_SESSION Own = SmbcSessionCreate(Session->Server, &Session->LogonId);
    NTSTATUS Status;

    if (Own == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    EnterCriticalSection(&Own->Lock);
    Status = SmbcLinkConnect(Own, Account, SMBC_LOGON_TIMEOUT_MS / 2);
    SmbcConnectionDrop(Own, "the account was checked");
    LeaveCriticalSection(&Own->Lock);
    SmbcSessionRelease(Own);
    return Status;
}

/* A server gets one account from a logon session at a time. The account changes as long as nothing uses the old
 * one: an open file or a mapped share does. As on Windows 11, a refusal is a wrong password until the share was used
 * and a failed logon from then on. Without a share, or for IPC$, it always is a failed logon. */
NTSTATUS
SmbcLogonCommand(const LUID *LogonId, PCWSTR Command)
{
    SMBC_CRED_RECORD Account;
    PSMBC_SESSION Session;
    SMBC_LOGON Logon;
    BOOL Offered;
    NTSTATUS Status = SMBC_STATUS_INVALID_PARAMETER;

    if (!SmbcLogonDecode(Command, &Logon))
        goto out;
    Session = SmbcSessionAcquire(Logon.Server, LogonId);
    if (Session == NULL)
    {
        Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
        goto out;
    }
    EnterCriticalSection(&Session->Lock);
    Offered = Logon.HaveUser || Logon.HavePassword;
    if (Offered && (Status = SmbcLogonAccount(&Logon, Session, &Account)) != SMBC_STATUS_SUCCESS)
        goto leave;
    if (Logon.Check)
    {
        Status = SMBC_STATUS_INVALID_PARAMETER;
        if (Offered)
        {
            /* the files of the user do not wait for this logon */
            LeaveCriticalSection(&Session->Lock);
            Status = SmbcLogonCheck(Session, &Account);
            EnterCriticalSection(&Session->Lock);
        }
        goto leave;
    }
    if (Offered && Session->HaveCred && !SmbcLogonSameAccount(&Account, &Session->Cred))
    {
        if (Session->OpenCount != 0 || SmbcMappingsUseServer(Logon.Server, LogonId))
        {
            Status = SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT;
            goto leave;
        }
        SmbcConnectionDrop(Session, "another account takes its place");
        SmbcLogonForget(Session);
    }
    Status = SmbcLinkConnect(Session, Offered ? &Account : NULL, SMBC_LOGON_TIMEOUT_MS / 2);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        Session->UsedAt = GetTickCount64();
        if (Session->HaveCred && Logon.Share[0] != 0 && _wcsicmp(Logon.Share, L"IPC$") != 0)
            Session->AwaitedUntil = Session->UsedAt + SMBC_AWAITED_MS;
    }
leave:
    if (Status == SMBC_STATUS_LOGON_FAILURE && !Logon.Check && Logon.Share[0] != 0 &&
        _wcsicmp(Logon.Share, L"IPC$") != 0 && !SmbcShareWasUsed(Session, Logon.Share))
        Status = SMBC_STATUS_WRONG_PASSWORD;
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
out:
    SmbcLog("smbc: %s %S -> %08lX\n", Logon.Check ? "CHECK" : "LOGON", Logon.Server, (ULONG)Status);
    SecureZeroMemory(&Logon, sizeof(Logon));
    SecureZeroMemory(&Account, sizeof(Account));
    return Status;
}
