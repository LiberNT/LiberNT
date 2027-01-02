/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Accept RDP connections in session 0 and give each signed-in user the agent of its session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#include <winsock2.h>
#include <windows.h>
#include <remoteconsole.h>

#define BROKER_DISPLAY_PREFIX L"RdpVdd_RemoteDisplay&NewSession_"
#define AGENT_TIMEOUT 10000
#define AGENT_ATTACH_TIMEOUT 90000
#define WINLOGON_START_TIMEOUT 60000
#define AGENT_DROP_SUPERSEDED 0x00000001
#define AGENT_DROP_LOGOFF 0x0000000C

typedef struct AGENT AGENT;
typedef void (*BROKER_LOG)(const char *fmt, ...);
typedef HANDLE (*BROKER_START_AGENT)(DWORD session, const WCHAR *pipe, const WCHAR *display);
typedef BOOL (*BROKER_ALLOWED)(void);
typedef BOOL (*BROKER_ACCEPTED)(SOCKET client);

BOOL BrokerStart(BROKER_LOG log, BROKER_START_AGENT start, BROKER_ALLOWED allowed, BROKER_ACCEPTED accepted,
                 BOOL allowConcurrentUsers);
void BrokerClose(void);
void BrokerStop(void);
void BrokerSetConsoleSession(DWORD session);
AGENT *BrokerConnect(const BYTE *sid, const WCHAR *user);
AGENT *BrokerConnectQuestion(const BYTE *sid, const WCHAR *user, UINT32 notice, UINT32 data);
void BrokerDisconnect(AGENT *agent);

BOOL AgentEnter(AGENT *agent, LONG owner);
void AgentLeave(AGENT *agent);
LONG AgentTakeOver(AGENT *agent, UINT32 info);
BOOL AgentTakeNotice(AGENT *agent, UINT32 *type, UINT32 *data);
UINT32 AgentDropInfo(AGENT *agent);
BOOL AgentBusy(AGENT *agent);
ULONG AgentBusyMinutes(AGENT *agent);
BOOL AgentSignInBegin(AGENT *agent);
void AgentSignInEnd(AGENT *agent, BOOL began);
void AgentEndQuestion(AGENT *agent, UINT32 notice, UINT32 data, UINT32 info);
BOOL AgentOwnedBy(AGENT *agent, LONG owner);
BOOL AgentBroken(AGENT *agent);
DWORD AgentSession(AGENT *agent);
BOOL AgentWrite(AGENT *agent, const void *message, DWORD size);
BOOL AgentRead(AGENT *agent, void *buffer, DWORD capacity, DWORD *size, DWORD timeout);
void AgentAbandon(AGENT *agent);
HANDLE AgentDuplicate(AGENT *agent, ULONG64 handle, DWORD access);

BOOL ProcessIsSystem(DWORD id, DWORD session, const WCHAR *image);
DWORD WinlogonCall(DWORD session, REMOTE_CONSOLE_MESSAGE *message);
#if DBG
BOOL BrokerKernelDebuggerOn(void);
#endif
