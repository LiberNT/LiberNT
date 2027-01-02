/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a handle of the manager or of a service refers to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MANAGER_TAG 0x72674D68  /* 'hMgr' */
#define SERVICE_TAG 0x63765368  /* 'hSvc' */
#define NOTIFY_TAG  0x7966744E
#define INVALID_TAG 0xAABBCCDD

typedef struct _SCMGR_HANDLE
{
    DWORD Tag;
    DWORD DesiredAccess;
} SCMGR_HANDLE;


typedef struct _NOTIFY_HANDLE
{
    SCMGR_HANDLE Handle;
    LONG RefCount;
    HANDLE hEvent;
    DWORD dwNotifyMask;
    PSC_RPC_NOTIFY_PARAMS_LIST pParamsList;
} NOTIFY_HANDLE, *PNOTIFY_HANDLE;


typedef struct _MANAGER_HANDLE
{
    SCMGR_HANDLE Handle;
    LIST_ENTRY ManagerListEntry;
    PNOTIFY_HANDLE pNotify;
    WCHAR DatabaseName[1];
} MANAGER_HANDLE, *PMANAGER_HANDLE;


typedef struct _SERVICE_HANDLE
{
    SCMGR_HANDLE Handle;
    PSERVICE ServiceEntry;
    LIST_ENTRY HandleListEntry;
    BOOL bStatusNotified;
    PNOTIFY_HANDLE pNotify;
} SERVICE_HANDLE, *PSERVICE_HANDLE;

extern GENERIC_MAPPING ScmManagerMapping;
extern GENERIC_MAPPING ScmServiceMapping;
