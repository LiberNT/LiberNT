/*
 * PROJECT:     LiberNT Network Connections Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the network connection manager of the Network Connections service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

HRESULT
CreateConnectionManager(INetConnectionManager **ppManager)
{
    return CoCreateInstance(CLSID_ConnectionManager, NULL, CLSCTX_LOCAL_SERVER,
                            IID_PPV_ARG(INetConnectionManager, ppManager));
}

HRESULT
AllowImpersonation(INetConnection *pCon)
{
    return CoSetProxyBlanket(pCon, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                             RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
}
