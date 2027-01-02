/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Remote Desktop clients and accounts shared by the Remote Desktop server tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once


typedef struct _RDP_CLIENT
{
    const char *User;
    const char *RoutingUser;
    const char *Password;
    HANDLE Thread;
    HANDLE Stop;
    HANDLE Connected;
    void *Instance;
    volatile LONG Alive;
    volatile LONG Disconnected;
    UINT32 Error;
    UINT32 ErrorInfo;
    volatile LONG NotifyCount;
    UINT32 NotifyType[8];
    UINT32 NotifyData[8];
    DWORD NotifyTime[8];
    volatile LONG Key;
    UINT32 Width;
    UINT32 Height;
    BYTE *Frame;
    HANDLE FrameReady;
    volatile LONG FrameWanted;
} RDP_CLIENT, *PRDP_CLIENT;

typedef struct _RDP_TEST_SETUP
{
    HKEY Key;
    DWORD Original;
    BOOL Started;
} RDP_TEST_SETUP, *PRDP_TEST_SETUP;

typedef struct _RDP_SESSION_SET
{
    BOOL Complete;
    DWORD Count;
    DWORD Ids[64];
} RDP_SESSION_SET, *PRDP_SESSION_SET;

BOOL RdpTestLiberNTServer(VOID);
BOOL RdpTestEnableDebugPrivilege(VOID);
const char *RdpTestPassword(VOID);
BOOL RdpTestStart(PRDP_TEST_SETUP Setup);
VOID RdpTestEnd(PRDP_TEST_SETUP Setup);
BOOL RdpTestAddUser(PCWSTR Name);
BOOL RdpTestSessions(PRDP_SESSION_SET Set);
BOOL RdpTestNewSession(const RDP_SESSION_SET *Before, DWORD Session);
BOOL RdpTestCreateJunction(PCWSTR Directory, PCWSTR NtTarget);
BOOL RdpClientStart(PRDP_CLIENT Client, const char *User, const char *RoutingUser);
BOOL RdpClientStartAs(PRDP_CLIENT Client, const char *User, const char *Password);
BOOL RdpClientStartSized(PRDP_CLIENT Client, const char *User, UINT32 Width, UINT32 Height);
BOOL RdpClientStartSizedAs(PRDP_CLIENT Client, const char *User, const char *Password, UINT32 Width, UINT32 Height);
BOOL RdpClientWaitConnected(PRDP_CLIENT Client);
BOOL RdpClientCopyFrame(PRDP_CLIENT Client);
VOID RdpClientStop(PRDP_CLIENT Client);
VOID RdpClientPressKey(PRDP_CLIENT Client, UINT16 Scancode);
BOOL RdpClientWaitNotify(PRDP_CLIENT Client, UINT32 Type, DWORD Timeout);
BOOL RdpClientAcceptBump(PRDP_CLIENT Client);
